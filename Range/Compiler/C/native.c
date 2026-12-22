#include "native.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- growable text ------------------------------------------------------ */

static void *grow(void *items, size_t *capacity, size_t need, size_t size)
{
    if (need <= *capacity) return items;
    size_t next = *capacity ? *capacity * 2 : 64;
    while (next < need) next *= 2;
    void *grown = realloc(items, next * size);
    if (!grown) abort();
    *capacity = next;
    return grown;
}

void rangeMachineFree(RangeMachine *machine)
{
    free(machine->bytes);
    free(machine->uses);
    free(machine->symbols);
    free(machine->libraries);
    memset(machine, 0, sizeof(*machine));
}

size_t rangeEmitBytes(RangeMachine *machine, const void *bytes, size_t size)
{
    size_t at = machine->size;
    machine->bytes = grow(machine->bytes,&machine->capacity,machine->size + size,1);
    memcpy(machine->bytes + machine->size,bytes,size);
    machine->size += size;
    return at;
}

size_t rangeEmit(RangeMachine *machine, uint32_t instruction)
{
    uint8_t bytes[4] = {(uint8_t)instruction,(uint8_t)(instruction >> 8),(uint8_t)(instruction >> 16),(uint8_t)(instruction >> 24)};
    return rangeEmitBytes(machine,bytes,4);
}

void rangePatch(RangeMachine *machine, size_t at, uint32_t instruction)
{
    machine->bytes[at] = (uint8_t)instruction;
    machine->bytes[at + 1] = (uint8_t)(instruction >> 8);
    machine->bytes[at + 2] = (uint8_t)(instruction >> 16);
    machine->bytes[at + 3] = (uint8_t)(instruction >> 24);
}

void rangeAlign(RangeMachine *machine, size_t alignment)
{
    static const uint8_t zero[16] = {0};
    while (machine->size % alignment) rangeEmitBytes(machine,zero,1);
}

void rangeCallImport(RangeMachine *machine, const char *symbol)
{
    rangeCallImportFrom(machine,symbol,NULL);
}

void rangeCallImportFrom(RangeMachine *machine, const char *symbol, const char *library)
{
    size_t index = 0;
    while (index < machine->symbolCount && strcmp(machine->symbols[index],symbol)) ++index;
    if (index == machine->symbolCount) {
        size_t capacity = machine->symbolCapacity;
        machine->symbols = grow(machine->symbols,&machine->symbolCapacity,machine->symbolCount + 1,sizeof(*machine->symbols));
        machine->libraries = grow(machine->libraries,&capacity,machine->symbolCount + 1,sizeof(*machine->libraries));
        machine->libraries[machine->symbolCount] = library;
        machine->symbols[machine->symbolCount++] = symbol;
    } else if (library && !machine->libraries[index]) machine->libraries[index] = library;
    machine->uses = grow(machine->uses,&machine->useCapacity,machine->useCount + 1,sizeof(*machine->uses));
    machine->uses[machine->useCount++] = (RangeImportUse){.at=machine->size,.symbol=index};
    rangeEmit(machine,0x90000010u); /* adrp x16, slot page (patched) */
    rangeEmit(machine,0xF9400210u); /* ldr x16, [x16, slot offset] (patched) */
    rangeEmit(machine,armBlr(16));
}

/* ---- the Mach-O writer ----------------------------------------------------
 * The Range writer (Range/Compiler/MachO.range) lays out and writes
 * the file; C hands it the machine one piece at a time through these. */

static const RangeMachine *written;
static const RangeExport *writtenExports;
static size_t writtenExportCount;
static const char *writtenPath;

long machineSize(void) { return (long)written->size; }
long machineByte(long at) { return written->bytes[at]; }
long machineUseCount(void) { return (long)written->useCount; }
long machineUseAt(long index) { return (long)written->uses[index].at; }
long machineUseSymbol(long index) { return (long)written->uses[index].symbol; }
long machineSymbolCount(void) { return (long)written->symbolCount; }
const char *machineSymbol(long index) { return written->symbols[index]; }
long machineHasLibrary(long index) { return written->libraries && written->libraries[index]; }
const char *machineLibrary(long index) { return written->libraries[index]; }
long machineExportCount(void) { return (long)writtenExportCount; }
const char *machineExportSymbol(long index) { return writtenExports[index].symbol; }
long machineExportOffset(long index) { return (long)writtenExports[index].offset; }
const char *machinePath(void) { return writtenPath; }

long writeExecutable(long entry);
long writeObject(void);

/* 0 is written; 1 is the old file not removed, 2 the new one not written. */
static int finishWriting(long status, const char *path, char *error, size_t errorSize)
{
    int failure = errno;
    written = NULL; writtenExports = NULL; writtenExportCount = 0; writtenPath = NULL;
    if (status == 1) snprintf(error,errorSize,"cannot replace %s: %s",path,strerror(failure));
    else if (status) snprintf(error,errorSize,"cannot write %s: %s",path,strerror(failure));
    return status == 0;
}

int rangeWriteExecutable(RangeMachine *machine, size_t entry, const char *path, char *error, size_t errorSize)
{
    written = machine; writtenPath = path;
    errno = 0;
    return finishWriting(writeExecutable((long)entry),path,error,errorSize);
}

int rangeWriteObject(RangeMachine *machine, const RangeExport *exports, size_t exportCount, const char *path,
                     char *error, size_t errorSize)
{
    written = machine; writtenExports = exports; writtenExportCount = exportCount; writtenPath = path;
    errno = 0;
    return finishWriting(writeObject(),path,error,errorSize);
}

