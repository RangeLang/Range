/* The program's declarations by name, and a structural dump for debugging. */
#ifndef RANGE_COMPILER_GRAPH_H
#define RANGE_COMPILER_GRAPH_H

#include "model.h"
#include <stdio.h>

void rangeGraphWriteTree(FILE *output, const RangeNode *node, int depth);

/* The program's top-level declarations of one name, in the program's order. */
typedef struct { RangeNode **items; size_t count; } RangeNodes;
RangeNodes rangeGraphNamed(RangeNode **units, size_t count, const char *name);
/* The top-level declarations a macro of this name is applied to, in the
 * program's order: its applications, read from the macro's end. */
/* The file a top-level declaration is in, or NULL. */
RangeNode *rangeGraphUnit(RangeNode **units, size_t count, const RangeNode *node);
RangeNodes rangeGraphApplying(RangeNode **units, size_t count, const char *name);

#endif
