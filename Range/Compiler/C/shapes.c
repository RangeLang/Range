/* Declarations shaped by their values. A construct that applies a macro
 * marked @specializes, such as @list, can have different members for each
 * value of a value generic: Vector<dimensions: 2> holds x and y, and
 * Vector<dimensions: 3> holds x, y and z. Range gives one copy for each set
 * of values the program writes (Landing.range), holding them as its
 * defaults and named as the specialization is written; here a
 * specialization with those values is one of the copy. */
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

/* What the sources say by a name alone, before anything resolves. */
void shapeDeclarations(RangeArena *arena, RangeNode **units, size_t count)
{
    for (size_t u = 0; u < count; ++u) nameArguments(arena,units,count,units[u]);
    // A `Names` parameter holds the names' text.
    for (size_t u = 0; u < count; ++u) for (size_t i = 0; i < units[u]->itemCount; ++i) {
        RangeNode *parameter = units[u]->items[i]->kind == RangeNodeMacro ? namesParameter(units[u]->items[i]) : NULL;
        if (parameter) parameter->b->name = "String";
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

/* A copy is an ordinary construct: its value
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


