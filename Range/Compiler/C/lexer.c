/* The lexer's C half: it keeps the tokens the Range lexer
 * (Range/Compiler/Lexer.range) gives for a source, span by span, and Range
 * reads them back. */
#include "lexer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A span's tokens in the order the Range lexer gave them, each ended by the
 * end token or by a failure. The spans are sorted by the byte they start at
 * when they are first read back. */
typedef struct {
    size_t start, end;
    size_t first, count;
} StoredSpan;

/* A failure ends its span and owns the message copied from Range. */
typedef struct {
    RangeToken token;
    char *failure;
} StoredToken;

static StoredSpan *spans;
static size_t spanCount, spanCapacity;
static int spansSorted;
static StoredToken *tokens;
static size_t tokenCount, tokenCapacity;

static void storedAbort(const char *what)
{
    fprintf(stderr, "range lexer: %s\n", what);
    abort();
}

void compilerSpan(long start, long end, long line)
{
    (void)line;
    if (spanCount && !spans[spanCount - 1].count) storedAbort("a span has no tokens");
    if (spanCount == spanCapacity) {
        spanCapacity = spanCapacity ? spanCapacity * 2 : 64;
        spans = realloc(spans, spanCapacity * sizeof(*spans));
        if (!spans) abort();
    }
    spans[spanCount++] = (StoredSpan){.start=(size_t)start,.end=(size_t)end,.first=tokenCount};
    spansSorted = 0;
}

static int compareSpans(const void *left, const void *right)
{
    size_t a = ((const StoredSpan *)left)->start, b = ((const StoredSpan *)right)->start;
    return a < b ? -1 : a > b;
}

static void sortSpans(void)
{
    qsort(spans, spanCount, sizeof(*spans), compareSpans);
    for (size_t i = 1; i < spanCount; ++i)
        if (spans[i].start == spans[i - 1].start) storedAbort("two spans start at one byte");
    spansSorted = 1;
}

static StoredToken *storedNext(void)
{
    if (!spanCount) storedAbort("a token came before its span");
    if (tokenCount == tokenCapacity) {
        tokenCapacity = tokenCapacity ? tokenCapacity * 2 : 1024;
        tokens = realloc(tokens, tokenCapacity * sizeof(*tokens));
        if (!tokens) abort();
    }
    spans[spanCount - 1].count += 1;
    StoredToken *stored = &tokens[tokenCount++];
    memset(stored, 0, sizeof(*stored));
    return stored;
}

void compilerToken(long kind, long offset, long length, long line, long column,
                   long bodyStart, long bodyEnd)
{
    RangeToken *token = &storedNext()->token;
    token->kind = (RangeTokenKind)kind;
    token->offset = (size_t)offset;
    token->length = (size_t)length;
    token->line = (int)line;
    token->column = (int)column;
    token->bodyStart = (size_t)bodyStart;
    token->bodyEnd = (size_t)bodyEnd;
}

void compilerLexFailure(const char *message, long offset, long length, long line, long column)
{
    StoredToken *stored = storedNext();
    size_t size = strlen(message) + 1;
    stored->failure = malloc(size);
    if (!stored->failure) abort();
    memcpy(stored->failure, message, size);
    stored->token.offset = (size_t)offset;
    stored->token.length = (size_t)length;
    stored->token.line = (int)line;
    stored->token.column = (int)column;
}

void rangeLexerRelease(void)
{
    for (size_t i = 0; i < spanCount; ++i)
        if (spans[i].count) free(tokens[spans[i].first + spans[i].count - 1].failure);
    free(spans);
    free(tokens);
    spans = NULL;
    tokens = NULL;
    spanCount = spanCapacity = tokenCount = tokenCapacity = 0;
    spansSorted = 0;
}

/* Reading the stored tokens back, for Range: the spans in the order they
 * start, the whole source's first, and every token by its position in the
 * list, a span's tokens in a row. A failure marker reads as a token at the
 * point lexing failed, with its reason. */
long compilerSpans(void)
{
    if (!spansSorted) sortSpans();
    return (long)spanCount;
}
long compilerSpanStart(long span) { return (long)spans[span].start; }
long compilerSpanEnd(long span) { return (long)spans[span].end; }
long compilerSpanFirst(long span) { return (long)spans[span].first; }
long compilerSpanTokens(long span) { return (long)spans[span].count; }

long compilerTokenKind(long index) { return (long)tokens[index].token.kind; }
long compilerTokenOffset(long index) { return (long)tokens[index].token.offset; }
long compilerTokenLength(long index) { return (long)tokens[index].token.length; }
long compilerTokenLine(long index) { return (long)tokens[index].token.line; }
long compilerTokenColumn(long index) { return (long)tokens[index].token.column; }
long compilerTokenBodyStart(long index) { return (long)tokens[index].token.bodyStart; }
long compilerTokenBodyEnd(long index) { return (long)tokens[index].token.bodyEnd; }
long compilerTokenFailure(long index) { return tokens[index].failure != NULL; }
const char *compilerTokenMessage(long index) { return tokens[index].failure; }

