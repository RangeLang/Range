/* Arena operations for the Range driver, and the passes that still run in
 * C once the sources are read. */
#define _XOPEN_SOURCE 700
#include "compiler.h"
#include "graph.h"
#include <limits.h>
#include <mach-o/dyld.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* The compiler, driven one step at a time by its Range driver
 * (Range/Compiler/Driver.range): Range reads each source into nodes, and C
 * resolves them. */
static struct {
    RangeArena arena;
    RangeReader reader;
    int imports, quiet, listing, checkOnly;
    RangeNode **units;
    const char **paths, **texts;
    size_t unitCount, pathCount, capacity; /* a unit comes after its path, so one capacity is both's */
    int failures;
    SourceReport report;
    Typer *typer;
} compilation;

/* Ends the compilation: what it allocated is freed. */
long compilerEnd(void)
{
    int status = compilation.failures ? 65 : 0;
    free(compilation.units);
    free(compilation.paths);
    free(compilation.texts);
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

/* Room for one more source. */
static int anotherSource(void)
{
    if (compilation.pathCount < compilation.capacity) return 1;
    size_t capacity = compilation.capacity ? compilation.capacity * 2 : 64;
    RangeNode **units = realloc(compilation.units, capacity * sizeof(*units));
    if (units) compilation.units = units;
    const char **paths = realloc(compilation.paths, capacity * sizeof(*paths));
    if (paths) compilation.paths = paths;
    const char **texts = realloc(compilation.texts, capacity * sizeof(*texts));
    if (texts) compilation.texts = texts;
    if (units && paths && texts) compilation.capacity = capacity;
    return units && paths && texts;
}

/* The reader of the next source. The driver's path is borrowed for this
 * call; nodes keep it in the arena. */
RangeReader *compilerReader(const char *path)
{
    if (!anotherSource()) return NULL;
    compilation.reader = (RangeReader){.arena = &compilation.arena,
        .path = rangeArenaIntern(&compilation.arena, path, strlen(path))};
    compilation.paths[compilation.pathCount++] = compilation.reader.path;
    return &compilation.reader;
}

void compilerText(long source, const char *text, long size)
{
    compilation.texts[source] = rangeArenaIntern(&compilation.arena, text, (size_t)size);
}

void compilerFrom(RangeReader *reader, long source, const char *path)
{
    int read = (size_t)source < compilation.pathCount;
    reader->path = read ? compilation.paths[source] : rangeArenaIntern(reader->arena, path, strlen(path));
    reader->source = read ? compilation.texts[source] : NULL;
}

RangeReader *compilerAgain(long source)
{
    compilation.reader = (RangeReader){.arena = &compilation.arena};
    compilerFrom(&compilation.reader,source,NULL);
    return &compilation.reader;
}

/* A source's unit with the text it was read from, or what is wrong with it. */
static RangeNode *finishTree(RangeReader *reader, RangeNode *unit, const char *text, size_t size, char *error, size_t capacity)
{
    if (reader->failed || !unit) {
        snprintf(error, capacity, "%s", reader->error);
        return NULL;
    }
    error[0] = '\0';
    if (!unit->source) unit->source = rangeArenaIntern(reader->arena, text, size);
    return unit;
}

void compilerParse(RangeReader *reader, RangeNode *tree, const char *text, long size, long show)
{
    char error[512];
    RangeNode *unit = finishTree(reader, tree, text, (size_t)size, error, sizeof(error));
    if (!unit) { fprintf(stderr, "%s\n", error); compilation.failures += 1; return; }
    compilation.units[compilation.unitCount++] = unit;
    if (show) rangeGraphWriteTree(stdout, unit, 0);
}

/* An error Range found and wrote itself (Problem.range): it refuses the
 * program as one of C's does. */
void compilerCountError(void)
{
    compilation.failures += 1;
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

/* Applies the macros and types what was read, and gives how many errors there
 * are. */
long compilerCheck(long landed)
{
    RangeArena *arena = &compilation.arena;
    RangeNode **units = compilation.units;
    size_t unitCount = compilation.unitCount;
    /* A source that was not read whole declares names nobody sees, and macros
     * do not run: what is missing then is not the program's mistake. The
     * errors already written are the ones to fix first. */
    if (compilation.failures) return compilation.failures;
    compilation.report = (SourceReport){.arena=arena,.units=units,.count=unitCount,.quiet=compilation.quiet,
        .listing=compilation.listing,.imports=compilation.imports};
    SourceReport *report = &compilation.report;
    char error[512];
    // A type written twice is said alone: no name of it means one thing, so nothing after it is sound.
    report->written = 1;
    diagnoseDuplicates(report);
    int twice = report->errors != 0;
    // Constructs a @specializes macro shapes are copied per written value first.
    if (!twice) shapeDeclarations(arena,units,unitCount,landed);
    int resolved = !twice && unitCount && resolveGraphApplications(arena,units,unitCount,error,sizeof(error));
    if (unitCount && !resolved && !twice) sourceDiagnostic(report,NULL,0,"resolution","%s",error);
    // Build the graph, apply macros and merge their output, then resolve names.
    report->written = !resolved;
    Typer *typer = resolved ? diagnoseMacroApplications(report,landed) : NULL;
    // A macro did not come to its end: what is wrong with a body is said, and no more.
    if (typer && landed == 2) return (long)report->errors;
    for (size_t u = 0; !twice && u < unitCount; ++u) diagnoseSourceNode(report,NULL,units[u],0);
    if (!twice) diagnoseDuplicates(report);
    for (size_t u = 0; !twice && u < unitCount; ++u) diagnoseBuiltinFunctions(report,units[u]);
    if (typer) typeCheck(typer);
    for (size_t u = 0; report->listing && u < unitCount; ++u) listMembers(report,units[u]);
    compilation.typer = typer;
    return (long)report->errors;
}

/* The text of the program's GPU code, which Range writes (Metal.range). */
void compilerMetal(const char *text, long size)
{
    if (!compilation.typer) return;
    compilation.typer->metal = rangeArenaIntern(&compilation.arena,text,(size_t)size);
    compilation.typer->metalLength = (size_t)size;
}

/* Writes the program that compilerCheck found nothing wrong with, and what
 * there is to say of it. */
long compilerWrite(const char *output, const char *liveEntry, long asWritten,
                   long checking, long tracing, long object)
{
    SourceReport *report = &compilation.report;
    Typer *typer = compilation.typer;
    size_t unitCount = compilation.unitCount, errors = report->errors + (size_t)compilation.failures;
    int quiet = compilation.quiet;
    int written = typer && !errors && !compilation.checkOnly &&
        emitNative(report,typer,output,asWritten,checking,tracing,object,*liveEntry ? liveEntry : NULL);
    if (typer) diagnoseWritten(typer);
    writeSourceDiagnostics(report,stderr);
    errors = report->errors + (size_t)compilation.failures;
    if (errors) {
        /* Nothing was typed where a source is refused. */
        if (quiet || !report->units) fprintf(stderr,"compilation failed: %zu error%s\n",errors,errors == 1 ? "" : "s");
        else fprintf(stderr,"compilation failed: %zu error%s, %zu C implementation warnings\n",errors,errors == 1 ? "" : "s",report->warnings);
        return 65;
    }
    if (compilation.checkOnly) return 0;
    if (quiet) {
        if (!written) fprintf(stderr,"checked %zu sources; no block applies @main, so no program was written\n",unitCount);
        return written ? 0 : 66;
    }
    if (written) fprintf(stderr,"wrote %s; %zu C implementation warnings\n",output,report->warnings);
    else fprintf(stderr,"checked %zu sources; no block applies @main, so no executable was written; %zu C implementation warnings\n",unitCount,report->warnings);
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

/* Macro-built declarations are read as files are; Range asks for the text. */
RangeNode *parseText(RangeReader *reader);
const char *compilerBuiltText(RangeReader *reader) { return reader->source; }

RangeNode *compilerParseText(RangeArena *arena, const char *path, const char *text, size_t length,
                             char *error, size_t errorSize)
{
    RangeReader reader = {.arena = arena, .path = path, .source = rangeArenaIntern(arena, text, length)};
    RangeNode *unit = finishTree(&reader, parseText(&reader), text, length, error, errorSize);
    return unit;
}

