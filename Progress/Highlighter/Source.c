/* The side of the compiler's Range lexer that is C, without the compiler:
 * Lexer.range and Names.range read a source through these functions and hand
 * their tokens to them. Range cannot hold a source's bytes as they are (its
 * text ends at a zero byte) nor cut a piece out of text, which is why the
 * compiler keeps the source in C, and so does this.
 *
 *   highlighterRead   reads the file: the only new function
 *   compilerText, compilerSize, compilerByte, compilerSlice
 *                     the source, its size, one byte, and a piece of it
 *   compilerSourcePath
 *                     the source's path, kept with its names and not shown
 *   compilerSpan, compilerToken, compilerLexFailure
 *                     what the lexer tells C as it goes; the parser is not
 *                     here to want it, so they do nothing
 *   compilerTokenError, compilerRefuse
 *                     the same for the checks beside a function the index
 *                     borrows (Separators.range, Pairs.range); no one runs them */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *source = NULL;
static long size = 0;
static char *piece = NULL;

long highlighterRead(const char *path)
{
    FILE *file = fopen(path,"rb");
    if (!file) return -1;
    size_t room = 1 << 16, count = 0, got;
    source = malloc(room + 1);
    while (source && (got = fread(source + count,1,room - count,file)) > 0) {
        count += got;
        if (count == room) source = realloc(source,(room *= 2) + 1);
    }
    fclose(file);
    if (!source) return -1;
    source[count] = 0;
    size = (long)count;
    return size;
}

const char *compilerText(void) { return source; }
const char *compilerSourcePath(long at) { (void)at; return ""; }
long compilerSize(void) { return size; }
long compilerByte(long at) { return at >= 0 && at < size ? (unsigned char)source[at] : 0; }

const char *compilerSlice(long start, long length)
{
    if (start < 0 || length < 0 || start > size - length) length = start = 0;
    free(piece);
    piece = malloc((size_t)length + 1);
    if (!piece) abort();
    memcpy(piece,source + start,(size_t)length);
    piece[length] = 0;
    return piece;
}

void compilerSpan(long start, long end, long line) { (void)start; (void)end; (void)line; }

void compilerToken(long kind, long offset, long length, long line, long column, long bodyStart, long bodyEnd)
{
    (void)kind; (void)offset; (void)length; (void)line; (void)column; (void)bodyStart; (void)bodyEnd;
}

void compilerLexFailure(long reason, long offset, long length, long line, long column)
{
    (void)reason; (void)offset; (void)length; (void)line; (void)column;
}

void compilerTokenError(long source, long line, long column, const char *category, const char *message)
{
    (void)source; (void)line; (void)column; (void)category; (void)message;
}
void compilerRefuse(long source) { (void)source; }
