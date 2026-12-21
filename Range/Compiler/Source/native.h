/* Native output: ARM64 machine code in a signed Mach-O executable for Apple
 * silicon. This is a C mechanism; Range declarations supply every type,
 * width, and law the compiler lowers into it. */
#ifndef RANGE_COMPILER_NATIVE_H
#define RANGE_COMPILER_NATIVE_H

#include <stddef.h>
#include <stdint.h>

/* An adrp/ldr pair at `at` loads the GOT slot of import `symbol`. */
typedef struct {
    size_t at;
    size_t symbol;
} RangeImportUse;

/* The __text contents: machine code followed by read-only data. */
typedef struct {
    uint8_t *bytes;
    size_t size, capacity;
    RangeImportUse *uses;
    size_t useCount, useCapacity;
    const char **symbols; /* imported, e.g. "_write" */
    const char **libraries; /* per symbol: the library that provides it, or NULL for libSystem */
    size_t symbolCount, symbolCapacity;
} RangeMachine;

void rangeMachineFree(RangeMachine *machine);
size_t rangeEmit(RangeMachine *machine, uint32_t instruction);
void rangePatch(RangeMachine *machine, size_t at, uint32_t instruction);
size_t rangeEmitBytes(RangeMachine *machine, const void *bytes, size_t size);
void rangeAlign(RangeMachine *machine, size_t alignment);
/* Call a libSystem function through its GOT slot: adrp x16, ldr x16, blr x16. */
void rangeCallImport(RangeMachine *machine, const char *symbol);
/* The same for a function another library provides: an executable loads
 * that library when it starts; an object leaves it to the linker. NULL is
 * libSystem. */
void rangeCallImportFrom(RangeMachine *machine, const char *symbol, const char *library);
/* Lay out, bind, sign, and write the executable. `entry` is a __text offset. */
int rangeWriteExecutable(RangeMachine *machine, size_t entry, const char *path,
                         char *error, size_t errorSize);
/* A function other programs call by name: its symbol, as in "_zoom", and
 * its __text offset. */
typedef struct { const char *symbol; size_t offset; } RangeExport;
/* Write a relocatable object: the same __text, its exports defined and its
 * imports left for the linker, which joins it with C. */
int rangeWriteObject(RangeMachine *machine, const RangeExport *exports, size_t exportCount, const char *path,
                     char *error, size_t errorSize);
/* Both are written by the Range writer (Compiler/Range/MachO.range), or by
 * the C writer in the seed compiler. */

/* ARM64 condition codes. */
enum {
    RangeEQ = 0, RangeNE = 1, RangeHS = 2, RangeLO = 3, RangeVS = 6, RangeVC = 7,
    RangeHI = 8, RangeLS = 9, RangeGE = 10, RangeLT = 11, RangeGT = 12, RangeLE = 13
};

/* 64-bit instruction encodings used by the code generator. Register 31 is
 * xzr or sp depending on the instruction. */
static inline uint32_t armMovz(int rd, uint16_t imm, int shift) { return 0xD2800000u | (uint32_t)(shift / 16) << 21 | (uint32_t)imm << 5 | (uint32_t)rd; }
static inline uint32_t armMovk(int rd, uint16_t imm, int shift) { return 0xF2800000u | (uint32_t)(shift / 16) << 21 | (uint32_t)imm << 5 | (uint32_t)rd; }
static inline uint32_t armMov(int rd, int rm) { return 0xAA0003E0u | (uint32_t)rm << 16 | (uint32_t)rd; }
static inline uint32_t armAdd(int rd, int rn, int rm) { return 0x8B000000u | (uint32_t)rm << 16 | (uint32_t)rn << 5 | (uint32_t)rd; }
static inline uint32_t armAdds(int rd, int rn, int rm) { return 0xAB000000u | (uint32_t)rm << 16 | (uint32_t)rn << 5 | (uint32_t)rd; }
static inline uint32_t armSub(int rd, int rn, int rm) { return 0xCB000000u | (uint32_t)rm << 16 | (uint32_t)rn << 5 | (uint32_t)rd; }
static inline uint32_t armSubs(int rd, int rn, int rm) { return 0xEB000000u | (uint32_t)rm << 16 | (uint32_t)rn << 5 | (uint32_t)rd; }
static inline uint32_t armAddImm(int rd, int rn, uint32_t imm) { return 0x91000000u | imm << 10 | (uint32_t)rn << 5 | (uint32_t)rd; }
static inline uint32_t armSubImm(int rd, int rn, uint32_t imm) { return 0xD1000000u | imm << 10 | (uint32_t)rn << 5 | (uint32_t)rd; }
static inline uint32_t armCmp(int rn, int rm) { return armSubs(31,rn,rm); }
static inline uint32_t armCmpImm(int rn, uint32_t imm) { return 0xF100001Fu | imm << 10 | (uint32_t)rn << 5; }
static inline uint32_t armCmnImm(int rn, uint32_t imm) { return 0xB100001Fu | imm << 10 | (uint32_t)rn << 5; }
/* cmp rn, rm, asr #63: rn equals the sign extension of rm's top bit. */
static inline uint32_t armCmpAsr63(int rn, int rm) { return 0xEB80FC1Fu | (uint32_t)rm << 16 | (uint32_t)rn << 5; }
static inline uint32_t armMul(int rd, int rn, int rm) { return 0x9B007C00u | (uint32_t)rm << 16 | (uint32_t)rn << 5 | (uint32_t)rd; }
static inline uint32_t armMsub(int rd, int rn, int rm, int ra) { return 0x9B008000u | (uint32_t)rm << 16 | (uint32_t)ra << 10 | (uint32_t)rn << 5 | (uint32_t)rd; }
static inline uint32_t armSmulh(int rd, int rn, int rm) { return 0x9B407C00u | (uint32_t)rm << 16 | (uint32_t)rn << 5 | (uint32_t)rd; }
static inline uint32_t armUmulh(int rd, int rn, int rm) { return 0x9BC07C00u | (uint32_t)rm << 16 | (uint32_t)rn << 5 | (uint32_t)rd; }
static inline uint32_t armSdiv(int rd, int rn, int rm) { return 0x9AC00C00u | (uint32_t)rm << 16 | (uint32_t)rn << 5 | (uint32_t)rd; }
static inline uint32_t armUdiv(int rd, int rn, int rm) { return 0x9AC00800u | (uint32_t)rm << 16 | (uint32_t)rn << 5 | (uint32_t)rd; }
static inline uint32_t armNeg(int rd, int rm) { return armSub(rd,31,rm); }
static inline uint32_t armNegs(int rd, int rm) { return armSubs(rd,31,rm); }
/* sbfx/ubfx rd, rn, #0, #bits: the low `bits` bits, sign- or zero-extended. */
static inline uint32_t armSbfx(int rd, int rn, int bits) { return 0x93400000u | (uint32_t)(bits - 1) << 10 | (uint32_t)rn << 5 | (uint32_t)rd; }
static inline uint32_t armUbfx(int rd, int rn, int bits) { return 0xD3400000u | (uint32_t)(bits - 1) << 10 | (uint32_t)rn << 5 | (uint32_t)rd; }
/* and/orr/eor rd, rn, rm; mvn rd, rm; lslv/lsrv/asrv rd, rn, rm (the count taken modulo 64);
 * csel rd, rn, rm, cond: rn when the condition holds, else rm (31 is xzr). */
static inline uint32_t armAnd(int rd, int rn, int rm) { return 0x8A000000u | (uint32_t)rm << 16 | (uint32_t)rn << 5 | (uint32_t)rd; }
static inline uint32_t armOrr(int rd, int rn, int rm) { return 0xAA000000u | (uint32_t)rm << 16 | (uint32_t)rn << 5 | (uint32_t)rd; }
static inline uint32_t armEor(int rd, int rn, int rm) { return 0xCA000000u | (uint32_t)rm << 16 | (uint32_t)rn << 5 | (uint32_t)rd; }
static inline uint32_t armMvn(int rd, int rm) { return 0xAA2003E0u | (uint32_t)rm << 16 | (uint32_t)rd; }
static inline uint32_t armLslv(int rd, int rn, int rm) { return 0x9AC02000u | (uint32_t)rm << 16 | (uint32_t)rn << 5 | (uint32_t)rd; }
static inline uint32_t armLsrv(int rd, int rn, int rm) { return 0x9AC02400u | (uint32_t)rm << 16 | (uint32_t)rn << 5 | (uint32_t)rd; }
static inline uint32_t armAsrv(int rd, int rn, int rm) { return 0x9AC02800u | (uint32_t)rm << 16 | (uint32_t)rn << 5 | (uint32_t)rd; }
static inline uint32_t armCsel(int rd, int rn, int rm, int cond) { return 0x9A800000u | (uint32_t)rm << 16 | (uint32_t)cond << 12 | (uint32_t)rn << 5 | (uint32_t)rd; }
static inline uint32_t armCset(int rd, int cond) { return 0x9A9F07E0u | (uint32_t)(cond ^ 1) << 12 | (uint32_t)rd; }
static inline uint32_t armB(int32_t words) { return 0x14000000u | ((uint32_t)words & 0x3FFFFFFu); }
static inline uint32_t armBl(int32_t words) { return 0x94000000u | ((uint32_t)words & 0x3FFFFFFu); }
static inline uint32_t armBcond(int cond, int32_t words) { return 0x54000000u | ((uint32_t)words & 0x7FFFFu) << 5 | (uint32_t)cond; }
static inline uint32_t armCbz(int rt, int32_t words) { return 0xB4000000u | ((uint32_t)words & 0x7FFFFu) << 5 | (uint32_t)rt; }
static inline uint32_t armCbnz(int rt, int32_t words) { return 0xB5000000u | ((uint32_t)words & 0x7FFFFu) << 5 | (uint32_t)rt; }
static inline uint32_t armBlr(int rn) { return 0xD63F0000u | (uint32_t)rn << 5; }
static inline uint32_t armRet(void) { return 0xD65F03C0u; }
static inline uint32_t armBrk(uint16_t imm) { return 0xD4200000u | (uint32_t)imm << 5; }
static inline uint32_t armAdr(int rd, int32_t bytes) { return 0x10000000u | ((uint32_t)bytes & 3u) << 29 | (((uint32_t)bytes >> 2) & 0x7FFFFu) << 5 | (uint32_t)rd; }
/* Floats: `wide` is d registers and x moves, else s registers and w moves. */
static inline uint32_t armFloatType(int wide) { return wide ? 0x00400000u : 0; }
static inline uint32_t armFmovToFloat(int wide, int fd, int rn) { return (wide ? 0x9E670000u : 0x1E270000u) | (uint32_t)rn << 5 | (uint32_t)fd; }
static inline uint32_t armFmovFromFloat(int wide, int rd, int fn) { return (wide ? 0x9E660000u : 0x1E260000u) | (uint32_t)fn << 5 | (uint32_t)rd; }
static inline uint32_t armFadd(int wide, int fd, int fn, int fm) { return 0x1E202800u | armFloatType(wide) | (uint32_t)fm << 16 | (uint32_t)fn << 5 | (uint32_t)fd; }
static inline uint32_t armFsub(int wide, int fd, int fn, int fm) { return 0x1E203800u | armFloatType(wide) | (uint32_t)fm << 16 | (uint32_t)fn << 5 | (uint32_t)fd; }
static inline uint32_t armFmul(int wide, int fd, int fn, int fm) { return 0x1E200800u | armFloatType(wide) | (uint32_t)fm << 16 | (uint32_t)fn << 5 | (uint32_t)fd; }
static inline uint32_t armFdiv(int wide, int fd, int fn, int fm) { return 0x1E201800u | armFloatType(wide) | (uint32_t)fm << 16 | (uint32_t)fn << 5 | (uint32_t)fd; }
static inline uint32_t armFneg(int wide, int fd, int fn) { return 0x1E214000u | armFloatType(wide) | (uint32_t)fn << 5 | (uint32_t)fd; }
static inline uint32_t armFcmp(int wide, int fn, int fm) { return 0x1E202000u | armFloatType(wide) | (uint32_t)fm << 16 | (uint32_t)fn << 5; }
static inline uint32_t armFcmpZero(int wide, int fn) { return 0x1E202008u | armFloatType(wide) | (uint32_t)fn << 5; }
/* fcvt dd, sn: every 32-bit float is exactly one double. */
static inline uint32_t armFcvtToDouble(int fd, int fn) { return 0x1E22C000u | (uint32_t)fn << 5 | (uint32_t)fd; }
/* fcvt sd, dn: the nearest 32-bit float. */
static inline uint32_t armFcvtToSingle(int fd, int fn) { return 0x1E624000u | (uint32_t)fn << 5 | (uint32_t)fd; }
/* scvtf/ucvtf fd, xn: a 64-bit integer as the nearest float; fcvtzs/fcvtzu xd, fn: a float's whole part. */
static inline uint32_t armIntToFloat(int wide, int isSigned, int fd, int rn) { return (isSigned ? 0x9E220000u : 0x9E230000u) | armFloatType(wide) | (uint32_t)rn << 5 | (uint32_t)fd; }
static inline uint32_t armFloatToInt(int wide, int isSigned, int rd, int fn) { return (isSigned ? 0x9E380000u : 0x9E390000u) | armFloatType(wide) | (uint32_t)fn << 5 | (uint32_t)rd; }
/* Frame and stack: stp/ldp x29, x30; push/pop one register keeping sp 16-aligned. */
static inline uint32_t armPushFrame(void) { return 0xA9BF7BFDu; }
static inline uint32_t armPopFrame(void) { return 0xA8C17BFDu; }
static inline uint32_t armPush(int rt) { return 0xF81F0FE0u | (uint32_t)rt; }
static inline uint32_t armPop(int rt) { return 0xF84107E0u | (uint32_t)rt; }
/* stp/ldp rt, rt2, [rn, #offset], offset a multiple of 8 in -512..504; nop. */
static inline uint32_t armStp(int rt, int rt2, int rn, int32_t offset) { return 0xA9000000u | ((uint32_t)(offset / 8) & 0x7Fu) << 15 | (uint32_t)rt2 << 10 | (uint32_t)rn << 5 | (uint32_t)rt; }
static inline uint32_t armLdp(int rt, int rt2, int rn, int32_t offset) { return 0xA9400000u | ((uint32_t)(offset / 8) & 0x7Fu) << 15 | (uint32_t)rt2 << 10 | (uint32_t)rn << 5 | (uint32_t)rt; }
static inline uint32_t armNop(void) { return 0xD503201Fu; }
/* ldrb wt, [rn, xm]: one byte, zero-extended. */
static inline uint32_t armLdrIndexed(int rt, int rn, int rm) { return 0xF8606800u | (uint32_t)rm << 16 | (uint32_t)rn << 5 | (uint32_t)rt; }
static inline uint32_t armStrIndexed(int rt, int rn, int rm) { return 0xF8206800u | (uint32_t)rm << 16 | (uint32_t)rn << 5 | (uint32_t)rt; }
static inline uint32_t armLdrbIndexed(int rt, int rn, int rm) { return 0x38606800u | (uint32_t)rm << 16 | (uint32_t)rn << 5 | (uint32_t)rt; }
/* stur/ldur rt, [rn, #offset] for offsets in -256..255. */
static inline uint32_t armStur(int rt, int rn, int32_t offset) { return 0xF8000000u | ((uint32_t)offset & 0x1FFu) << 12 | (uint32_t)rn << 5 | (uint32_t)rt; }
static inline uint32_t armLdur(int rt, int rn, int32_t offset) { return 0xF8400000u | ((uint32_t)offset & 0x1FFu) << 12 | (uint32_t)rn << 5 | (uint32_t)rt; }
/* Immediate offsets and frame math beyond 12 bits: add/sub rd, rn, #imm, lsl #12. */
static inline uint32_t armAddImmHigh(int rd, int rn, uint32_t imm) { return 0x91400000u | imm << 10 | (uint32_t)rn << 5 | (uint32_t)rd; }
static inline uint32_t armSubImmHigh(int rd, int rn, uint32_t imm) { return 0xD1400000u | imm << 10 | (uint32_t)rn << 5 | (uint32_t)rd; }
/* Loads and stores of 1, 2, 4, or 8 bytes at [rn, #offset], offset scaled by size.
 * Loads sign- or zero-extend into the full 64-bit register. */
static inline uint32_t armLoadSized(size_t size, int isSigned, int rt, int rn, uint32_t offset)
{
    uint32_t op = size == 8 ? 0xF9400000u : size == 4 ? (isSigned ? 0xB9800000u : 0xB9400000u)
        : size == 2 ? (isSigned ? 0x79800000u : 0x79400000u) : (isSigned ? 0x39800000u : 0x39400000u);
    return op | (offset / (uint32_t)size) << 10 | (uint32_t)rn << 5 | (uint32_t)rt;
}
static inline uint32_t armStoreSized(size_t size, int rt, int rn, uint32_t offset)
{
    uint32_t op = size == 8 ? 0xF9000000u : size == 4 ? 0xB9000000u : size == 2 ? 0x79000000u : 0x39000000u;
    return op | (offset / (uint32_t)size) << 10 | (uint32_t)rn << 5 | (uint32_t)rt;
}
static inline uint32_t armStr(int rt, int rn, uint32_t offset) { return 0xF9000000u | (offset / 8) << 10 | (uint32_t)rn << 5 | (uint32_t)rt; }
static inline uint32_t armLdr(int rt, int rn, uint32_t offset) { return 0xF9400000u | (offset / 8) << 10 | (uint32_t)rn << 5 | (uint32_t)rt; }

#endif
