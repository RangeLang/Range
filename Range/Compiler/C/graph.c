#include "graph.h"
#include <stdlib.h>
#include <string.h>

/* Structural dump: one indented line per node, used by the compiler gate to
 * assert that difficult forms are actually represented rather than skipped. */
void rangeGraphWriteTree(FILE *output, const RangeNode *node, int depth)
{
    if (!node) return;
    for (int step = 0; step < depth; ++step) fputs("  ", output);
    fputs(rangeNodeKindName(node->kind), output);
    if (node->name) fprintf(output, " name=%s", node->name);
    if (node->label) fprintf(output, " label=%s", node->label);
    if (node->typeName) fprintf(output, " type=%s", node->typeName);
    if (node->flags) fprintf(output, " flags=%d", node->flags);
    if (node->rhsEnd > node->rhsStart) {
        fprintf(output, " rhs=%zu:%zu application=%s", node->rhsStart, node->rhsEnd,
               node->flags & RangeFlagApplication ? "yes" : "no");
    }
    if (node->spanEnd > node->spanStart) {
        fprintf(output, " span=%zu", node->spanEnd - node->spanStart);
    }
    if (node->itemCount) fprintf(output, " items=%zu", node->itemCount);
    fputc('\n', output);
    rangeGraphWriteTree(output, node->a, depth + 1);
    rangeGraphWriteTree(output, node->b, depth + 1);
    rangeGraphWriteTree(output, node->c, depth + 1);
    rangeGraphWriteTree(output, node->annotations, depth + 1);
    rangeGraphWriteTree(output, node->generics, depth + 1);
    rangeGraphWriteTree(output, node->rhsReference, depth + 1);
    for (size_t index = 0; index < node->itemCount; ++index) {
        rangeGraphWriteTree(output, node->items[index], depth + 1);
    }
}

/* ---- the program's declarations, by name ----
 * Every declaration written at the top of a file, or emitted there by a
 * macro, is listed once under its name, in the order the program holds them:
 * file by file, line by line. A stage that asks what a name means reads the
 * list rather than walking every file again. All of a name's declarations
 * are in it, so none hides another: choosing among them is the caller's
 * rule, never the order of a search. A file's lines only grow, by
 * rangeNodeAppend, which says so; the lines added since the last question
 * are listed before the next is answered. A list given out stays as it was. */
typedef struct {
    const char *name;
    RangeNode **items;
    unsigned long long *places; /* file << 32 | line index: the program's order */
    size_t count, capacity;
    int given; /* a caller holds `items`: it is copied before it changes */
    RangeNode **applying; /* the targets of the macros of this name, as last asked */
    size_t applyingCount;
    unsigned long applyingAt; /* the appends and applications it was read at */
} Named;

static struct {
    RangeNode **units;
    size_t count, *listed; /* per file, the lines listed so far */
    unsigned long appends, arenas;
    Named *names;
    size_t nameCount, nameCapacity, *slots, slotCount;
} declarations;

static size_t nameHash(const char *name)
{
    size_t hash = 1469598103934665603ull;
    for (; *name; ++name) hash = (hash ^ (unsigned char)*name) * 1099511628211ull;
    return hash;
}

static Named *namedSlot(const char *name, int create)
{
    if (declarations.nameCount * 2 >= declarations.slotCount) {
        size_t count = declarations.slotCount ? declarations.slotCount * 2 : 1024;
        size_t *slots = calloc(count,sizeof(*slots));
        if (!slots) { perror("range"); exit(70); }
        for (size_t i = 0; i < declarations.nameCount; ++i) {
            size_t at = nameHash(declarations.names[i].name) & (count - 1);
            while (slots[at]) at = (at + 1) & (count - 1);
            slots[at] = i + 1;
        }
        free(declarations.slots);
        declarations.slots = slots;
        declarations.slotCount = count;
    }
    size_t at = nameHash(name) & (declarations.slotCount - 1);
    for (; declarations.slots[at]; at = (at + 1) & (declarations.slotCount - 1))
        if (!strcmp(declarations.names[declarations.slots[at] - 1].name,name)) return &declarations.names[declarations.slots[at] - 1];
    if (!create) return NULL;
    if (declarations.nameCount == declarations.nameCapacity) {
        declarations.nameCapacity = declarations.nameCapacity ? declarations.nameCapacity * 2 : 512;
        declarations.names = realloc(declarations.names,declarations.nameCapacity * sizeof(*declarations.names));
        if (!declarations.names) { perror("range"); exit(70); }
    }
    declarations.names[declarations.nameCount] = (Named){.name=name};
    declarations.slots[at] = ++declarations.nameCount;
    return &declarations.names[declarations.nameCount - 1];
}

static void listDeclaration(RangeNode *node, size_t unit, size_t index)
{
    if (!node->name) return;
    Named *named = namedSlot(node->name,1);
    if (named->given || named->count == named->capacity) {
        size_t capacity = named->count == named->capacity ? (named->capacity ? named->capacity * 2 : 2) : named->capacity;
        RangeNode **items = malloc(capacity * sizeof(*items));
        unsigned long long *places = malloc(capacity * sizeof(*places));
        if (!items || !places) { perror("range"); exit(70); }
        if (named->count) {
            memcpy(items,named->items,named->count * sizeof(*items));
            memcpy(places,named->places,named->count * sizeof(*places));
        }
        if (!named->given) free(named->items); /* a list given out is its holder's to read */
        free(named->places);
        named->items = items; named->places = places; named->capacity = capacity; named->given = 0;
    }
    unsigned long long place = (unsigned long long)unit << 32 | index;
    size_t at = named->count++;
    for (; at && named->places[at - 1] > place; --at) { named->items[at] = named->items[at - 1]; named->places[at] = named->places[at - 1]; }
    named->items[at] = node;
    named->places[at] = place;
}

RangeNodes rangeGraphNamed(RangeNode **units, size_t count, const char *name)
{
    RangeNodes none = {0};
    if (!name || !units) return none;
    if (declarations.units != units || declarations.count != count || declarations.arenas != rangeArenasMade) {
        // Another program: nothing listed for the last one is read again.
        free(declarations.listed); free(declarations.slots); free(declarations.names);
        memset(&declarations,0,sizeof(declarations));
        declarations.units = units;
        declarations.count = count;
        declarations.arenas = rangeArenasMade;
        declarations.listed = calloc(count ? count : 1,sizeof(*declarations.listed));
        if (!declarations.listed) { perror("range"); exit(70); }
        declarations.appends = rangeUnitAppends - 1;
    }
    if (declarations.appends != rangeUnitAppends) {
        for (size_t u = 0; u < count; ++u)
            for (; declarations.listed[u] < units[u]->itemCount; ++declarations.listed[u])
                listDeclaration(units[u]->items[declarations.listed[u]],u,declarations.listed[u]);
        declarations.appends = rangeUnitAppends;
    }
    Named *named = declarations.nameCount ? namedSlot(name,0) : NULL;
    if (!named) return none;
    named->given = 1;
    return (RangeNodes){named->items,named->count};
}

/* A top-level declaration's place in the program's order, or 0 when it is
 * not at the top of a file. Places start at 1. */
static unsigned long long placeOf(const RangeNode *node)
{
    Named *named = node->name && declarations.nameCount ? namedSlot(node->name,0) : NULL;
    for (size_t i = 0; named && i < named->count; ++i) if (named->items[i] == node) return named->places[i] + 1;
    return 0;
}

typedef struct { unsigned long long place; RangeNode *target; } Placed;

static int byPlace(const void *a, const void *b)
{
    unsigned long long x = ((const Placed *)a)->place, y = ((const Placed *)b)->place;
    return x < y ? -1 : x > y;
}

/* An application is one fact: its target holds it on an attribute, and its
 * macro's applications are those made for it. "Which declarations apply
 * @name" reads them from the macro's end, for every macro of the name, and
 * keeps the targets written at the top of a file, in the program's order.
 * An application replaced on its attribute is no longer one. */
RangeNodes rangeGraphApplying(RangeNode **units, size_t count, const char *name)
{
    RangeNodes macros = rangeGraphNamed(units,count,name), none = {0};
    Named *named = macros.count ? namedSlot(name,0) : NULL;
    if (!named) return none;
    unsigned long at = rangeUnitAppends + rangeApplicationsMade + 1;
    if (named->applyingAt == at) return (RangeNodes){named->applying,named->applyingCount};
    size_t found = 0, capacity = 0;
    Placed *placed = NULL;
    for (size_t m = 0; m < macros.count; ++m) {
        if (macros.items[m]->kind != RangeNodeMacro) continue;
        for (RangeMacroApplication *app = macros.items[m]->applications; app; app = app->another) {
            unsigned long long place = app->attribute->macroApplication == app ? placeOf(app->target) : 0;
            if (!place) continue;
            if (found == capacity) {
                capacity = capacity ? capacity * 2 : 16;
                placed = realloc(placed,capacity * sizeof(*placed));
                if (!placed) { perror("range"); exit(70); }
            }
            placed[found++] = (Placed){place,app->target};
        }
    }
    if (found) qsort(placed,found,sizeof(*placed),byPlace);
    // The list a caller may still hold stays as it was.
    RangeNode **applying = found ? malloc(found * sizeof(*applying)) : NULL;
    if (found && !applying) { perror("range"); exit(70); }
    size_t kept = 0;
    for (size_t i = 0; i < found; ++i) if (!i || placed[i].target != placed[i - 1].target) applying[kept++] = placed[i].target;
    free(placed);
    named = namedSlot(name,0);
    named->applying = applying; named->applyingCount = kept; named->applyingAt = at;
    return (RangeNodes){applying,kept};
}

RangeNode *rangeGraphUnit(RangeNode **units, size_t count, const RangeNode *node)
{
    (void)rangeGraphNamed(units,count,node->name);
    unsigned long long place = placeOf(node);
    return place ? units[(place - 1) >> 32] : NULL;
}
