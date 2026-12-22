/* Declarations shaped by their values. A construct that applies a macro
 * marked @specializes, such as @list, can have different members for each
 * value of a value generic: Vector<dimensions: 2> holds x and y, and
 * Vector<dimensions: 3> holds x, y and z. Macros run on declarations, so
 * before anything resolves the construct is copied once for each set of
 * values the program writes for its value generics, each copy holding those
 * values as its defaults; every macro then runs on each copy as on any
 * declaration, and a specialization with those values is a specialization
 * of the copy. A copy is named as the specialization is written,
 * `Vector<dimensions: 3>`, so a splice of #target.name names it. */
#include "compiler.h"
#include <stdio.h>
#include <string.h>

static int same_(const char *a, const char *b) { return a && b && !strcmp(a,b); }

/* A macro declared at the top level of some unit, by name. */
static RangeNode *macroNamed(RangeNode **units, size_t count, const char *name)
{
    for (size_t u = 0; u < count; ++u) for (size_t i = 0; i < units[u]->itemCount; ++i) {
        RangeNode *item = units[u]->items[i];
        if (item->kind == RangeNodeMacro && same_(item->name,name)) return item;
    }
    return NULL;
}

static int applies(const RangeNode *node, const char *name)
{
    for (size_t i = 0; node->c && i < node->c->itemCount; ++i)
        if (same_(node->c->items[i]->name,name)) return 1;
    return 0;
}

/* Whether a construct applies a macro that applies @specializes. */
static int shaped(RangeNode **units, size_t count, const RangeNode *node)
{
    if (node->kind != RangeNodeConstruct || !node->generics) return 0;
    for (size_t i = 0; node->c && i < node->c->itemCount; ++i) {
        RangeNode *macro = macroNamed(units,count,node->c->items[i]->name);
        if (macro && applies(macro,"specializes")) return 1;
    }
    return 0;
}

/* The integer a value generic holds by default, or written as an argument. */
static int integerOf(RangeNode *value, long long *out)
{
    if (!value) return 0;
    if (value->kind == RangeNodeInteger) { *out = value->integer; return 1; }
    if (value->kind == RangeNodeUnary && value->name && !strcmp(value->name,"-") && value->a && value->a->kind == RangeNodeInteger) {
        *out = -value->a->integer;
        return 1;
    }
    return 0;
}

/* The values these generic arguments give the declaration's value
 * generics, the defaults where none is written; 0 when one is not a written
 * integer, which no copy can be made for. */
static int argumentValues(RangeNode *declaration, RangeNode *arguments, long long *values, size_t *count)
{
    *count = 0;
    RangeNode *generics = declaration->shapedFrom && !declaration->generics ? declaration->shapes : declaration->generics;
    for (size_t i = 0; generics && i < generics->itemCount; ++i) {
        RangeNode *generic = generics->items[i];
        if (generic->kind == RangeNodeTypeParameter) continue;
        RangeNode *value = rangeNodeRHS(generic);
        for (size_t j = 0; arguments && j < arguments->itemCount; ++j)
            if (same_(arguments->items[j]->name,generic->name)) value = arguments->items[j]->a;
        if (*count >= 8 || !integerOf(value,&values[*count])) return 0;
        ++*count;
    }
    return *count > 0;
}

/* A copy of what was written, before anything resolved it; a method's or
 * member's owner is the copy. */
static RangeNode *copyWritten(RangeArena *arena, const RangeNode *node, const RangeNode *from, RangeNode *to)
{
    if (!node) return NULL;
    RangeNode *copy = rangeArenaAllocate(arena,sizeof(*copy));
    *copy = *node;
    if (copy->owner == from) copy->owner = to;
    copy->items = NULL; copy->itemCount = copy->itemCapacity = 0;
    if (!to) to = copy, from = node;
    copy->a = copyWritten(arena,node->a,from,to);
    copy->b = copyWritten(arena,node->b,from,to);
    copy->c = copyWritten(arena,node->c,from,to);
    copy->annotations = copyWritten(arena,node->annotations,from,to);
    copy->generics = copyWritten(arena,node->generics,from,to);
    copy->rhsReference = copyWritten(arena,node->rhsReference,from,to);
    for (size_t i = 0; i < node->itemCount; ++i) rangeNodeAppend(arena,copy,copyWritten(arena,node->items[i],from,to));
    return copy;
}

/* The copy of `declaration` for these values, made the first time. */
static void shapeCopy(RangeArena *arena, RangeNode *unit, RangeNode *declaration, const long long *values, size_t count, RangeNode *use)
{
    for (size_t i = 0; declaration->shapes && i < declaration->shapes->itemCount; ++i) {
        long long held[8];
        size_t n;
        if (argumentValues(declaration->shapes->items[i],NULL,held,&n) && !memcmp(held,values,count * sizeof(*held))) return;
    }
    RangeNode *copy = copyWritten(arena,declaration,NULL,NULL);
    char name[512];
    size_t length = (size_t)snprintf(name,sizeof(name),"%s<",declaration->name);
    for (size_t i = 0, v = 0; i < copy->generics->itemCount; ++i) {
        RangeNode *generic = copy->generics->items[i];
        if (generic->kind == RangeNodeTypeParameter) continue;
        RangeNode *value = rangeNodeRHS(generic);
        if (value->kind == RangeNodeUnary) value = value->a;
        long long held = values[v++];
        value->integer = held < 0 ? -held : held;
        char text[32];
        snprintf(text,sizeof(text),"%lld",value->integer);
        value->name = rangeArenaIntern(arena,text,strlen(text));
        if (held < 0 && rangeNodeRHS(generic)->kind != RangeNodeUnary) {
            RangeNode *negated = rangeNodeCreate(arena,RangeNodeUnary,value->path,value->line,value->column);
            negated->name = "-";
            negated->a = value;
            if (generic->rhsReference) generic->rhsReference = negated; else generic->a = negated;
        }
        if (length < sizeof(name)) length += (size_t)snprintf(name + length,sizeof(name) - length,"%s%s: %lld",v > 1 ? ", " : "",generic->name,held);
    }
    if (length < sizeof(name)) snprintf(name + length,sizeof(name) - length,">");
    copy->name = rangeArenaIntern(arena,name,strlen(name));
    copy->shapedFrom = declaration;
    copy->shapedAt = use;
    if (!declaration->shapes) declaration->shapes = rangeNodeCreate(arena,RangeNodeBlock,declaration->path,declaration->line,declaration->column);
    rangeNodeAppend(arena,declaration->shapes,copy);
    rangeNodeAppend(arena,unit,copy);
}

/* Every written use of a shaped declaration with generic arguments. */
static void findUses(RangeArena *arena, RangeNode **units, size_t count, RangeNode *unit, RangeNode *declaration, RangeNode *node)
{
    if (!node) return;
    if ((same_(node->name,declaration->name) || same_(node->typeName,declaration->name)) && node->generics
        && node->generics->itemCount && node->generics->items[0]->kind == RangeNodeArgument) {
        long long values[8];
        size_t n;
        if (argumentValues(declaration,node->generics,values,&n)) shapeCopy(arena,unit,declaration,values,n,node);
    }
    findUses(arena,units,count,unit,declaration,node->a);
    findUses(arena,units,count,unit,declaration,node->b);
    findUses(arena,units,count,unit,declaration,node->c);
    findUses(arena,units,count,unit,declaration,node->generics);
    findUses(arena,units,count,unit,declaration,node->rhsReference);
    findUses(arena,units,count,unit,declaration,node->annotations);
    for (size_t i = 0; i < node->itemCount; ++i) findUses(arena,units,count,unit,declaration,node->items[i]);
}

/* Names written bare: a macro parameter declared `Names` takes the bare
 * names written from its label on, `names: width, height, depth`, and holds
 * them as their text apart by spaces, "width height depth", a String. The
 * names are read before anything resolves, so none is looked up. */
static RangeNode *namesParameter(RangeNode *macro)
{
    for (size_t i = 0; macro && i < macro->itemCount; ++i)
        if (macro->items[i]->b && macro->items[i]->b->kind == RangeNodeName && same_(macro->items[i]->b->name,"Names")) return macro->items[i];
    return NULL;
}

static void nameArguments(RangeArena *arena, RangeNode **units, size_t count, RangeNode *node)
{
    if (!node) return;
    if (node->kind == RangeNodeAttribute && node->name) {
        RangeNode *macro = macroNamed(units,count,node->name), *parameter = namesParameter(macro);
        for (size_t i = 0; parameter && i < node->itemCount; ++i) {
            RangeNode *first = node->items[i];
            if (first->kind != RangeNodeArgument || !same_(first->name,parameter->name) || !first->a || first->a->kind != RangeNodeName) continue;
            char text[512];
            size_t length = (size_t)snprintf(text,sizeof(text),"\"%s",first->a->name), end = i + 1;
            while (end < node->itemCount && node->items[end]->kind == RangeNodeArgument && !node->items[end]->name
                   && node->items[end]->a && node->items[end]->a->kind == RangeNodeName && !node->items[end]->a->generics) {
                if (length < sizeof(text)) length += (size_t)snprintf(text + length,sizeof(text) - length," %s",node->items[end]->a->name);
                ++end;
            }
            if (length < sizeof(text)) length += (size_t)snprintf(text + length,sizeof(text) - length,"\"");
            if (length >= sizeof(text)) continue;
            RangeNode *string = rangeNodeCreate(arena,RangeNodeString,first->a->path,first->a->line,first->a->column);
            string->source = rangeArenaIntern(arena,text,length);
            string->spanStart = 0;
            string->spanEnd = length;
            RangeNode *part = rangeNodeCreate(arena,RangeNodeStringPart,first->a->path,first->a->line,first->a->column);
            part->flags = RangeFlagLiteral;
            part->name = rangeArenaIntern(arena,text + 1,length - 2);
            part->integer = (long long)(length - 2);
            rangeNodeAppend(arena,string,part);
            first->a = string;
            // The names after the first were written as arguments of their own.
            memmove(node->items + i + 1,node->items + end,(node->itemCount - end) * sizeof(*node->items));
            node->itemCount -= end - i - 1;
        }
        return;
    }
    nameArguments(arena,units,count,node->a);
    nameArguments(arena,units,count,node->b);
    nameArguments(arena,units,count,node->c);
    nameArguments(arena,units,count,node->generics);
    nameArguments(arena,units,count,node->annotations);
    for (size_t i = 0; i < node->itemCount; ++i) nameArguments(arena,units,count,node->items[i]);
}

/* The construct named name marked @environment, among node's declarations
 * and those they nest. */
static RangeNode *environmentThing(RangeNode *node, const char *name)
{
    for (size_t i = 0; node && i < node->itemCount; ++i) {
        RangeNode *item = node->items[i];
        if (item->kind != RangeNodeConstruct) continue;
        if ((item->flags & RangeFlagEnvironment) && same_(item->name,name)) return item;
        RangeNode *nested = environmentThing(item,name);
        if (nested) return nested;
    }
    return NULL;
}

/* A member whose declared type is marked @environment provides it, by its
 * own name: `let spacing: Spacing(gap: 12)` provides `spacing`. A reader,
 * `@environment spacing: Spacing`, only reads. */
static void environmentProviders(RangeNode **units, size_t count, RangeNode *node)
{
    if (!node) return;
    if (rangeNodeDeclaresValue(node->kind) && node->typeName && !node->environment && !(node->flags & RangeFlagMacroType))
        for (size_t u = 0; u < count && !node->provided; ++u)
            if (environmentThing(units[u],node->typeName)) node->provided = node->name;
    for (size_t i = 0; i < node->itemCount; ++i) environmentProviders(units,count,node->items[i]);
}

void shapeDeclarations(RangeArena *arena, RangeNode **units, size_t count, int landed)
{
    for (size_t u = 0; u < count; ++u) environmentProviders(units,count,units[u]);
    for (size_t u = 0; u < count; ++u) nameArguments(arena,units,count,units[u]);
    // A `Names` parameter holds the names' text.
    for (size_t u = 0; u < count; ++u) for (size_t i = 0; i < units[u]->itemCount; ++i) {
        RangeNode *parameter = units[u]->items[i]->kind == RangeNodeMacro ? namesParameter(units[u]->items[i]) : NULL;
        if (parameter) parameter->b->name = "String";
    }
    for (size_t u = 0; !landed && u < count; ++u) for (size_t i = 0, n = units[u]->itemCount; i < n; ++i) {
        RangeNode *declaration = units[u]->items[i];
        if (declaration->shapedFrom || !shaped(units,count,declaration)) continue;
        // The defaults always have a copy: a bare `Vector` names it.
        long long values[8];
        size_t m;
        if (argumentValues(declaration,NULL,values,&m)) shapeCopy(arena,units[u],declaration,values,m,NULL);
        for (size_t w = 0; w < count; ++w) findUses(arena,units,count,units[u],declaration,units[w]);
    }
}

/* The declaration a specialization with these generic arguments is of: the
 * copy holding their values, or the declaration itself. */
RangeNode *shapeFor(RangeNode *declaration, RangeNode *arguments)
{
    if (!declaration->shapes || declaration->shapedFrom) return declaration;
    long long values[8];
    size_t n;
    if (!argumentValues(declaration,arguments,values,&n)) return declaration;
    for (size_t i = 0; i < declaration->shapes->itemCount; ++i) {
        long long held[8];
        size_t m;
        RangeNode *copy = declaration->shapes->items[i];
        if (argumentValues(copy,NULL,held,&m) && m == n && !memcmp(held,values,n * sizeof(*held))) return copy;
    }
    return declaration;
}

/* Once its macros have run, a copy is an ordinary construct: its value
 * generics have done their work, so they are set aside, and it is typed in
 * place as a declaration without generics is. Its type parameters, if any,
 * stay. */
void settleShapes(RangeNode **units, size_t count)
{
    for (size_t u = 0; u < count; ++u) for (size_t i = 0; i < units[u]->itemCount; ++i) {
        RangeNode *copy = units[u]->items[i];
        if (!copy->shapedFrom || !copy->generics) continue;
        int types = 0;
        for (size_t g = 0; g < copy->generics->itemCount; ++g)
            if (copy->generics->items[g]->kind == RangeNodeTypeParameter) types = 1;
        if (types) continue;
        copy->shapes = copy->generics;
        copy->generics = NULL;
    }
}


