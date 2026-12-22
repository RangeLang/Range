/* Lexer for the Range compiler. An interpolated string's segments are spans
 * of their own; see lexer.c. */
#ifndef RANGE_COMPILER_LEXER_H
#define RANGE_COMPILER_LEXER_H

#include <stddef.h>

typedef enum {
    RangeTokenEnd = 0,
    RangeTokenName,
    RangeTokenInteger,
    RangeTokenFloat,
    RangeTokenString,
    RangeTokenSymbol
} RangeTokenKind;

typedef struct {
    RangeTokenKind kind;
    const char *text;   /* points into the source buffer, not NUL terminated */
    size_t length;
    size_t offset;      /* byte offset of text within the whole file */
    int line;
    int column;
    /* String tokens only: span of the body between the quotes. */
    size_t bodyStart;
    size_t bodyEnd;
} RangeToken;

/* Forgets the tokens of the source just parsed. */
void rangeLexerRelease(void);

/* Called by the Range lexer: a span starts, from byte start up to end, on
 * line; a token of it; the point where lexing it fails, and why. */
void compilerSpan(long start, long end, long line);
void compilerToken(long kind, long offset, long length, long line, long column,
                   long bodyStart, long bodyEnd);
void compilerLexFailure(const char *message, long offset, long length, long line, long column);

/* The stored tokens read back: see lexer.c. */
long compilerSpans(void);
long compilerSpanStart(long span);
long compilerSpanEnd(long span);
long compilerSpanFirst(long span);
long compilerSpanTokens(long span);
long compilerTokenKind(long index);
long compilerTokenOffset(long index);
long compilerTokenLength(long index);
long compilerTokenLine(long index);
long compilerTokenColumn(long index);
long compilerTokenBodyStart(long index);
long compilerTokenBodyEnd(long index);
long compilerTokenFailure(long index);
const char *compilerTokenMessage(long index);

#endif
