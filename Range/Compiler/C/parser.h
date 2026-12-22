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
#ifdef RANGE_SEED
    RangeLexer lexer;
    RangeToken current;
    RangeToken ahead;
    int hasAhead;
    int conditionDepth;   /* trailing closures do not bind inside conditions */
    int loopHead;         /* the next bare block belongs to a possible loop */
    int genericDepth;     /* > terminates an unparenthesized generic RHS */
    int macroDepth;       /* macro bodies permit a bare implicit result */
    const char *macroTarget; /* the type the macro being read is for: `#Construct` is what it is attached to */
    const void *graphLead; /* where the macros written on the open #graph start */
    RangeNode *leading;   /* those macros, parsed again for the next line of that #graph */
    RangeNode **reference; /* inside a block C or a library implements: where its `return Type` goes */
    int functionTypes;    /* a function type may be written here: a parameter's type */
    int closureStatement; /* the next statement is a closure body's: it may be one comparison */
    RangeNode *lastValueBlock; /* even a single-value block, which folds to its expression */
    size_t previousEnd;   /* end of last consumed token, excluding trivia */
    RangeNode *bindings;  /* where a case test's `let` puts its name: a switch arm's or a for filter's */
    int negated;          /* inside the operand of `!`, where nothing binds */
    int tested;           /* a case test or a slot supplies the enum for a leading dot */
    int pattern;          /* the next argument list is a tested case's: its arguments test too */
    int slotLines;        /* the next block is a function's body: its top lines may be open slots */
    RangeNode *slotBody;  /* that body while its lines are read, for the names declared so far */
    int macroSlots;       /* the next block is a macro's own: its slots are lets typed by a type's name */
    RangeNode *macroTop;  /* that block while the macro is read */
#endif
} RangeParser;

#ifdef RANGE_SEED
RangeNode *rangeParseUnit(RangeArena *arena, const char *path,
                          const char *source, size_t length,
                          char *error, size_t errorSize);
#endif

#endif
