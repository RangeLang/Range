#include "model.h"

#include <stdlib.h>
#include <string.h>

#define RANGE_ARENA_BLOCK (1u << 20)

struct RangeArenaBlock {
    RangeArenaBlock *next;
    size_t used;
    size_t capacity;
    char data[];
};

/* How many arenas have begun: a program's nodes live in one, so what is
 * listed for a program is not read for the next, even at the same addresses. */
unsigned long rangeArenasMade;

void rangeArenaInit(RangeArena *arena)
{
    *arena = (RangeArena){0};
    ++rangeArenasMade;
}

void rangeArenaDestroy(RangeArena *arena)
{
    while (arena->head) {
        RangeArenaBlock *next = arena->head->next;
        free(arena->head);
        arena->head = next;
    }
    rangeArenaInit(arena);
}

void *rangeArenaAllocate(RangeArena *arena, size_t size)
{
    size = (size + 15u) & ~(size_t)15u;
    if (!arena->head || arena->head->used + size > arena->head->capacity) {
        size_t capacity = size > RANGE_ARENA_BLOCK ? size : RANGE_ARENA_BLOCK;
        RangeArenaBlock *block = malloc(sizeof(RangeArenaBlock) + capacity);
        if (!block) abort();
        block->next = arena->head;
        block->used = 0;
        block->capacity = capacity;
        arena->head = block;
    }
    void *result = arena->head->data + arena->head->used;
    arena->head->used += size;
    return result;
}

const char *rangeArenaIntern(RangeArena *arena, const char *text, size_t length)
{
    char *copy = rangeArenaAllocate(arena, length + 1);
    memcpy(copy, text, length);
    copy[length] = '\0';
    return copy;
}

RangeNode *rangeNodeCreate(RangeArena *arena, RangeNodeKind kind,
                           const char *path, int line, int column)
{
    RangeNode *node = rangeArenaAllocate(arena, sizeof(RangeNode));
    memset(node, 0, sizeof(*node));
    node->kind = kind;
    node->path = path;
    node->line = line;
    node->column = column;
    arena->nodeCount += 1;
    return node;
}

/* How many lines files have gained: what is listed by name follows it. */
unsigned long rangeUnitAppends;
/* How many macro applications have been made: what is listed by macro follows it. */
unsigned long rangeApplicationsMade;

void rangeNodeAppend(RangeArena *arena, RangeNode *node, RangeNode *item)
{
    if (node->itemCount == node->itemCapacity) {
        size_t capacity = node->itemCapacity ? node->itemCapacity * 2 : 4;
        RangeNode **items = rangeArenaAllocate(arena, capacity * sizeof(RangeNode *));
        if (node->itemCount) {
            memcpy(items, node->items, node->itemCount * sizeof(RangeNode *));
        }
        node->items = items;
        node->itemCapacity = capacity;
    }
    node->items[node->itemCount++] = item;
    if (node->kind == RangeNodeUnit) ++rangeUnitAppends;
}

static const char *const RANGE_NODE_NAMES[RangeNodeKindCount] = {
    "unit", "construct", "enum", "enumCase", "function", "macro", "main",
    "let", "state", "derived", "binding", "typeParameter", "parameter", "attribute", "block", "assign",
    "while", "return", "expressionStatement", "call", "argument",
    "memberAccess", "name", "integer", "float", "string", "stringPart",
    "case", "unary", "binary", "manyLiteral", "environment", "bindingArgument",
    "closure", "emission", "switch", "switchCase", "extension", "specialization", "type", "pattern",
    "for", "break", "continue", "functionType", "caseTest", "list"
};

/* let, state, derived, and binding: each names a value in its scope. */
int rangeNodeDeclaresValue(RangeNodeKind kind)
{
    return kind == RangeNodeLet || kind == RangeNodeState
        || kind == RangeNodeDerived || kind == RangeNodeBinding;
}

const char *rangeNodeKindName(RangeNodeKind kind)
{
    if (kind < 0 || kind >= RangeNodeKindCount) return "<invalid>";
    return RANGE_NODE_NAMES[kind];
}

static RangeNode *namedItem(const RangeNode *type, const char *name)
{
    if (type) for (size_t i = 0; i < type->itemCount; ++i)
        if (type->items[i]->name && !strcmp(type->items[i]->name,name)) return type->items[i];
    return NULL;
}

RangeNode *rangeGraphType(const RangeArena *arena, const char *name)
{
    return namedItem(arena->graphTypes,name);
}

RangeNode *rangeNodeRHS(RangeNode *node)
{
    if (node->rhsReference) return node->rhsReference;
    if (node->a) return node->a;
    if (!node->typeName && node->itemCount == 1) return node->items[0]->a;
    return NULL;
}

typedef struct {
    RangeArena *arena;
    const char *field;
    RangeNode items;
} Projection;

// A projection borrows syntax and appends links into the caller's arena.
// The request stays on the stack, so projections can nest.
RangeNode *compilerSyntaxChild(RangeNode *node, long at)
{
    switch (at) {
        case -5: return node->generics;
        case -4: return node->a;
        case -3: return node->b;
        case -2: return node->c;
        case -1: return node->rhsReference;
        default: return (size_t)at < node->itemCount ? node->items[at] : NULL;
    }
}
void compilerKeepSyntax(Projection *result, RangeNode *node)
{
    rangeNodeAppend(result->arena,&result->items,node);
}

#ifdef RANGE_SEED
// Only for building Reflection.range and the standalone C test harnesses.
static void seedWalk(Projection *result, RangeNode *node, int reads)
{
    if (!node || node->kind == RangeNodeMacro) return;
    if (reads) {
        if (node->emittedBy || node->kind == RangeNodeConstruct || node->kind == RangeNodeEnum) return;
        if (node->kind == RangeNodeName && node->integer == RangeNameRead && node->name)
            compilerKeepSyntax(result,node);
    } else {
        if (node->kind == RangeNodeFunction) return;
        if (node->kind == RangeNodeEmission && node->a && node->a->name && !strcmp(node->a->name,"graph")) {
            compilerKeepSyntax(result,node);
            return;
        }
    }
    for (long i = -4; i < (long)node->itemCount; ++i)
        if (reads || i != -1) seedWalk(result,compilerSyntaxChild(node,i),reads);
}

static long projectSyntax(Projection *result, RangeNode *node, long count, RangeNode *excluding)
{
    const char *name = result->field;
    if (node->kind == RangeNodeConstruct && !strcmp(name,"readNames")) {
        for (size_t i = 0; i < node->itemCount; ++i) seedWalk(result,node->items[i],1);
        return RangeGraphBytes;
    }
    if (node->kind == RangeNodeBlock && !strcmp(name,"graph")) {
        seedWalk(result,node,0);
        return RangeGraphLink;
    }
    int members = !strcmp(name,"members") && (node->kind == RangeNodeBlock || node->kind == RangeNodeConstruct);
    int methods = !strcmp(name,"functions") && (node->kind == RangeNodeConstruct || node->kind == RangeNodeEnum);
    int nested = !strcmp(name,"nested") && node->kind == RangeNodeConstruct;
    int cases = !strcmp(name,"cases") && node->kind == RangeNodeEnum;
    if (!members && !methods && !nested && !cases) return RangeGraphUnsupported;
    for (long i = 0; i < count; ++i) {
        RangeNode *item = node->items[i];
        if (excluding && item->emittedBy == excluding) continue;
        if ((members && rangeNodeDeclaresValue(item->kind)) || (methods && item->kind == RangeNodeFunction)
            || (nested && (item->kind == RangeNodeConstruct || item->kind == RangeNodeEnum))
            || (cases && item->kind == RangeNodeEnumCase)) compilerKeepSyntax(result,item);
    }
    return RangeGraphLink;
}
#else
_Static_assert(RangeGraphUnsupported == 0 && RangeGraphLink == 1 && RangeGraphBytes == 2, "Reflection.range storage");
long projectSyntax(Projection *result, RangeNode *node, long count, RangeNode *excluding);
const char *compilerProjectionField(Projection *result) { return result->field; }
const char *compilerSyntaxKind(RangeNode *node) { return rangeNodeKindName(node->kind); }
const char *compilerSyntaxName(RangeNode *node) { return node->name ? node->name : ""; }
long compilerSyntaxRead(RangeNode *node) { return node->integer == RangeNameRead && node->name; }
RangeNode *compilerSyntaxEmitter(RangeNode *node) { return node->emittedBy; }
long compilerSyntaxCount(RangeNode *node) { return (long)node->itemCount; }
#endif

static RangeGraphValue graphLink(RangeNode *node)
{
    return (RangeGraphValue){.count=node != NULL,.storage=RangeGraphLink,.node=node};
}

static RangeGraphValue graphBytes(const char *text)
{
    return (RangeGraphValue){.count=text != NULL,.storage=RangeGraphBytes,.text=text};
}

static RangeGraphValue graphBit(int bit)
{
    return (RangeGraphValue){.count=1,.storage=RangeGraphBit,.boolean=!!bit};
}

static RangeGraphValue graphList(RangeNode *list)
{
    return (RangeGraphValue){.collection=1,.storage=RangeGraphLink,
        .nodes=list ? list->items : NULL,.count=list ? list->itemCount : 0};
}

static RangeGraphValue projected(RangeArena *arena, RangeNode *node, const char *name, const RangeMacroApplication *law)
{
    size_t count = law && law->items < node->itemCount ? law->items : node->itemCount;
    RangeNode *excluding = law ? law->attribute : NULL;
    Projection result = {.arena=arena,.field=name};
    long storage = projectSyntax(&result,node,(long)count,excluding);
    if (!storage) return (RangeGraphValue){0};
    RangeGraphValue value = graphList(&result.items);
    value.storage = storage;
    return value;
}

RangeGraphValue rangeGraphStoredField(RangeArena *arena, RangeNode *node, const char *name)
{
    return rangeGraphFieldAt(arena,node,name,NULL);
}

/* Storage adapters expose existing relationships; the grammar decides which are legal. */
RangeGraphValue rangeGraphFieldAt(RangeArena *arena, RangeNode *node, const char *name, const RangeMacroApplication *law)
{
    // A top-level block is a Block: its fields are its body's.
    if (node->kind == RangeNodeMain && node->a) node = node->a;
    if (node->kind == RangeNodeBlock && !strcmp(name,"fileStem")) {
        if (!arena) return graphBytes("");
        const char *slash = strrchr(node->path,'/');
        const char *file = slash ? slash + 1 : node->path;
        const char *dot = strrchr(file,'.');
        return graphBytes(rangeArenaIntern(arena,file,dot ? (size_t)(dot - file) : strlen(file)));
    }
    if (!strcmp(name,"body") && node->kind == RangeNodeMacro)
        return graphLink(node->a);
    if (!strcmp(name,"parameters") && node->kind == RangeNodeMacro)
        return graphList(node);
    if (!strcmp(name,"value") && node->kind == RangeNodeReturn)
        return graphLink(node->a);
    if (node->kind == RangeNodeFunction) {
        // receiver, output, and a parameter's type are declarations: the
        // construct or enum that owns the method, or that the written type
        // names. They are absent when the type names a type parameter or
        // nothing declared.
        if (!strcmp(name,"receiver")) return graphLink(node->owner);
        if (!strcmp(name,"output")) return graphLink(node->b ? node->b->resolvedDeclaration : NULL);
        if (!strcmp(name,"body")) return graphLink(node->a);
        if (!strcmp(name,"parameters")) return graphList(node);
    }
    if (!strcmp(name,"type") && node->kind == RangeNodeParameter)
        return graphLink(node->b ? node->b->resolvedDeclaration : NULL);
    // Reflect syntax without evaluating the initializer. Even empty () is
    // an application; a bare type (which may have a rhsReference) isn't.
    if (rangeNodeDeclaresValue(node->kind)) {
        if (!strcmp(name,"hasInitializer")) return graphBit(node->a || node->itemCount || (node->flags & RangeFlagApplication));
        if (!strcmp(name,"isOptional")) return graphBit(node->flags & RangeFlagOptional);
    }
    // A member's type is the name its written type gives, generic arguments
    // and `?` aside: "Spacing" for `let spacing: Spacing(gap: 12)`, "@view"
    // for `let body: @view`; absent when none is written, as in `let x: 1`.
    if (!strcmp(name,"type") && rangeNodeDeclaresValue(node->kind)) {
        if (!node->typeName) return graphBytes(NULL);
        const char *text = node->typeName;
        if (node->flags & RangeFlagMacroType) {
            size_t length = strlen(node->typeName);
            char *written = rangeArenaAllocate(arena,length + 2);
            written[0] = '@'; memcpy(written + 1,node->typeName,length + 1);
            text = written;
        }
        return graphBytes(text);
    }
    if (!strcmp(name,"environment") && rangeNodeDeclaresValue(node->kind)) return graphBytes(node->environment);
    if (!strcmp(name,"provided") && rangeNodeDeclaresValue(node->kind)) return graphBytes(node->provided);
    if (!strcmp(name,"name") && node->kind != RangeNodeBlock && node->kind != RangeNodeReturn)
        return graphBytes(node->name);
    if (!strcmp(name,"target") && node->kind == RangeNodeMacro)
        return graphLink(node->b && node->b->resolvedDeclaration ? node->b->resolvedDeclaration : node->b);
    if (!strcmp(name,"value") && rangeNodeDeclaresValue(node->kind)) {
        RangeNode *rhs = rangeNodeRHS(node);
        if (!rhs && node->source && node->rhsEnd > node->rhsStart)
            return graphBytes(rangeArenaIntern(arena,node->source + node->rhsStart,node->rhsEnd - node->rhsStart));
        return graphLink(rhs);
    }
    if (!strcmp(name,"generics") && (node->kind == RangeNodeConstruct || node->kind == RangeNodeMacro || node->kind == RangeNodeFunction))
        return graphList(node->generics);
    if (!strcmp(name,"macros") && (node->kind == RangeNodeConstruct || node->kind == RangeNodeMacro
        || node->kind == RangeNodeFunction || node->kind == RangeNodeEnum)) {
        // The applications a declaration writes, copied: a merge may add more.
        RangeNode result = {0};
        for (size_t i = 0; node->c && i < node->c->itemCount; ++i) rangeNodeAppend(arena,&result,node->c->items[i]);
        return graphList(&result);
    }
    return projected(arena,node,name,law && law->target == node && law->specialization ? law : NULL);
}

/* The parser's node kinds are the bridge to the grammar, not a second
 * declaration of its fields. Keep identities stable across resolution. */
void rangeGraphInitTypes(RangeArena *arena)
{
    static const char *const names[RangeNodeKindCount] = {
        [RangeNodeConstruct]="Construct", [RangeNodeEnum]="Enum", [RangeNodeEnumCase]="EnumCase",
        [RangeNodeFunction]="Function", [RangeNodeMacro]="Macro", [RangeNodeBlock]="Block",
        [RangeNodeLet]="Let", [RangeNodeState]="State", [RangeNodeDerived]="Derived",
        [RangeNodeBinding]="Binding", [RangeNodeTypeParameter]="TypeParameter",
        [RangeNodeParameter]="Parameter", [RangeNodeReturn]="Return"
    };
    arena->graphTypes = rangeNodeCreate(arena,RangeNodeUnit,"<compiler>",1,1);
    for (int i = 0; i < RangeNodeKindCount; ++i) if (names[i]) {
        RangeNode *type = rangeNodeCreate(arena,RangeNodeType,"<compiler>",1,1);
        type->name = names[i];
        type->integer = i;
        arena->shapeByKind[i] = type;
        rangeNodeAppend(arena,arena->graphTypes,type);
    }
    arena->shapeByKind[RangeNodeMain] = arena->shapeByKind[RangeNodeBlock];
}

RangeNode *rangeGraphShape(const RangeArena *arena, RangeNodeKind kind)
{
    return arena->shapeByKind[kind];
}

/* An empty node distinguishes an unsupported read from a supported read
 * that returned no value. No source or child storage is traversed. */
RangeGraphValue rangeGraphAdapter(const RangeNode *shape, const char *name)
{
    RangeNode probe = {.kind=(RangeNodeKind)shape->integer,.name=""};
    return rangeGraphStoredField(NULL,&probe,name);
}

/* Negative means not exposed. With no grammar loaded, structural tools
 * can still inspect parser storage, but have no Range element types. */
int rangeGraphFieldFlags(const RangeNode *shape, const char *name)
{
    if (!shape) return -1;
    if (shape->resolvedDeclaration) {
        RangeNode *field = namedItem(shape,name);
        return field ? field->flags : -1;
    }
    RangeGraphValue raw = rangeGraphAdapter(shape,name);
    if (!raw.storage) return -1;
    return raw.collection ? RangeFlagMany : raw.count ? 0 : RangeFlagOptional;
}

/* FNV-1a over what a node's author wrote: its kind, written flags, values,
 * names, location, and written children, each child's presence marked.
 * Facts the compiler finds beside the code are not part of it. */
static uint64_t writtenBytes(uint64_t hash, const void *bytes, size_t size)
{
    for (size_t i = 0; i < size; ++i) hash = (hash ^ ((const unsigned char *)bytes)[i]) * 1099511628211ull;
    return hash;
}

static uint64_t writtenText(uint64_t hash, const char *text)
{
    unsigned char present = text != NULL;
    hash = writtenBytes(hash,&present,1);
    return text ? writtenBytes(hash,text,strlen(text) + 1) : hash;
}

static uint64_t writtenNode(uint64_t hash, const RangeNode *node)
{
    unsigned char present = node != NULL;
    hash = writtenBytes(hash,&present,1);
    if (!node) return hash;
    hash = writtenBytes(hash,&node->kind,sizeof(node->kind));
    hash = writtenBytes(hash,&node->flags,sizeof(node->flags));
    hash = writtenBytes(hash,&node->integer,sizeof(node->integer));
    hash = writtenText(hash,node->name);
    hash = writtenText(hash,node->typeName);
    hash = writtenText(hash,node->path);
    hash = writtenBytes(hash,&node->line,sizeof(node->line));
    hash = writtenBytes(hash,&node->column,sizeof(node->column));
    hash = writtenBytes(hash,&node->spanStart,sizeof(node->spanStart));
    hash = writtenBytes(hash,&node->spanEnd,sizeof(node->spanEnd));
    hash = writtenBytes(hash,&node->rhsStart,sizeof(node->rhsStart));
    hash = writtenBytes(hash,&node->rhsEnd,sizeof(node->rhsEnd));
    hash = writtenNode(hash,node->a);
    hash = writtenNode(hash,node->b);
    hash = writtenNode(hash,node->c);
    hash = writtenNode(hash,node->generics);
    hash = writtenNode(hash,node->annotations);
    hash = writtenNode(hash,node->rhsReference);
    hash = writtenBytes(hash,&node->itemCount,sizeof(node->itemCount));
    for (size_t i = 0; i < node->itemCount; ++i) hash = writtenNode(hash,node->items[i]);
    return hash;
}

uint64_t rangeWrittenHash(const RangeNode *node)
{
    return writtenNode(1469598103934665603ull,node);
}
