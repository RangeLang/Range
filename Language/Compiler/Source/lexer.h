/* Lexer for the Range compiler.
 *
 * Operates over an explicit [start, end) span so that interpolated string
 * segments can be lexed re-entrantly without copying source. The Range
 * lexer lexes every span before the parse; see lexer.c. */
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

typedef struct {
    const char *path;
    const char *source;
    size_t length;
    size_t cursor;
    int line;
    int column;
    /* The span's tokens that the Range lexer gave, as positions in
     * lexer.c's list: the next one read, and the one after its last. */
    size_t next, last;
    /* Set when lexing fails; the compiler reports and exits. */
    char error[512];
    int failed;
} RangeLexer;

void rangeLexerInit(RangeLexer *lexer, const char *path,
                    const char *source, size_t start, size_t end, int line);
int rangeLexerNext(RangeLexer *lexer, RangeToken *token);
int rangeTokenIs(const RangeToken *token, const char *text);
void rangeLexerFail(RangeLexer *lexer, const RangeToken *token,
                    const char *format, ...);

/* Forgets the tokens of the source just parsed. */
void rangeLexerRelease(void);

/* Called by the Range lexer: a span starts, from byte start up to end, on
 * line; a token of it; the point where lexing it fails, and why: 1 a string
 * left open, 2 an escape left open, 3 an interpolation left open, 4 a
 * symbol Range refuses (== && ||), 5 a byte no token starts with. */
void compilerSpan(long start, long end, long line);
void compilerToken(long kind, long offset, long length, long line, long column,
                   long bodyStart, long bodyEnd);
void compilerLexFailure(long reason, long offset, long length, long line, long column);

/* The stored tokens read back: see lexer.c. */
long compilerSpans(void);
long compilerSpanStart(long span);
long compilerSpanEnd(long span);
long compilerSpanFirst(long span);
long compilerSpanTokens(long span);
long compilerTokenCount(void);
long compilerTokenKind(long index);
long compilerTokenOffset(long index);
long compilerTokenLength(long index);
long compilerTokenLine(long index);
long compilerTokenColumn(long index);
long compilerTokenBodyStart(long index);
long compilerTokenBodyEnd(long index);
long compilerTokenFailure(long index);
void rangeLexerFailureText(long index, const char *source, char *out, size_t size);

#endif
