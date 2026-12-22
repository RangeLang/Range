/* Filesystem and arena operations for the Range driver, and the passes
 * that still run in C once the sources are read. */
#define _XOPEN_SOURCE 700
#include "compiler.h"
#include "graph.h"
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <mach-o/dyld.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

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

/* The compiler, driven one step at a time by its Range driver
 * (Range/Compiler/Driver.range): Range reads each source into nodes, and C
 * resolves them. */
static struct {
    RangeArena arena;
    RangeReader reader;
    int imports, quiet, listing, checkOnly;
    RangeNode **units;
    const char **paths;
    size_t unitCount, pathCount, capacity; /* a unit comes after its path, so one capacity is both's */
    int failures;
    char *source;
    size_t size;
} compilation;

/* Ends the compilation: what it allocated is freed. */
long compilerEnd(void)
{
    int status = compilation.failures ? 65 : 0;
    free(compilation.units);
    free(compilation.paths);
    free(compilation.source);
    rangeArenaDestroy(&compilation.arena);
    memset(&compilation,0,sizeof(compilation));
    return status;
}

void compilerBegin(long imports, long quiet, long listing, long checkOnly)
{
    compilation.imports = imports;
    compilation.quiet = quiet;
    compilation.listing = listing;
    compilation.checkOnly = checkOnly;
    rangeArenaInit(&compilation.arena);
    rangeGraphInitTypes(&compilation.arena);
}

long compilerRefused(void) { return compilation.failures; }

/* Room for one more source. */
static int anotherSource(void)
{
    if (compilation.pathCount < compilation.capacity) return 1;
    size_t capacity = compilation.capacity ? compilation.capacity * 2 : 64;
    RangeNode **units = realloc(compilation.units, capacity * sizeof(*units));
    if (units) compilation.units = units;
    const char **paths = realloc(compilation.paths, capacity * sizeof(*paths));
    if (paths) compilation.paths = paths;
    if (units && paths) compilation.capacity = capacity;
    return units && paths;
}

/* The driver's path is borrowed for this call; nodes keep it in the arena. */
RangeReader *compilerRead(const char *path)
{
    compilation.source = anotherSource() ? readFile(path, &compilation.size) : NULL;
    if (!compilation.source) {
        fprintf(stderr, "cannot read %s\n", path);
        return NULL;
    }
    compilation.reader = (RangeReader){.arena = &compilation.arena, .source = compilation.source,
        .path = rangeArenaIntern(&compilation.arena, path, strlen(path))};
    compilation.paths[compilation.pathCount++] = compilation.reader.path;
    return &compilation.reader;
}

/* The source just read, for Range to lex: its text, which ends for Range at
 * a zero byte, its size in bytes, and any byte of it, zero past its end. */
const char *compilerText(void) { return compilation.source; }
long compilerSize(void) { return (long)compilation.size; }

long compilerByte(long at)
{
    return at >= 0 && (size_t)at < compilation.size ? (unsigned char)compilation.source[at] : 0;
}

/* A source's unit, or what is wrong with it. */
static RangeNode *finishTree(RangeReader *reader, RangeNode *unit, size_t size, char *error, size_t capacity)
{
    if (reader->failed || !unit) {
        snprintf(error, capacity, "%s", reader->error);
        return NULL;
    }
    error[0] = '\0';
    unit->source = rangeArenaIntern(reader->arena, reader->source, size);
    return unit;
}

void compilerParse(RangeReader *reader, RangeNode *tree, long show)
{
    char error[512];
    RangeNode *unit = finishTree(reader, tree, compilation.size, error, sizeof(error));
    free(compilation.source);
    compilation.source = NULL;
    if (!unit) { fprintf(stderr, "%s\n", error); compilation.failures += 1; return; }
    compilation.units[compilation.unitCount++] = unit;
    if (show) rangeGraphWriteTree(stdout, unit, 0);
}

/* An error in the source at `index`, of a check that reads its tokens
 * (Pairs.range, Separators.range, Adjacent.range) or asks the graph
 * (Errors.range): it has no node to hang on, so it is written at once, and
 * counted with the reader's. */
void compilerTokenError(long index, long line, long column, const char *category, const char *message)
{
    fprintf(stderr, "%s:%ld:%ld: error[%s]: %s\n", compilation.paths[index], line, column, category, message);
    compilation.failures += 1;
}
/* The source just read is not read into nodes: it was only listed, or a
 * check refused it, whose errors were counted as they were written. */
void compilerForget(void)
{
    free(compilation.source);
    compilation.source = NULL;
}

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
    SourceReport report = {.arena=arena,.units=units,.count=unitCount,.quiet=quiet,.listing=compilation.listing,.imports=compilation.imports};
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

/* The folder holding the language's sources, which the range command compiles a
 * program with: `Language` beside the running program, links followed, so an
 * unpacked release works wherever it is put (Tools/package-range) and the kept
 * copy reads this repository's (Tools/build-range), or else the folder fixed
 * when the compiler was built. */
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
                     && !stat(types, &status) && S_ISDIR(status.st_mode)))) {
                // A source is known by its path with its links followed.
                char folder[PATH_MAX];
                if (realpath(found, folder)) snprintf(found, sizeof(found), "%s", folder);
                return found;
            }
        }
    }
    snprintf(found, sizeof(found), "%s", RANGE_LANGUAGE_DIR);
    return found;
}

/* Macro-built declarations are read as files are. */
RangeNode *parseText(RangeReader *reader);
RangeNode *compilerParseText(RangeArena *arena, const char *path, const char *text, size_t length,
                             char *error, size_t errorSize)
{
    char *held = compilation.source;
    size_t heldSize = compilation.size;
    compilation.source = (char *)text;
    compilation.size = length;
    RangeReader reader = {.arena = arena, .path = path, .source = text};
    RangeNode *unit = finishTree(&reader, parseText(&reader), length, error, errorSize);
    compilation.source = held;
    compilation.size = heldSize;
    return unit;
}

