// Only the main thread dispatches events or stages new code. The host never
// interprets the Range state: it passes its address straight through.
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// A String can outlive the code that made it. Keep one copy of each
// distinct literal, not a mapping of every generation that used it.
typedef struct Literal {
    struct Literal *next;
    size_t length;
    char bytes[];
} Literal;

const char *rangeLiveBytes(const char *bytes, size_t length) {
    static Literal *table[4096];
    size_t hash = length;
    for (size_t i = 0; i < length; ++i) hash = hash * 33 + (unsigned char)bytes[i];
    Literal **bucket = &table[hash % 4096];
    for (Literal *p = *bucket; p; p = p->next)
        if (p->length == length && !memcmp(p->bytes, bytes, length)) return p->bytes;
    Literal *p = malloc(sizeof(*p) + length + 1);
    if (!p) abort();
    memcpy(p->bytes, bytes, length);
    p->bytes[length] = 0;
    p->length = length;
    p->next = *bucket;
    *bucket = p;
    return p->bytes;
}

extern void browserTick(void *);
extern const char rangeLiveLayout[];
typedef void (*Tick)(void *);
static Tick tick = browserTick;
static void *current, *pending;
static Tick replacement;
static unsigned generation = 1;

long rangeLiveGeneration(void) { return generation; }

void rangeLiveDispatch(void *state) {
    tick(state);
    // The install call ran inside the old tick. Only now is it off stack.
    if (!pending) return;
    if (current) dlclose(current);
    current = pending;
    pending = NULL;
    tick = replacement;
    ++generation;
    fprintf(stderr, "Frontier[%d] installed browser generation %u\n", getpid(), generation);
}

long frontierStage(const char *path) {
    void *next = dlopen(path, RTLD_NOW | RTLD_LOCAL | RTLD_FIRST);
    if (!next) {
        fprintf(stderr, "Frontier: %s\n", dlerror());
        return 0;
    }
    Tick candidate = (Tick)dlsym(next, "browserTick");
    const char *layout = dlsym(next, "rangeLiveLayout");
    if (!candidate || !layout || pending) { dlclose(next); return 0; }
    // A derived cache mark is a byte. Never wrap back to an old mark.
    if (generation == 255 || strcmp(layout, rangeLiveLayout)) {
        dlclose(next);
        return -1;
    }
    pending = next;
    replacement = candidate;
    return 1;
}
