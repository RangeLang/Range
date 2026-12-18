/* The C the HTTPS server needs. Network.framework, the system's own TLS, tells
 * a program what happens through blocks it calls on threads of its own, and
 * Range has neither blocks nor threads. So this file keeps all of that to
 * itself: it accepts TLS clients on 127.0.0.1, joins each to one end of a
 * pair of connected sockets, and gives Range the number of the other end.
 * It carries bytes both ways and reads none of them; requests and answers are
 * Range's. No cryptography is written here.
 *
 * Everything below runs on one serial queue, so nothing needs a lock. */
#include <CoreFoundation/CoreFoundation.h>
#include <Network/Network.h>
#include <Security/Security.h>
#include <dispatch/dispatch.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <unistd.h>

static dispatch_queue_t queue;
static nw_listener_t listener;
static int doorbell;       /* each client's number is sent here */
static long most, open_;   /* clients at once, and how many there are */
static long patience;      /* milliseconds a client has for its handshake */

/* One client: its TLS connection, and the near end of its pair. */
typedef struct {
    nw_connection_t connection;
    dispatch_io_t near;        /* NULL until the handshake is done */
    int socket;
    dispatch_source_t clock;   /* cancels the connection when it runs out */
    int heard, said;           /* the client's side, and Range's, is at its end */
    int over;                  /* cancelled: the near end is closed, or will be */
    int uses;                  /* blocks still to run that hold this */
} Link;

static void release(Link *link)
{
    if (--link->uses) return;
    nw_release(link->connection);
    if (link->near) dispatch_release(link->near);
    dispatch_release(link->clock);
    free(link);
}

static void allow(Link *link, int64_t milliseconds)
{
    dispatch_source_set_timer(link->clock,milliseconds < 0 ? DISPATCH_TIME_FOREVER
        : dispatch_time(DISPATCH_TIME_NOW,milliseconds * (int64_t)NSEC_PER_MSEC),DISPATCH_TIME_FOREVER,NSEC_PER_MSEC * 100);
}

/* What the client sends, to Range: the next bytes are asked for only when
 * Range's socket has taken the last, so a client cannot fill memory. */
static void hear(Link *link)
{
    link->uses += 1;
    nw_connection_receive(link->connection,1,16384,^(dispatch_data_t data, nw_content_context_t context, bool complete, nw_error_t error) {
        int last = error || (complete && (!context || nw_content_context_get_is_final(context)));
        if (link->over) { release(link); return; }
        void (^then)(void) = ^{
            if (!last) { if (link->said) allow(link,200); hear(link); return; }
            link->heard = 1;
            shutdown(link->socket,SHUT_WR);
            if (error || link->said) nw_connection_cancel(link->connection);
        };
        if (!data || !dispatch_data_get_size(data)) { then(); release(link); return; }
        dispatch_io_write(link->near,0,data,queue,^(bool done, dispatch_data_t left, int failed) {
            (void)left;
            if (!done) return;
            if (failed) nw_connection_cancel(link->connection);
            else if (!link->over) then();
            release(link);
        });
    });
}

/* What Range answers, to the client: a piece at a time, the next one read
 * when the client's connection has taken the last. Range closing its end is
 * the end of the answer. Network.framework keeps its word of that to the client
 * until the connection is cancelled, which must wait for a client that is still
 * sending: closed on it, the connection would take the answer back. So it is
 * cancelled when the client ends its side, or after 200 ms of its silence. */
static void say(Link *link)
{
    link->uses += 1;
    dispatch_io_read(link->near,0,65536,queue,^(bool done, dispatch_data_t data, int failed) {
        int some = data && dispatch_data_get_size(data);
        if (failed) nw_connection_cancel(link->connection);
        else if (some) {
            link->uses += 1;
            nw_connection_send(link->connection,data,NW_CONNECTION_DEFAULT_MESSAGE_CONTEXT,false,^(nw_error_t error) {
                if (error) nw_connection_cancel(link->connection);
                else if (done && !link->over) say(link);
                release(link);
            });
        } else if (done) {
            link->uses += 1;
            nw_connection_send(link->connection,NULL,NW_CONNECTION_FINAL_MESSAGE_CONTEXT,true,^(nw_error_t error) {
                link->said = 1;
                if (error || link->heard) nw_connection_cancel(link->connection);
                else allow(link,200);
                release(link);
            });
        }
        if (done) release(link);
    });
}

/* The handshake is done: make the pair, and hand Range its end. */
static void join(Link *link)
{
    int ends[2], size = 131072, on = 1;
    if (socketpair(AF_UNIX,SOCK_STREAM,0,ends)) { nw_connection_cancel(link->connection); return; }
    for (int i = 0; i < 2; ++i) {
        setsockopt(ends[i],SOL_SOCKET,SO_SNDBUF,&size,sizeof size);
        setsockopt(ends[i],SOL_SOCKET,SO_RCVBUF,&size,sizeof size);
        setsockopt(ends[i],SOL_SOCKET,SO_NOSIGPIPE,&on,sizeof on);
    }
    int near = ends[0];
    link->socket = near;
    link->near = dispatch_io_create(DISPATCH_IO_STREAM,near,queue,^(int error) { (void)error; close(near); });
    if (!link->near) { close(ends[0]); close(ends[1]); nw_connection_cancel(link->connection); return; }
    dispatch_io_set_low_water(link->near,1);
    if (send(doorbell,&ends[1],sizeof ends[1],MSG_DONTWAIT) != sizeof ends[1]) {
        close(ends[1]);
        nw_connection_cancel(link->connection);
        return;
    }
    allow(link,-1);   /* from here Range keeps the time */
    hear(link);
    say(link);
}

/* A new client: start its handshake, and follow it to its end. */
static void welcome(nw_connection_t connection)
{
    Link *link = calloc(1,sizeof *link);
    if (!link) { nw_connection_cancel(connection); return; }
    nw_retain(connection);
    link->connection = connection;
    link->uses = 1;
    open_ += 1;
    nw_listener_set_new_connection_limit(listener,(uint32_t)(most > open_ ? most - open_ : 0));
    link->clock = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER,0,0,queue);
    dispatch_source_set_event_handler(link->clock,^{ nw_connection_cancel(connection); });
    allow(link,patience);
    dispatch_resume(link->clock);
    nw_connection_set_queue(connection,queue);
    nw_connection_set_state_changed_handler(connection,^(nw_connection_state_t state, nw_error_t error) {
        (void)error;
        if (state == nw_connection_state_ready) { if (!link->near) join(link); }
        else if (state == nw_connection_state_failed) nw_connection_cancel(connection);
        else if (state == nw_connection_state_cancelled) {
            dispatch_source_cancel(link->clock);
            link->over = 1;
            if (link->near) dispatch_io_close(link->near,DISPATCH_IO_STOP);
            open_ -= 1;
            nw_listener_set_new_connection_limit(listener,(uint32_t)(most > open_ ? most - open_ : 0));
            release(link);
        }
    });
    nw_connection_start(connection);
}

/* What a PEM file holds, read into this process's memory: no keychain is
 * given, so none is read or written. */
static CFArrayRef itemsIn(const char *path, SecExternalItemType type)
{
    FILE *file = fopen(path,"rb");
    if (!file) return NULL;
    UInt8 bytes[65536];
    size_t count = fread(bytes,1,sizeof bytes,file);
    fclose(file);
    CFDataRef data = CFDataCreate(NULL,bytes,(CFIndex)count);
    SecExternalFormat format = kSecFormatUnknown;
    CFArrayRef items = NULL;
    OSStatus status = SecItemImport(data,NULL,&format,&type,0,NULL,NULL,&items);
    CFRelease(data);
    if (status == errSecSuccess && items && CFArrayGetCount(items)) return items;
    if (items) CFRelease(items);
    return NULL;
}

/* The first item of a kind among them, as SecCertificate or SecKey. */
static CFTypeRef firstOf(CFArrayRef items, CFTypeID kind)
{
    for (CFIndex i = 0; items && i < CFArrayGetCount(items); ++i)
        if (CFGetTypeID(CFArrayGetValueAtIndex(items,i)) == kind) return CFArrayGetValueAtIndex(items,i);
    return NULL;
}

typedef struct { int descriptor, port; } Start;

/* The one function Range calls: reads the certificate and its key, listens on
 * a port of 127.0.0.1 (0 for any free one), and gives the socket that each
 * client's number comes on. Below 0: -1 no certificate, -2 no key, -3 they
 * do not belong together, -4 the port cannot be had. */
Start rangeListenSecurely(const char *certificatePath, const char *keyPath, long port, long clients, long handshake)
{
    CFArrayRef certificates = itemsIn(certificatePath,kSecItemTypeCertificate);
    SecCertificateRef certificate = (SecCertificateRef)firstOf(certificates,SecCertificateGetTypeID());
    if (!certificate) return (Start){-1,0};
    CFArrayRef keys = itemsIn(keyPath,kSecItemTypePrivateKey);
    SecKeyRef key = (SecKeyRef)firstOf(keys,SecKeyGetTypeID());
    if (!key) return (Start){-2,0};
    SecIdentityRef pair = SecIdentityCreate(NULL,certificate,key);
    if (!pair) return (Start){-3,0};
    sec_identity_t identity = sec_identity_create_with_certificates(pair,certificates);
    CFRelease(pair);
    CFRelease(keys);
    CFRelease(certificates);
    if (!identity || port < 0 || port > 65535) return (Start){-4,0};

    queue = dispatch_queue_create("range.server.secure",DISPATCH_QUEUE_SERIAL);
    most = clients;
    patience = handshake;
    nw_parameters_t parameters = nw_parameters_create_secure_tcp(^(nw_protocol_options_t tls) {
        sec_protocol_options_t options = nw_tls_copy_sec_protocol_options(tls);
        sec_protocol_options_set_local_identity(options,identity);
        sec_protocol_options_set_min_tls_protocol_version(options,tls_protocol_version_TLSv12);
        sec_protocol_options_add_tls_application_protocol(options,"http/1.1");
        sec_release(options);
    },NW_PARAMETERS_DEFAULT_CONFIGURATION);
    char text[8];
    snprintf(text,sizeof text,"%ld",port);
    nw_endpoint_t here = nw_endpoint_create_host("127.0.0.1",text);
    nw_parameters_set_local_endpoint(parameters,here);
    nw_parameters_set_reuse_local_address(parameters,true);
    nw_release(here);
    listener = nw_listener_create(parameters);
    nw_release(parameters);
    sec_release(identity);
    int bell[2], size = 65536;
    if (!listener || socketpair(AF_UNIX,SOCK_DGRAM,0,bell)) return (Start){-4,0};
    setsockopt(bell[1],SOL_SOCKET,SO_RCVBUF,&size,sizeof size);
    doorbell = bell[0];

    nw_listener_set_queue(listener,queue);
    nw_listener_set_new_connection_limit(listener,(uint32_t)most);
    nw_listener_set_new_connection_handler(listener,^(nw_connection_t connection) { welcome(connection); });
    dispatch_semaphore_t settled = dispatch_semaphore_create(0);
    __block int ready = 0;
    nw_listener_set_state_changed_handler(listener,^(nw_listener_state_t state, nw_error_t error) {
        (void)error;
        if (state == nw_listener_state_ready) ready = 1;
        if (state == nw_listener_state_waiting || state == nw_listener_state_failed || state == nw_listener_state_ready)
            dispatch_semaphore_signal(settled);
    });
    nw_listener_start(listener);
    dispatch_semaphore_wait(settled,DISPATCH_TIME_FOREVER);
    if (!ready) {
        nw_listener_cancel(listener);
        close(bell[0]);
        close(bell[1]);
        return (Start){-4,0};
    }
    return (Start){bell[1],nw_listener_get_port(listener)};
}
