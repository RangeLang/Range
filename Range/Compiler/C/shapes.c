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


