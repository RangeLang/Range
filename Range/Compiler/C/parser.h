/* Parser for the Range compiler. */
#ifndef RANGE_COMPILER_PARSER_H
#define RANGE_COMPILER_PARSER_H

#include "model.h"
#include "lexer.h"

typedef struct {
    RangeArena *arena;
    const char *path;
    const char *source;
    char error[512];
    int failed;
} RangeParser;

#endif
