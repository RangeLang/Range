/* Filesystem and arena operations for the Range driver, and the passes
 * that still run in C after the parse. */
#define _XOPEN_SOURCE 700
#include "compiler.h"
#include "parser.h"
#include "graph.h"
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <mach-o/dyld.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifndef RANGE_SEED
/* Keep errno across the return to Range: copying a String can change it.
 * In particular, readdir with no result need not be an error. */
static int fileError;

const char *compilerFileError(void)
{
    return fileError ? strerror(fileError) : "";
}

long compilerFileKind(const char *path)
{
    struct stat info;
    if (lstat(path, &info) != 0) { fileError = errno; return -1; }
    int link = S_ISLNK(info.st_mode);
    if (link && stat(path, &info) != 0) { fileError = errno; return -1; }
    if (S_ISDIR(info.st_mode)) return link ? 3 : 2;
    return S_ISREG(info.st_mode) ? 1 : 0;
}

DIR *compilerDirectory(const char *path)
{
    DIR *directory = opendir(path);
    if (!directory) fileError = errno;
    return directory;
}

const char *compilerEntry(DIR *directory)
{
    errno = 0;
    struct dirent *entry = readdir(directory);
    if (!entry) fileError = errno;
    return entry ? entry->d_name : "";
}

const char *compilerRealPath(const char *path)
{
    static char resolved[PATH_MAX];
    if (realpath(path, resolved)) return resolved;
    fileError = errno;
    return "";
}
#endif

static char *readFile(const char *path, size_t *size)
{
    FILE *stream = fopen(path, "rb");
    if (!stream) return NULL;
    if (fseek(stream, 0, SEEK_END) != 0) { fclose(stream); return NULL; }
    long length = ftell(stream);
    if (length < 0 || fseek(stream, 0, SEEK_SET) != 0) { fclose(stream); return NULL; }
    char *buffer = malloc((size_t)length + 1);
    if (!buffer) { fclose(stream); return NULL; }
    if (fread(buffer, 1, (size_t)length, stream) != (size_t)length) {
        fclose(stream); free(buffer); return NULL;
    }
    fclose(stream);
    buffer[length] = '\0';
    *size = (size_t)length;
    return buffer;
}

/* The compiler as a command, driven one step at a time by its Range driver
 * (Range/Compiler/Range/Driver.range): Range takes the command's words,
 * reads each source into nodes, and C resolves them. */
static struct {
    RangeArena arena;
    RangeParser reader;
    int quiet, listing, checkOnly;
    RangeNode **units;
    size_t unitCount;
    int failures;
    char *source;
    size_t size;
} compilation;

/* Ends the compilation: what it allocated is freed. */
long compilerEnd(void)
{
    int status = compilation.failures ? 65 : 0;
    free(compilation.units);
    free(compilation.source);
    rangeArenaDestroy(&compilation.arena);
    memset(&compilation,0,sizeof(compilation));
    return status;
}

long compilerBegin(long count, long quiet, long listing, long checkOnly)
{
    compilation.units = calloc((size_t)count, sizeof(*compilation.units));
    if (!compilation.units) return 0;
    compilation.quiet = quiet;
    compilation.listing = listing;
    compilation.checkOnly = checkOnly;
    rangeArenaInit(&compilation.arena);
    rangeGraphInitTypes(&compilation.arena);
    return 1;
}

/* The driver's path is borrowed for this call; nodes keep it in the arena. */
RangeParser *compilerRead(const char *path)
{
    compilation.source = readFile(path, &compilation.size);
    if (!compilation.source) {
        fprintf(stderr, "cannot read %s\n", path);
        return NULL;
    }
    compilation.reader = (RangeParser){.arena = &compilation.arena, .source = compilation.source,
        .path = rangeArenaIntern(&compilation.arena, path, strlen(path))};
    return &compilation.reader;
}

/* The source just read, for Range to lex: its text, which ends for Range at
 * a zero byte, its size in bytes, and any byte of it, zero past its end. */
const char *compilerText(void) { return compilation.source; }
long compilerSize(void) { return (long)compilation.size; }

/* Legacy slices for passes that still use the current compilation's arena.
 * The scanner and name index use counted Source slices directly. */
const char *compilerSlice(long start, long length)
{
    if (start < 0 || length < 0 || (size_t)(start + length) > compilation.size) return "";
    return rangeArenaIntern(&compilation.arena, compilation.source + start, (size_t)length);
}
long compilerByte(long at)
{
    return at >= 0 && (size_t)at < compilation.size ? (unsigned char)compilation.source[at] : 0;
}

/* The seed starts with no tree. For syntax the outline cannot represent
 * yet, keep the bootstrap parser's detailed diagnostic. */
static RangeNode *finishTree(RangeParser *reader, RangeNode *unit, size_t size, char *error, size_t capacity)
{
    if (reader->failed) {
        snprintf(error, capacity, "%s", reader->error);
        return NULL;
    }
    if (!unit) {
#ifndef RANGE_SEED
        if (getenv("RANGE_TRACE_PARSE")) fprintf(stderr, "bootstrap parse: %s\n", reader->path);
#endif
        return rangeParseUnit(reader->arena, reader->path, reader->source, size, error, capacity);
    }
    error[0] = '\0';
    unit->source = rangeArenaIntern(reader->arena, reader->source, size);
    return unit;
}

void compilerParse(RangeParser *reader, RangeNode *tree, long show)
{
    char error[512];
    RangeNode *unit = finishTree(reader, tree, compilation.size, error, sizeof(error));
    free(compilation.source);
    compilation.source = NULL;
    rangeLexerRelease();
    if (!unit) { fprintf(stderr, "%s\n", error); compilation.failures += 1; return; }
    compilation.units[compilation.unitCount++] = unit;
    if (show) rangeGraphWriteTree(stdout, unit, 0);
}

#ifndef RANGE_SEED
/* An error of a check that reads tokens and refuses the source itself
 * (Pairs.range, Separators.range, Adjacent.range): it has no node to hang
 * on, so it is written at once, and counted with the parser's. */
void compilerTokenError(long index, long line, long column, const char *category, const char *message)
{
    (void)index;
    fprintf(stderr, "%s:%ld:%ld: error[%s]: %s\n", compilation.reader.path, line, column, category, message);
    compilation.failures += 1;
}
/* The source just read is refused by a check and never parsed: its text and
 * tokens are let go. Its errors were counted as they were written. */
void compilerRefuse(long index)
{
    (void)index;
    free(compilation.source);
    compilation.source = NULL;
    rangeLexerRelease();
}
const char *compilerTokenMessage(long index)
{
    static char message[384];
    rangeLexerFailureText(index, compilation.source, message, sizeof(message));
    return message;
}
void compilerForget(long index)
{
    (void)index;
    for (long span = 0, spans = compilerSpans(); span < spans; ++span) {
        long last = compilerSpanFirst(span) + compilerSpanTokens(span) - 1;
        if (compilerSpanTokens(span) && compilerTokenFailure(last)) compilation.failures += 1;
    }
    free(compilation.source);
    compilation.source = NULL;
    rangeLexerRelease();
}
#endif

long compilerMatch(const char *name, const char *input)
{
    if (compilation.failures) return 65;
    char error[512];
    int matched = 0;
    if (!matchLiteralRule(&compilation.arena, compilation.units, compilation.unitCount,
                          name, input, &matched, error, sizeof(error))) {
        fprintf(stderr,"%s\n",error);
        return 65;
    }
    printf("match=%s\n",matched ? "true" : "false");
    return 0;
}

long compilerWrite(const char *output, const char *liveEntry, long asWritten,
                   long checking, long tracing, long object)
{
    RangeArena *arena = &compilation.arena;
    RangeNode **units = compilation.units;
    size_t unitCount = compilation.unitCount;
    int failures = compilation.failures, quiet = compilation.quiet;
    /* A source that was not read whole declares names nobody sees, and macros
     * do not run: what is missing then is not the program's mistake. The
     * errors already written are the ones to fix first. */
    if (failures) {
        fprintf(stderr,"compilation failed: %d error%s\n",failures,failures == 1 ? "" : "s");
        return 65;
    }
    SourceReport report = {.arena=arena,.units=units,.count=unitCount,.quiet=quiet,.listing=compilation.listing};
    char error[512];
    // A type written twice is said alone: no name of it means one thing, so nothing after it is sound.
    diagnoseDuplicates(&report);
    int twice = report.errors != 0;
    // Constructs a @specializes macro shapes are copied per written value first.
    if (!twice) shapeDeclarations(arena,units,unitCount);
    int resolved = !twice && unitCount && resolveGraphApplications(arena,units,unitCount,error,sizeof(error));
    if (unitCount && !resolved && !twice) sourceDiagnostic(&report,NULL,0,"resolution","%s",error);
    // Build the graph, apply macros and merge their output, then resolve names.
    Typer *typer = resolved ? diagnoseMacroApplications(&report) : NULL;
    for (size_t u = 0; !twice && u < unitCount; ++u) diagnoseSourceNode(&report,NULL,units[u],0);
    if (!twice) diagnoseDuplicates(&report);
    for (size_t u = 0; !twice && u < unitCount; ++u) diagnoseBuiltinFunctions(&report,units[u]);
    if (typer) typeCheck(typer);
    for (size_t u = 0; report.listing && u < unitCount; ++u) listMembers(&report,units[u]);
    if (typer && !report.errors) gpuSource(typer);
    int written = typer && !report.errors && !compilation.checkOnly &&
        emitNative(&report,typer,output,asWritten,checking,tracing,object,*liveEntry ? liveEntry : NULL);
    if (typer) diagnoseWritten(typer);
    writeSourceDiagnostics(&report,stderr);
    if (report.errors) {
        if (quiet) fprintf(stderr,"compilation failed: %zu error%s\n",report.errors,report.errors == 1 ? "" : "s");
        else fprintf(stderr,"compilation failed: %zu error%s, %zu C implementation warnings\n",report.errors,report.errors == 1 ? "" : "s",report.warnings);
        return 65;
    }
    if (compilation.checkOnly) return 0;
    if (quiet) {
        if (!written) fprintf(stderr,"checked %zu sources; no block applies @main, so no program was written\n",unitCount);
        return written ? 0 : 66;
    }
    if (written) fprintf(stderr,"wrote %s; %zu C implementation warnings\n",output,report.warnings);
    else fprintf(stderr,"checked %zu sources; no block applies @main, so no executable was written; %zu C implementation warnings\n",unitCount,report.warnings);
    return 0;
}

#ifndef RANGE_LANGUAGE_DIR
#define RANGE_LANGUAGE_DIR "Range/Language"
#endif

const char *compilerProgram(void)
{
    static char real[PATH_MAX];
    char program[PATH_MAX];
    uint32_t size = sizeof(program);
    if (_NSGetExecutablePath(program, &size) || !realpath(program, real)) return "";
    return real;
}

/* The folder holding the language's sources, which Command Range compiles a
 * program with: `Language` beside the running program, links followed, so an
 * unpacked release works wherever it is put (Tools/package-range), or else
 * the folder fixed when the compiler was built. */
const char *compilerLanguage(void)
{
    static char found[PATH_MAX];
    if (*found) return found;
    const char *real = compilerProgram();
    struct stat status;
    if (*real) {
        const char *slash = strrchr(real, '/');
        if (slash) {
            int length = snprintf(found, sizeof(found), "%.*s/Language", (int)(slash - real), real);
            char types[PATH_MAX];
            if (length > 0 && (size_t)length < sizeof(found)
                && (!strcmp(RANGE_LANGUAGE_DIR, "Language") ||
                    ((size_t)snprintf(types, sizeof(types), "%s/Types", found) < sizeof(types)
                     && !stat(types, &status) && S_ISDIR(status.st_mode)))) return found;
        }
    }
    snprintf(found, sizeof(found), "%s", RANGE_LANGUAGE_DIR);
    return found;
}

/* Macro-built declarations use the same reader as files. */
#ifndef RANGE_SEED
RangeNode *parseText(RangeParser *reader);
#endif
RangeNode *compilerParseText(RangeArena *arena, const char *path, const char *text, size_t length,
                             char *error, size_t errorSize)
{
#ifdef RANGE_SEED
    return rangeParseUnit(arena, path, text, length, error, errorSize);
#else
    char *held = compilation.source;
    size_t heldSize = compilation.size;
    compilation.source = (char *)text;
    compilation.size = length;
    RangeParser reader = {.arena = arena, .path = path, .source = text};
    RangeNode *unit = finishTree(&reader, parseText(&reader), length, error, errorSize);
    rangeLexerRelease();
    compilation.source = held;
    compilation.size = heldSize;
    return unit;
#endif
}

#ifdef RANGE_SEED
/* The private seed takes explicit files from the build and parity checks.
 * It needs neither the command's options nor its directory traversal. */
static int comparePaths(const void *left, const void *right)
{
    return strcmp(*(const char *const *)left, *(const char *const *)right);
}

int main(int argc, char **argv)
{
    if (argc < 3) return 64;
    int tree = !strcmp(argv[1], "--tree"), object = !strcmp(argv[1], "--object");
    int first = tree ? 2 : 3;
    if (argc <= first || (!tree && !object && strcmp(argv[1], "--program"))) return 64;
    if (!compilerBegin(argc - first, 1, 0, 0)) return 70;
    for (int i = first; i < argc; ++i) {
        char path[PATH_MAX];
        if (!realpath(argv[i], path)) { perror(argv[i]); compilerEnd(); return 66; }
        argv[i] = (char *)rangeArenaIntern(&compilation.arena, path, strlen(path));
    }
    qsort(argv + first, (size_t)(argc - first), sizeof(*argv), comparePaths);
    for (int i = first; i < argc; ++i) {
        RangeParser *reader = compilerRead(argv[i]);
        if (!reader) { compilerEnd(); return 66; }
        compilerParse(reader, NULL, tree);
    }
    int status = tree ? 0 : (int)compilerWrite(argv[2], "", 0, 0, 0, object);
    int errors = (int)compilerEnd();
    return status ? status : errors;
}
#endif
