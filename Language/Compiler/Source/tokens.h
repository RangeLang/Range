#ifndef RANGE_TOKENS_H
#define RANGE_TOKENS_H

#include <stdio.h>

#include "model.h"

/* Writes what each name in a parsed unit is, one line per name; see tokens.c. */
int rangeWriteTokens(FILE *output, const RangeNode *unit, const char *source, size_t length);

#endif
