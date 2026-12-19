// Range has no indirect C calls yet. Only scalar values cross this boundary.
// The main thread swaps generations between events, never inside a frame.
#include <dlfcn.h>
#include <stdio.h>
#include <unistd.h>

typedef long (*Reader)(long);
static Reader active;
static void *image;

long frontierInstall(const char *path) {
    void *next = dlopen(path, RTLD_NOW | RTLD_LOCAL | RTLD_FIRST);
    if (!next) {
        fprintf(stderr, "Frontier: %s\n", dlerror());
        return 0;
    }
    Reader read = (Reader)dlsym(next, "rangeAccentV1");
    if (!read || read(0) < 0 || read(1) < 0) {
        dlclose(next);
        return 0;
    }
    void *previous = image;
    image = next;
    active = read;
    if (previous) dlclose(previous);
    fprintf(stderr, "Frontier[%d] loaded %s\n", getpid(), path);
    return 1;
}

long rangeReadAccent(long dark) {
    return active ? active(dark) : -1;
}
