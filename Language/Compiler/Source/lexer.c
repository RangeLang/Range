/* The lexer's C half. The tokens come from the Range lexer
 * (Language/Compiler/Range/Lexer.range), which hands them over one call at a
 * time, span by span, before the source is parsed; the parser reads them
 * here as it read the C scanner's. Built with RANGE_SEED, the C scanner the
 * Range lexer replaced lexes instead: the seed compiler, which compiles the
 * Range lexer, uses it, as do tests that parse text of their own. */
#include "lexer.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void rangeLexerFail(RangeLexer *lexer, const RangeToken *token,
                    const char *format, ...)
{
    if (lexer->failed) return;
    char detail[384];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(detail, sizeof(detail), format, arguments);
    va_end(arguments);
    snprintf(lexer->error, sizeof(lexer->error), "%s:%d:%d: %s",
             lexer->path, token ? token->line : lexer->line,
             token ? token->column : lexer->column, detail);
    lexer->failed = 1;
}

int rangeTokenIs(const RangeToken *token, const char *text)
{
    size_t width = strlen(text);
    return token->length == width && memcmp(token->text, text, width) == 0;
}

#ifdef RANGE_SEED

/* Longest first: longer symbols must win over their prefixes. */
static const char *const RANGE_SYMBOLS[] = {
    "..<", "&&", "||", "==", "!=", "<=", ">=", "->",
    "(", ")", "{", "}", "[", "]", ",", ":", ".", "@", "?", "|", "&",
    "+", "-", "*", "/", "%", "<", ">", "!", "=", "#", "$", ";", NULL
};

void rangeLexerInit(RangeLexer *lexer, const char *path,
                    const char *source, size_t start, size_t end, int line)
{
    lexer->path = path;
    lexer->source = source;
    lexer->length = end;
    lexer->cursor = start;
    lexer->line = line;
    lexer->column = 1;
    lexer->error[0] = '\0';
    lexer->failed = 0;
}

static int isNameStart(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
static int isNameByte(int c) { return isNameStart(c) || (c >= '0' && c <= '9'); }
static int isDigit(int c) { return c >= '0' && c <= '9'; }
static int isHexDigit(int c) { return isDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

static void advance(RangeLexer *lexer)
{
    if (lexer->source[lexer->cursor] == '\n') {
        lexer->line += 1;
        lexer->column = 1;
    } else {
        lexer->column += 1;
    }
    lexer->cursor += 1;
}

/* Skips the body of a quoted string, tracking escapes and nested
 * interpolation so that a quote inside \( ... ) does not end the literal. */
static int scanStringBody(RangeLexer *lexer, RangeToken *token)
{
    advance(lexer); /* opening quote */
    token->bodyStart = lexer->cursor;
    while (1) {
        if (lexer->cursor >= lexer->length) {
            rangeLexerFail(lexer, token, "unterminated string literal");
            return 0;
        }
        char c = lexer->source[lexer->cursor];
        if (c == '"') {
            token->bodyEnd = lexer->cursor;
            advance(lexer);
            return 1;
        }
        if (c == '\\') {
            if (lexer->cursor + 1 >= lexer->length) {
                rangeLexerFail(lexer, token, "unterminated escape in string literal");
                return 0;
            }
            if (lexer->source[lexer->cursor + 1] == '(') {
                advance(lexer);
                advance(lexer);
                int depth = 0;
                while (lexer->cursor < lexer->length) {
                    char inner = lexer->source[lexer->cursor];
                    if (inner == '(') {
                        depth += 1;
                    } else if (inner == ')') {
                        if (depth == 0) break;
                        depth -= 1;
                    } else if (inner == '"') {
                        advance(lexer);
                        while (lexer->cursor < lexer->length
                               && lexer->source[lexer->cursor] != '"') {
                            if (lexer->source[lexer->cursor] == '\\') advance(lexer);
                            advance(lexer);
                        }
                    }
                    advance(lexer);
                }
                if (lexer->cursor >= lexer->length) {
                    rangeLexerFail(lexer, token, "unterminated string interpolation");
                    return 0;
                }
                advance(lexer); /* closing paren */
                continue;
            }
            advance(lexer);
            advance(lexer);
            continue;
        }
        advance(lexer);
    }
}

int rangeLexerNext(RangeLexer *lexer, RangeToken *token)
{
    memset(token, 0, sizeof(*token));
    while (lexer->cursor < lexer->length) {
        char c = lexer->source[lexer->cursor];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            advance(lexer);
            continue;
        }
        /* `///` opens a comment that runs to the next `///`, over lines. */
        if (c == '/' && lexer->cursor + 2 < lexer->length
            && lexer->source[lexer->cursor + 1] == '/' && lexer->source[lexer->cursor + 2] == '/') {
            token->line = lexer->line;
            token->column = lexer->column;
            token->offset = lexer->cursor;
            token->text = lexer->source + lexer->cursor;
            token->length = 3;
            for (int i = 0; i < 3; ++i) advance(lexer);
            while (lexer->cursor + 2 < lexer->length
                   && !(lexer->source[lexer->cursor] == '/' && lexer->source[lexer->cursor + 1] == '/'
                        && lexer->source[lexer->cursor + 2] == '/')) {
                advance(lexer);
            }
            if (lexer->cursor + 2 >= lexer->length) {
                rangeLexerFail(lexer, token, "this '///' opens a comment, and no '///' closes it");
                return 0;
            }
            for (int i = 0; i < 3; ++i) advance(lexer);
            continue;
        }
        if (c == '/' && lexer->cursor + 1 < lexer->length
            && lexer->source[lexer->cursor + 1] == '/') {
            while (lexer->cursor < lexer->length
                   && lexer->source[lexer->cursor] != '\n') {
                advance(lexer);
            }
            continue;
        }
        break;
    }

    token->line = lexer->line;
    token->column = lexer->column;
    token->offset = lexer->cursor;
    token->text = lexer->source + lexer->cursor;

    if (lexer->cursor >= lexer->length) {
        token->kind = RangeTokenEnd;
        token->length = 0;
        return 1;
    }

    char c = lexer->source[lexer->cursor];

    if (c == '"') {
        token->kind = RangeTokenString;
        if (!scanStringBody(lexer, token)) return 0;
        token->length = lexer->cursor - token->offset;
        return 1;
    }

    /* 0x then hexadecimal digits: an integer written in base 16, as in
     * 0xF2733A for a color's red, green and blue bytes. */
    if (c == '0' && lexer->cursor + 2 < lexer->length && lexer->source[lexer->cursor + 1] == 'x'
        && isHexDigit(lexer->source[lexer->cursor + 2])) {
        token->kind = RangeTokenInteger;
        advance(lexer);
        advance(lexer);
        while (lexer->cursor < lexer->length && isHexDigit(lexer->source[lexer->cursor])) advance(lexer);
        token->length = lexer->cursor - token->offset;
        return 1;
    }

    if (isDigit(c)) {
        token->kind = RangeTokenInteger;
        while (lexer->cursor < lexer->length && isDigit(lexer->source[lexer->cursor])) advance(lexer);
        /* A '.' followed by a digit begins a fraction; any other begins an
         * operator or a member, as in `0..<n` and `5.clamp`. */
        if (lexer->cursor + 1 < lexer->length && lexer->source[lexer->cursor] == '.'
            && isDigit(lexer->source[lexer->cursor + 1])) {
            token->kind = RangeTokenFloat;
            advance(lexer);
            while (lexer->cursor < lexer->length && isDigit(lexer->source[lexer->cursor])) advance(lexer);
        }
        token->length = lexer->cursor - token->offset;
        return 1;
    }

    if (isNameStart(c)) {
        token->kind = RangeTokenName;
        while (lexer->cursor < lexer->length
               && isNameByte(lexer->source[lexer->cursor])) {
            advance(lexer);
        }
        token->length = lexer->cursor - token->offset;
        return 1;
    }

    for (size_t index = 0; RANGE_SYMBOLS[index] != NULL; ++index) {
        size_t width = strlen(RANGE_SYMBOLS[index]);
        if (lexer->cursor + width <= lexer->length
            && memcmp(lexer->source + lexer->cursor, RANGE_SYMBOLS[index], width) == 0) {
            token->kind = RangeTokenSymbol;
            for (size_t step = 0; step < width; ++step) advance(lexer);
            token->length = width;
            /* `==`, `&&`, and `||` are no Range symbols; they are lexed
             * whole so the diagnostic points at them, and never accepted. */
            if (rangeTokenIs(token, "==") || rangeTokenIs(token, "&&") || rangeTokenIs(token, "||")) {
                rangeLexerFail(lexer, token, "unexpected '%.*s'", (int)width, token->text);
                return 0;
            }
            return 1;
        }
    }

    rangeLexerFail(lexer, token, "unexpected character '%c'", c);
    return 0;
}

void rangeLexerRelease(void) {}

#else

/* A span's tokens in the order the Range lexer gave them, each ended by the
 * end token or by a failure. A span is found by the byte it starts at; the
 * spans are sorted so when the parse first looks for one. */
typedef struct {
    size_t start, end;
    int line;
    size_t first, count;
} StoredSpan;

/* A token, or the point where lexing failed and why (0 for a token). */
typedef struct {
    RangeToken token;
    int failure;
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

/* What the parser reports for a failure of `reason` at `text`. */
static void storedFailureText(int reason, const char *text, size_t length, char *out, size_t size)
{
    switch (reason) {
    case 1: snprintf(out, size, "unterminated string literal"); break;
    case 2: snprintf(out, size, "unterminated escape in string literal"); break;
    case 3: snprintf(out, size, "unterminated string interpolation"); break;
    case 4: snprintf(out, size, "unexpected '%.*s'", (int)length, text); break;
    case 5: snprintf(out, size, "unexpected character '%c'", text[0]); break;
    case 6: snprintf(out, size, "this '///' opens a comment, and no '///' closes it"); break;
    default: storedAbort("a failure of no known kind");
    }
}

void compilerSpan(long start, long end, long line)
{
    if (spanCount && !spans[spanCount - 1].count) storedAbort("a span has no tokens");
    if (spanCount == spanCapacity) {
        spanCapacity = spanCapacity ? spanCapacity * 2 : 64;
        spans = realloc(spans, spanCapacity * sizeof(*spans));
        if (!spans) abort();
    }
    spans[spanCount++] = (StoredSpan){.start=(size_t)start,.end=(size_t)end,.line=(int)line,.first=tokenCount};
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

void compilerLexFailure(long reason, long offset, long length, long line, long column)
{
    StoredToken *stored = storedNext();
    stored->failure = (int)reason;
    stored->token.offset = (size_t)offset;
    stored->token.length = (size_t)length;
    stored->token.line = (int)line;
    stored->token.column = (int)column;
}

void rangeLexerRelease(void)
{
    free(spans);
    free(tokens);
    spans = NULL;
    tokens = NULL;
    spanCount = spanCapacity = tokenCount = tokenCapacity = 0;
    spansSorted = 0;
}

void rangeLexerInit(RangeLexer *lexer, const char *path,
                    const char *source, size_t start, size_t end, int line)
{
    lexer->path = path;
    lexer->source = source;
    lexer->length = end;
    lexer->cursor = start;
    lexer->line = line;
    lexer->column = 1;
    lexer->error[0] = '\0';
    lexer->failed = 0;
    if (!spansSorted) sortSpans();
    size_t low = 0, high = spanCount;
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        if (spans[middle].start < start) low = middle + 1;
        else high = middle;
    }
    if (low == spanCount || spans[low].start != start || spans[low].end != end || spans[low].line != line) {
        fprintf(stderr, "range lexer: %s has no tokens lexed for bytes %zu to %zu on line %d\n",
                path, start, end, line);
        abort();
    }
    lexer->next = spans[low].first;
    lexer->last = spans[low].first + spans[low].count;
}

/* The next token of the span. The end token is given again at every later
 * call; at a failure the lexer fails, at every later call too. */
int rangeLexerNext(RangeLexer *lexer, RangeToken *token)
{
    if (lexer->next >= lexer->last) storedAbort("a span ended with no end token");
    const StoredToken *stored = &tokens[lexer->next];
    *token = stored->token;
    token->text = lexer->source + token->offset;
    if (!stored->failure) {
        if (token->kind != RangeTokenEnd) lexer->next += 1;
        return 1;
    }
    char detail[384];
    storedFailureText(stored->failure, token->text, token->length, detail, sizeof(detail));
    rangeLexerFail(lexer, token, "%s", detail);
    return 0;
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

/* The whole source's span: its tokens are the first in the list. */
long compilerTokenCount(void)
{
    return spanCount ? (long)compilerSpanTokens(0) : 0;
}

long compilerTokenKind(long index) { return (long)tokens[index].token.kind; }
long compilerTokenOffset(long index) { return (long)tokens[index].token.offset; }
long compilerTokenLength(long index) { return (long)tokens[index].token.length; }
long compilerTokenLine(long index) { return (long)tokens[index].token.line; }
long compilerTokenColumn(long index) { return (long)tokens[index].token.column; }
long compilerTokenBodyStart(long index) { return (long)tokens[index].token.bodyStart; }
long compilerTokenBodyEnd(long index) { return (long)tokens[index].token.bodyEnd; }
long compilerTokenFailure(long index) { return (long)tokens[index].failure; }

/* The message the parser reports for the failure marker at `index`, over
 * `source`. */
void rangeLexerFailureText(long index, const char *source, char *out, size_t size)
{
    const RangeToken *token = &tokens[index].token;
    storedFailureText(tokens[index].failure, source + token->offset, token->length, out, size);
}

#endif
