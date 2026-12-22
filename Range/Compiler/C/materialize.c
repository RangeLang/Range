/* Writable counterpart of the syntax projections in model.c. Range owns
 * the tree and its traversal. These handles live in the compilation arena;
 * no pointer into a Range string or array is retained. */
#include "parser.h"

#ifndef RANGE_SEED
#include <stdlib.h>
#include <string.h>

RangeNode *compilerNode(RangeParser *p, const char *kind, long line, long column, const char *name)
{
    RangeNodeKind k = RangeNodeUnit;
    while (k < RangeNodeKindCount && strcmp(rangeNodeKindName(k), kind)) ++k;
    if (k == RangeNodeKindCount) abort();
    RangeNode *node = rangeNodeCreate(p->arena, k, p->path, (int)line, (int)column);
    if (*name) node->name = rangeArenaIntern(p->arena, name, strlen(name));
    return node;
}

void compilerLink(RangeParser *p, RangeNode *node, const char *slot, RangeNode *child)
{
    if (!child) return;
    if (!strcmp(slot, "item")) rangeNodeAppend(p->arena, node, child);
    else if (!strcmp(slot, "a")) node->a = child;
    else if (!strcmp(slot, "b")) node->b = child;
    else if (!strcmp(slot, "c")) node->c = child;
    else if (!strcmp(slot, "annotations")) node->annotations = child;
    else if (!strcmp(slot, "generics")) node->generics = child;
    else if (!strcmp(slot, "reference")) node->rhsReference = child;
    else abort();
}

void compilerMark(RangeNode *node, const char *mark)
{
    if (!strcmp(mark, "optional")) node->flags |= RangeFlagOptional;
    else if (!strcmp(mark, "macroType")) node->flags |= RangeFlagMacroType;
    else if (!strcmp(mark, "function")) node->flags |= RangeFlagFunction;
    else if (!strcmp(mark, "application")) node->flags |= RangeFlagApplication;
    else if (!strcmp(mark, "many")) node->flags |= RangeFlagMany;
    else if (!strcmp(mark, "binding")) node->flags |= RangeFlagBinding;
    else if (!strcmp(mark, "open")) node->flags |= RangeFlagOpen;
    else if (!strcmp(mark, "environment")) node->flags |= RangeFlagEnvironment;
    else if (!strcmp(mark, "provided")) node->environment = node->name;
    else if (!strcmp(mark, "extern")) node->flags |= RangeFlagExtern;
    else if (!strcmp(mark, "builtin")) node->flags |= RangeFlagBuiltin;
    else if (!strcmp(mark, "implicit")) node->flags |= RangeFlagImplicit;
    else if (!strcmp(mark, "default")) node->flags |= RangeFlagLiteral;
    else if (!strcmp(mark, "value")) node->flags |= RangeFlagValue;
    else if (!strcmp(mark, "read")) node->integer = RangeNameRead;
    else if (!strcmp(mark, "bind")) node->integer = RangePatternBind;
    else if (!strcmp(mark, "row")) node->integer = RangePatternRow;
    else abort();
}

void compilerOrdinal(RangeNode *node, long position) { node->integer = position; }

void compilerType(RangeParser *p, RangeNode *node, const char *name)
{
    node->typeName = rangeArenaIntern(p->arena, name, strlen(name));
}

void compilerExtent(RangeNode *node, long start, long end, long rhs)
{
    if (rhs) { node->rhsStart = start; node->rhsEnd = end; }
    else { node->spanStart = start; node->spanEnd = end; }
}

#endif
