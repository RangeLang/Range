/* The compiler's steps, which its Range driver runs: the options and the
 * sources, reading and parsing each, and everything after the parse. */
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

typedef struct {
    const char **paths;
    size_t count;
    size_t capacity;
} Sources;

static int sourceError(const char *path)
{
    fprintf(stderr, "cannot load %s: %s\n", path, strerror(errno));
    return 0;
}

static int collectSources(RangeArena *arena, Sources *sources, const char *path, int nested)
{
    struct stat info;
    if (lstat(path, &info) != 0) return sourceError(path);
    int link = S_ISLNK(info.st_mode);
    if (link && stat(path, &info) != 0) return sourceError(path);
    if (S_ISDIR(info.st_mode)) {
        /* An explicitly supplied directory may be a symlink; recursive traversal
         * does not follow directory symlinks, which can lead outside Core or cycle. */
        if (nested && link) return 1;
        DIR *directory = opendir(path);
        if (!directory) return sourceError(path);
        int ok = 1;
        for (;;) {
            errno = 0;
            struct dirent *entry = readdir(directory);
            if (!entry) {
                if (errno) ok = sourceError(path);
                break;
            }
            if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
            size_t length = strlen(path) + strlen(entry->d_name) + 2;
            char *child = malloc(length);
            if (!child) abort();
            snprintf(child, length, "%s/%s", path, entry->d_name);
            ok = collectSources(arena, sources, child, 1);
            free(child);
            if (!ok) break;
        }
        closedir(directory);
        return ok;
    }
    if (!S_ISREG(info.st_mode)) {
        if (nested) return 1;
        fprintf(stderr, "cannot load %s: expected a regular file or directory\n", path);
        return 0;
    }
    size_t length = strlen(path);
    if (nested && (length < 6 || strcmp(path + length - 6, ".range"))) return 1;
    char *resolved = realpath(path, NULL);
    if (!resolved) return sourceError(path);
    if (sources->count == sources->capacity) {
        size_t capacity = sources->capacity ? sources->capacity * 2 : 16;
        const char **paths = realloc(sources->paths, capacity * sizeof(*paths));
        if (!paths) abort();
        sources->paths = paths;
        sources->capacity = capacity;
    }
    sources->paths[sources->count++] = rangeArenaIntern(arena, resolved, strlen(resolved));
    free(resolved);
    return 1;
}

static int comparePaths(const void *left, const void *right)
{
    return strcmp(*(const char *const *)left, *(const char *const *)right);
}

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
 * lexes each source and writes its nodes, and C does the rest. The steps
 * share one compilation. */
static struct {
    RangeArena arena;
    RangeParser reader;
    char **words;
    int count, capacity;
    int treeMode, lexedMode, asWritten, checking, tracing, object, quiet, listing, checkOnly;
    const char *literalMacro, *literalInput, *output, *liveEntry;
    Sources sources;
    RangeNode **units;
    size_t unitCount;
    int failures;
    /* Set when a source could not be read: the compilation ends with status. */
    int stopped, status;
    char *source;
    size_t size;
} compilation;

/* Ends the compilation: what it allocated is freed. */
static void compilerEnd(void)
{
    for (int i = 0; i < compilation.count; ++i) free(compilation.words[i]);
    free(compilation.words);
    free(compilation.units);
    free(compilation.sources.paths);
    free(compilation.source);
    rangeArenaDestroy(&compilation.arena);
    memset(&compilation,0,sizeof(compilation));
}

/* One word of the command, the program's own name first. C keeps a copy:
 * the text Range hands over is freed after the call. */
void compilerArgument(const char *text)
{
    if (compilation.count == compilation.capacity) {
        int capacity = compilation.capacity ? compilation.capacity * 2 : 16;
        char **words = realloc(compilation.words, (size_t)capacity * sizeof(*words));
        if (!words) abort();
        compilation.words = words;
        compilation.capacity = capacity;
    }
    size_t length = strlen(text);
    char *word = malloc(length + 1);
    if (!word) abort();
    memcpy(word,text,length + 1);
    compilation.words[compilation.count++] = word;
}

/* Reads the options, then finds the sources: every file named, and every
 * .range file in a folder named, sorted, each once. Returns how many there
 * are, or, when the compilation ends here, its status negated. */
long compilerBegin(void)
{
    int argc = compilation.count;
    char **argv = compilation.words;
    rangeArenaInit(&compilation.arena);
    int first = 1;
    int option = first;
    if (argc > option + 2 && strcmp(argv[option],"--match-literal") == 0) {
        compilation.literalMacro=argv[option + 1]; compilation.literalInput=argv[option + 2]; first=option + 3;
    }
    else if (argc > option && strcmp(argv[option], "--tree") == 0) { compilation.treeMode = 1; first = option + 1; }
    else if (argc > option && strcmp(argv[option], "--lexed") == 0) { compilation.lexedMode = 1; first = option + 1; }
    else if (argc > option && strcmp(argv[option], "--roles") == 0) { compilation.lexedMode = 2; first = option + 1; }
    else for (; argc > first; ++first) {
        if (strcmp(argv[first],"--as-written") == 0) compilation.asWritten = 1;
        else if (strcmp(argv[first],"--check-derived") == 0) compilation.checking = 1;
        else if (strcmp(argv[first],"--trace-derived") == 0) compilation.tracing = 1;
        else if (strcmp(argv[first],"--object") == 0) compilation.object = 1;
        else if (strcmp(argv[first],"--live-entry") == 0 && first + 1 < argc) compilation.liveEntry = argv[++first];
        else if (strcmp(argv[first],"--quiet") == 0) compilation.quiet = 1;
        else if (strcmp(argv[first],"--check-only") == 0) compilation.checkOnly = 1;
        else if (strcmp(argv[first],"--resolved") == 0) compilation.listing = 1;
        else break;
    }
    compilation.output = "a.out";
    if (!compilation.treeMode && !compilation.lexedMode && !compilation.literalMacro && argc > first + 1 && strcmp(argv[first],"-o") == 0) { compilation.output = argv[first + 1]; first += 2; }
    if (first >= argc) { fprintf(stderr, "usage: compiler [--as-written] [--check-derived] [--trace-derived] [--object [--live-entry function]] [--quiet] [--resolved] [-o output | --tree | --lexed | --roles | --match-literal macro text] files-or-directories...\n"); compilerEnd(); return -64; }
    if (compilation.liveEntry && (!compilation.object || compilation.checking || compilation.asWritten)) {
        fprintf(stderr,"--live-entry requires --object without --as-written or --check-derived\n");
        compilerEnd();
        return -64;
    }
    Sources *sources = &compilation.sources;
    int status = 66;
    rangeGraphInitTypes(&compilation.arena);
    if (argv[first][0] == '-') { fprintf(stderr,"unsupported option: %s\n",argv[first]); status=64; goto stop; }
    for (int index = first; index < argc; ++index) {
        if (!collectSources(&compilation.arena, sources, argv[index], 0)) goto stop;
    }
    if (!sources->count) { fprintf(stderr, "no Range sources found\n"); goto stop; }
    qsort(sources->paths, sources->count, sizeof(*sources->paths), comparePaths);
    size_t unique = 0;
    for (size_t index = 0; index < sources->count; ++index) {
        if (!unique || strcmp(sources->paths[index], sources->paths[unique - 1]))
            sources->paths[unique++] = sources->paths[index];
    }
    sources->count = unique;
    compilation.units = calloc(sources->count, sizeof(*compilation.units));
    if (!compilation.units) { status = 70; goto stop; }
    return (long)sources->count;
stop:
    compilerEnd();
    return -status;
}

/* Reads the source at a position in the sorted list and gives its reader,
 * or none when it cannot be read: the compilation then ends with status 66. */
RangeParser *compilerRead(long index)
{
    const char *path = compilation.sources.paths[index];
    compilation.source = readFile(path, &compilation.size);
    if (!compilation.source) {
        fprintf(stderr, "cannot read %s\n", path);
        compilation.stopped = 1;
        compilation.status = 66;
        return NULL;
    }
    compilation.reader = (RangeParser){.arena = &compilation.arena, .source = compilation.source, .path = path};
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

void compilerParse(long index, RangeNode *tree)
{
    (void)index;
    char error[512];
    RangeNode *unit = finishTree(&compilation.reader, tree, compilation.size, error, sizeof(error));
    free(compilation.source);
    compilation.source = NULL;
    rangeLexerRelease();
    if (!unit) { fprintf(stderr, "%s\n", error); compilation.failures += 1; return; }
    compilation.units[compilation.unitCount++] = unit;
    if (compilation.treeMode) rangeGraphWriteTree(stdout, unit, 0);
}

/* With --lexed, the driver lists each source's tokens in place of parsing
 * it: whether it does, the path it lists, the message of a failure marker,
 * and the source forgotten after, its lex failures counted. With --roles,
 * it writes what each name is instead (Roles.range): the status says 2. */
#ifndef RANGE_SEED
long compilerListsTokens(void) { return compilation.lexedMode; }
const char *compilerSourcePath(long index) { return compilation.sources.paths[index]; }
/* An error of a check that reads tokens and refuses the source itself
 * (Pairs.range, Separators.range, Adjacent.range): it has no node to hang
 * on, so it is written at once, and counted with the parser's. */
void compilerTokenError(long index, long line, long column, const char *category, const char *message)
{
    fprintf(stderr, "%s:%ld:%ld: error[%s]: %s\n", compilation.sources.paths[index], line, column, category, message);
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

/* Everything after the parse: resolution, macros, typing and the program,
 * or the literal probe. Returns the command's status and ends the
 * compilation. */
long compilerFinish(void)
{
    if (compilation.stopped) {
        int stopped = compilation.status;
        compilerEnd();
        return stopped;
    }
    RangeArena *arena = &compilation.arena;
    RangeNode **units = compilation.units;
    size_t unitCount = compilation.unitCount;
    int failures = compilation.failures, quiet = compilation.quiet;
    int status;
    /* A source that was not read whole declares names nobody sees, and macros
     * do not run: what is missing then is not the program's mistake. The
     * errors already written are the ones to fix first. */
    if (failures && !compilation.treeMode && !compilation.lexedMode && !compilation.literalMacro) {
        fprintf(stderr,"compilation failed: %d error%s\n",failures,failures == 1 ? "" : "s");
        compilerEnd();
        return 65;
    }
    if (!compilation.treeMode && !compilation.lexedMode && !compilation.literalMacro) {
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
        // GPU code is checked and written in Metal's language once every type is known.
        if (typer && !report.errors) gpuSource(typer);
        // Native code is generated from a complete, well-typed graph only.
        const char *output = compilation.output;
        int written = typer && !report.errors && !compilation.checkOnly && emitNative(&report,typer,output,compilation.asWritten,
                                                            compilation.checking,compilation.tracing,compilation.object,compilation.liveEntry);
        if (typer) diagnoseWritten(typer);
        writeSourceDiagnostics(&report,stderr);
        if (report.errors) {
            if (quiet) fprintf(stderr,"compilation failed: %zu error%s\n",report.errors,report.errors == 1 ? "" : "s");
            else fprintf(stderr,"compilation failed: %zu error%s, %zu C implementation warnings\n",report.errors,report.errors == 1 ? "" : "s",report.warnings);
            status = 65;
        } else if (compilation.checkOnly) {
            status = 0;
        } else if (quiet) {
            if (!written) fprintf(stderr,"checked %zu sources; no block applies @main, so no program was written\n",unitCount);
            status = written ? 0 : 66;
        } else {
            if (written) fprintf(stderr,"wrote %s; %zu C implementation warnings\n",output,report.warnings);
            else fprintf(stderr,"checked %zu sources; no block applies @main, so no executable was written; %zu C implementation warnings\n",unitCount,report.warnings);
            status = 0;
        }
        compilerEnd();
        return status;
    }
    if (compilation.literalMacro && !failures) {
        char error[512]; int matched = 0;
        if (!matchLiteralRule(arena,units,unitCount,compilation.literalMacro,compilation.literalInput,&matched,error,sizeof(error))) {
            fprintf(stderr,"%s\n",error); failures += 1;
        } else printf("match=%s\n",matched ? "true" : "false");
    }
    status = failures ? 65 : 0;
    compilerEnd();
    return status;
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
/* The seed compiler, built only to compile the Range half of the compiler:
 * C drives the same steps, and lexer.c holds the C scanner the Range lexer
 * replaced. */
int main(int argc, char **argv)
{
    for (int i = 0; i < argc; ++i) compilerArgument(argv[i]);
    long count = compilerBegin();
    if (count < 0) return (int)-count;
    for (long index = 0; index < count; ++index) {
        if (!compilerRead(index)) break;
        compilerParse(index, NULL);
    }
    return (int)compilerFinish();
}
#endif
