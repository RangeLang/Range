/* Native code generation: typed Range functions lowered to ARM64 through
 * native.c. */
#define _XOPEN_SOURCE 700
#include "compiler.h"
#include "native.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- native code -----------------------------------------------------------
 * Lowers typed Range to ARM64. A scalar (see scalarDeclaration) lives in a
 * 64-bit register, sign- or zero-extended by the width its generics bits and
 * signed hold; a float lives there too, as its bits, and moves to a float
 * register for one operation. Any other value lives in memory and expressions
 * carry its address. Calling convention, internal to Range: a method receives
 * its receiver's address in x0 and parameters after it; scalars pass by value,
 * aggregates by address (the callee copies); an aggregate result is written to
 * the address the caller passes in x8. A generic function, and a generic
 * construct's or enum's method, is compiled once per specialization it is
 * called in, reading what typing found under that specialization.
 *
 * Native code fills in every value known before run and compiles only what
 * stays unknown: each expression first asks the evaluator for its value.
 * Builtin operators are C primitives: each enforces its operand type's range
 * (the @integer law) at runtime where the compiler cannot prove it, writing a
 * located message and exiting 134. Operators with bodies are calls. Only
 * what the entry block reaches is compiled: a function, or a generic one's
 * instance, when emitted code calls it, so one whose every call was filled
 * in is not, nor an arm a known condition never takes; forms not lowered yet
 * are reported as not implemented. Compiled as written (--as-written), where
 * only leaves, literals and the like, are asked for their values, every arm
 * and every function is, reached or not, and every missing mechanism is
 * reported. */

/* A branch to patch once its target is known: its position and encoding. */
typedef struct { size_t at; uint32_t base; } NativeJump;
/* An alias slot names another binding's storage; it does not own the value.
 * A packed one is a member inside an aggregate, a scalar at its own size. A
 * known one names its value, and has no storage (offset 0). A through one is
 * a binding parameter: it holds the address of the state passed with $, the
 * place it reads and writes, a value of its type at its own size. */
typedef struct {
    RangeNode *declaration; int32_t offset; RangeNode *type; int alias, packed; RangeValue *known; int through;
    /* A local derived value that keeps its result: the slot holds the result, mark is the frame slot of
     * its mark, 1 while the result is current, and reads are the locals a write to which clears it. */
    int32_t mark; RangeNode **reads; size_t readCount;
    /* A scalar local whose address nothing takes lives in this register, from x19 up; 0 in its frame slot. */
    int reg;
    /* A slot of no declaration that holds reg for its life; with mirror, reg
     * also holds what the frame slot at offset holds, a receiver's address,
     * and a load of that slot reads the register. */
    int mirror;
    /* A construct local held as its fields, one register per stored member
     * (fields[i] for item i, 0 for others); its frame slot is filled only
     * where an address is needed, and read back after a method changes it. */
    int unpacked;
    int fields[16];
    int32_t building; /* a member of the value being built there: only that value's defaults see it by name */
} NativeSlot;
/* shape: the filled lets of the function the call replaces, one bit each in line order. */
typedef struct { size_t at; RangeNode *function, *key, *self; uint64_t shape; } NativeCall;
/* An element one says which position has no element: x3, and x2 how many there are. */
typedef struct { size_t at; uint32_t branch; const char *message; int element; } NativeTrap;
typedef struct { RangeNode *function, *key, *self; uint64_t shape; size_t offset; int compiled; } NativeInstance;
typedef struct { size_t at; const char *bytes; size_t length; } NativeText;
/* A temporary that owns references until it is moved into place or its
 * statement ends. */
typedef struct { int32_t offset; RangeNode *type; int consumed; } NativeTemp;
/* A subroutine emitted once: release a value of `type` (x0 = its address),
 * release a block of `type` elements (x0 = the block, or zero), write an
 * integer in decimal or a float (x0 = the value, x1 = the file descriptor), or
 * compare two values of `type` (x0, x1 = their addresses; x0 = 1 when equal). */
enum { NativeReleaseValue, NativeReleaseBlock, NativeWriteSigned, NativeWriteUnsigned, NativeWriteFloat32, NativeWriteFloat64,
       /* The same text into a buffer the caller holds, 32 bytes for an
        * integer and 64 for a float (x0 = the value, x1 = the buffer):
        * x0 = the text's first byte, x1 = its length. */
       NativeTextSigned, NativeTextUnsigned, NativeTextFloat32, NativeTextFloat64, NativeEqual,
       /* Retain every block the value of `type` at the address in x13 holds.
        * Only x9, x11 and x13 change, as where a retain is written in line. */
       NativeRetainValue,
       /* A call on one of a macro's values (x0 = its address, the arguments
        * and x8 as the call passes them): the function of the type it holds
        * is called with that value as its receiver. */
       NativeFaceCall,
       /* Partitioned @many storage (see its section): x0 = the member's address,
        * or for release and read its block; and a block of one type's values
        * made a block of its own (x0 = its address). */
       NativePartsRelease, NativePartsUnique, NativePartsResize, NativePartsRead, NativePartsWrite,
       NativePartsTake, NativeUniqueBlock,
       /* Release a value of `type` (x0 = its address) but for the block of
        * `toward` elements it would release last: x0 = that block, or zero.
        * The block's own release then goes on with it in a loop, so a chain
        * of any length ends without a call per link. */
       NativeReleaseToward,
       /* Write a trap's message (x1 = its address, x4 = its length), then
        * the position x3 and the count x2 it is not below, and exit. */
       NativeNoElement };
/* One type applying the macro: its case in the macro's values, where the
 * value it holds lies in them, and its own function as a call reaches it. */
typedef struct { RangeNode *entry, *function, *key, *self; uint64_t shape; size_t at; int boxed; } NativeFaceArm;
typedef struct { RangeNode *type; int block; size_t offset; int compiled; RangeNode *toward;
                 NativeFaceArm *arms; size_t armCount; } NativeHelper;
typedef struct { size_t at; size_t helper; } NativeHelperCall;
/* What `break` and `continue` leave: a loop (continue branches to top), and
 * the slots and temporaries that were live when it began. */
typedef struct {
    int loop;
    size_t top, slots, temps;
    int valueDepth;  /* switch expressions around the loop */
    int32_t stack;   /* the slot holding sp at the loop, inside a switch expression; 0 outside */
    NativeJump *breaks; size_t breakCount, breakCapacity;
} NativeTarget;

/* What a body runs in: its receiver, its function, and the key it was typed
 * under. A body inlined into another, a callee's or a closure's, runs in its
 * own context. */
typedef struct NativeContext {
    RangeNode *owner, *self, *function, *key;
    int32_t selfSlot;
    int selfUnpacked; /* 1 + the slot of an unpacked receiver the body only reads, or 0 */
    int32_t building; /* in a member's default: where the value being built is, whose members its names are */
} NativeContext;
/* The closure a function-typed parameter holds while the call it was passed
 * to is compiled inline: the closure, the context it was written in, and the
 * slots and closures visible there. */
typedef struct {
    RangeNode *parameter, *closure, *site; /* site: the call the closure was written at */
    NativeContext *context;
    size_t slots, closures;
} NativeClosure;
/* Slots and closures a closure's body does not see: those of the calls
 * inlined since it was written. */
typedef struct { size_t slotFrom, slotTo, closureFrom, closureTo; } NativeHidden;
/* An inlined body: `return` leaves its value in result and branches to its
 * end, ending the values the body began; sp returns to stack when the return
 * is inside a switch expression's arm. */
/* What the evaluator found about an expression of the body being compiled,
 * under a key, in one compiled body (the function's, or a body inlined in
 * it, by serial): whether it is known before run, and its value. */
typedef struct { RangeNode *node, *key; size_t serial; int known; RangeValue value; } NativeFold;
/* A switch whose subject is a call compiled inline: a return in that body
 * whose case is known branches straight to the arm that takes it, the
 * payload in reg, and no value of the subject is built. */
typedef struct { size_t arm, at; } NativeDispatchJump;
typedef struct {
    RangeNode *node, *call, *type, *key; /* key: the switch's, which its patterns are typed under */
    int reg;
    NativeDispatchJump *jumps; size_t count, capacity;
} NativeDispatch;

typedef struct NativeRegion {
    RangeNode *function, *key, *resultType;
    int32_t result, stack;
    int resultKind, valueDepth;
    int resultReg; /* a scalar result's register, or 0: it is in result */
    /* An aggregate result holding no references: a register holds the address
     * of the value returned, a moved temporary's or result's, so a return copies nothing. */
    int resultAddress;
    int stackUsed; /* a return restored sp from stack: the code saving it stays */
    /* An unpackable aggregate result held as its members, one register each. */
    int resultUnpacked, resultFields[16];
    size_t slots, temps;
    NativeJump *returns; size_t returnCount, returnCapacity;
    NativeDispatch *dispatch; /* the switch this body's returns may branch into */
    struct NativeRegion *outer;
} NativeRegion;

typedef struct { size_t from, to; } NativeData; /* bytes of data among the code */

typedef struct Native {
    SourceReport *report;
    Typer *typer;
    RangeNode *liveEntry; /* optional object boundary: one borrowed state cell */
    RangeMachine machine;
    int failed;
    int asWritten; /* every expression compiled as written: nothing is filled before run */
    int checking;  /* every kept derived result is computed again where it is read, and compared */
    int tracing;   /* each computation of a kept derived result writes a line to standard error */
    int marking;   /* the address being computed is of a place just written: what reads it is out of date */
    NativeFold *folds; size_t foldCount, foldCapacity, serial, serials;
    /* The function being compiled, and the key its findings are read under. */
    RangeNode *owner, *self, *output, *function, *key;
    int32_t frame, selfSlot, resultSlot;
    int selfUnpacked; /* as in NativeContext */
    int32_t building;
    NativeRegion *region;  /* the inlined body being compiled, if any */
    NativeClosure *closures; size_t closureCount, closureCapacity;
    NativeHidden *hidden; size_t hiddenCount, hiddenCapacity;
    NativeTarget *targets; size_t targetCount, targetCapacity;
    int valueDepth; /* switch expressions whose arms are being compiled */
    /* Values held while another expression runs: the first NativeHeldRegisters
     * in x19 up, which the function saves, the rest on the stack. */
    NativeDispatch *pendingDispatch; /* for the region of its call, once */
    RangeNode *provenStep; /* a counter update that cannot overflow: see nativeProvenStep */
    /* The call whose inlined result moves straight into the members of the
     * unpacked slot wantSlot (1 + its index); gotUnpacked says it did. */
    RangeNode *wantCall; size_t wantSlot; int gotUnpacked;
    RangeNode *provenIndex, *provenBytes; /* bytes.byte(at: index) is inside the bytes: see nativeProvenIndex */
    int held;
    int heldReg[64];    /* the register holding each held value, 0 on the stack */
    unsigned registers; /* the registers from x19 up the function uses, which it saves */
    size_t *stackResets; size_t stackResetCount, stackResetCapacity; /* sp := frame base, patched at the end */
    NativeSlot *slots; size_t slotCount, slotCapacity;
    size_t *returns; size_t returnCount, returnCapacity;
    /* The program. */
    NativeCall *calls; size_t callCount, callCapacity;
    NativeTrap *traps; size_t trapCount, trapCapacity;
    NativeInstance *instances; size_t instanceCount, instanceCapacity;
    NativeText *texts; size_t textCount, textCapacity;
    NativeTemp *temps; size_t tempCount, tempCapacity;
    long resultTemp; /* the temporary the last expression produced, or -1 */
    NativeHelper *helpers; size_t helperCount, helperCapacity;
    NativeHelperCall *helperCalls; size_t helperCallCount, helperCallCapacity;
    /* Traps and texts placed so far, and where data sits among the code. */
    size_t trapsPlaced, textsPlaced;
    /* The traps and texts counted so far toward the next island, and their bytes. */
    size_t islandTraps, islandTexts, islandBulk;
    NativeData *data; size_t dataCount, dataCapacity;
} Native;

#define NATIVE_PUSH(array,count,capacity,value) do { \
    if ((count) == (capacity)) { (capacity) = (capacity) ? (capacity) * 2 : 16; \
        (array) = realloc((array),(capacity) * sizeof(*(array))); if (!(array)) abort(); } \
    (array)[(count)++] = (value); } while (0)

enum { NativeNone, NativeScalar, NativeAggregate };

static void nativeMissing(Native *native, RangeNode *at, const char *format, ...)
{
    char text[512]; va_list args; va_start(args,format);
    vsnprintf(text,sizeof(text),format,args); va_end(args);
    sourceDiagnostic(native->report,at,0,"not-implemented","%s",text);
    native->failed = 1;
}

static size_t nativeEmit(Native *native, uint32_t instruction) { return rangeEmit(&native->machine,instruction); }
static void nativeBranchHere(Native *native, size_t at, uint32_t base);

/* The operand stack. A value held while another expression runs stays in a
 * register from x19 up, which no other code here uses and every function that
 * holds one saves and restores, so a call keeps it; past x28 it is pushed. */
enum { NativeFirstSaved = 19, NativeLastSaved = 28 };

/* Whether a live local lives in register r. */
static int nativeLocalIn(const Native *native, int r)
{
    for (size_t i = 0; i < native->slotCount; ++i) {
        if (native->slots[i].reg == r) return 1;
        for (int f = 0; native->slots[i].unpacked && f < 16; ++f) if (native->slots[i].fields[f] == r) return 1;
    }
    return 0;
}

static uint32_t nativeWord(const Native *, size_t);
static void nativeSave(Native *native, int rt)
{
    // x0 just copied from a register that mirrors a receiver's address, which never changes: hold that register.
    if (rt == 0 && native->held < 64 && native->machine.size >= 4) {
        uint32_t last = nativeWord(native,native->machine.size - 4);
        int from = (int)(last >> 16 & 31);
        if ((last & 0xFFE0FFFFu) == 0xAA0003E0u && from >= NativeFirstSaved && from <= NativeLastSaved)
            for (size_t i = 0; i < native->slotCount; ++i)
                if (native->slots[i].mirror && native->slots[i].reg == from) {
                    native->heldReg[native->held++] = from;
                    return;
                }
    }
    int r = NativeFirstSaved + native->held;
    if (r > NativeLastSaved || native->held >= 64 || nativeLocalIn(native,r)) r = 0;
    if (native->held < 64) native->heldReg[native->held] = r;
    if (r) { nativeEmit(native,armMov(r,rt)); native->registers |= 1u << r; }
    else nativeEmit(native,armPush(rt));
    ++native->held;
}

static void nativeRestore(Native *native, int rd)
{
    int r = --native->held < 64 ? native->heldReg[native->held] : 0;
    if (r) nativeEmit(native,armMov(rd,r));
    else nativeEmit(native,armPop(rd));
}

/* The value held last, into rd, still held; `above` values pushed on the stack since. */
static void nativePeek(Native *native, int rd, int above)
{
    int r = native->held - 1 < 64 ? native->heldReg[native->held - 1] : 0;
    if (r) nativeEmit(native,armMov(rd,r));
    else nativeEmit(native,armLdr(rd,31,(uint32_t)above * 16));
}

/* Whether a scalar local can live in a register: every use of it in the body
 * declaring it, and in what typing lowered there, reads its value or assigns
 * the whole of it. Passing it with $, calling a method on it, or anything
 * else that needs its address keeps it in its frame slot. */
typedef struct { RangeNode *key, *declaration; int seen, refused; } NativeUses;

static void nativeUses(NativeUses *uses, RangeNode *node, RangeNode *parent, int depth)
{
    if (!node || uses->refused) return;
    if (depth > 4000) { uses->refused = 1; return; }
    if (node == uses->declaration) uses->seen = 1;
    RangeFacts *facts = found(uses->key,node);
    if (node->kind == RangeNodeName && facts->resolvedDeclaration == uses->declaration) {
        int assigned = parent && parent->kind == RangeNodeAssign && parent->a == node;
        int read = !parent || !(parent->kind == RangeNodeBindingArgument || (parent->kind == RangeNodeMemberAccess && parent->a == node)
                                || (parent->kind == RangeNodeCall && parent->a == node));
        if ((!assigned && !read) || facts->lowered || facts->narrowed || facts->promoted) uses->refused = 1;
    }
    nativeUses(uses,node->a,node,depth + 1);
    nativeUses(uses,node->b,node,depth + 1);
    nativeUses(uses,node->c,node,depth + 1);
    for (size_t i = 0; i < node->itemCount; ++i) nativeUses(uses,node->items[i],node,depth + 1);
    if (facts->lowered && facts->lowered != node) nativeUses(uses,facts->lowered,node,depth + 1);
}

/* A register for a scalar local about to get its slot, or 0. Locals take
 * registers from x28 down, held values from x19 up. */
static int nativeRegisterIn(Native *native, RangeNode *declaration, RangeNode *type, RangeNode *body, RangeNode *key);
static int nativeLocalRegister(Native *native, RangeNode *declaration, RangeNode *type)
{
    RangeNode *body = native->region ? native->region->function : native->function; /* its parameters, then its body */
    return nativeRegisterIn(native,declaration,type,body,native->region ? native->region->key : native->key);
}

static int nativeRegisterIn(Native *native, RangeNode *declaration, RangeNode *type, RangeNode *body, RangeNode *key)
{
    if (!type || !type->scalarBits || (declaration->found & RangeFlagHeld) || (declaration->flags & RangeFlagBinding)) return 0;
    if (!body) return 0;
    NativeUses uses = {.key=key,.declaration=declaration};
    nativeUses(&uses,body,NULL,0);
    if (!uses.seen || uses.refused) return 0;
    for (int r = NativeLastSaved; r >= NativeFirstSaved + native->held; --r)
        if (!nativeLocalIn(native,r)) { native->registers |= 1u << r; return r; }
    return 0;
}

/* The slot index + 1 of the unpacked local `expr` names, or 0. */
static NativeSlot *nativeSlotOf(Native *, RangeNode *);
static size_t nativeUnpackedName(Native *native, RangeNode *expr)
{
    if (!expr || expr->kind != RangeNodeName) return 0;
    RangeFacts *facts = found(native->key,expr);
    if (facts->lowered || facts->narrowed || !facts->resolvedDeclaration) return 0;
    NativeSlot *slot = nativeSlotOf(native,facts->resolvedDeclaration);
    return slot && slot->unpacked ? (size_t)(slot - native->slots) + 1 : 0;
}

/* After a method that changes it ran on a copy of an unpacked local's
 * members: read them back, x0 kept. */
static void nativeUnpackLoad(Native *, NativeSlot *, int);
static void nativeFrameAddress(Native *, int, int32_t);
static void nativeUnpackAgain(Native *native, size_t unpacked)
{
    if (!unpacked || unpacked > native->slotCount || !native->slots[unpacked - 1].unpacked) return;
    nativeFrameAddress(native,9,native->slots[unpacked - 1].offset);
    nativeUnpackLoad(native,&native->slots[unpacked - 1],9);
}

/* ---- unpacked constructs ----
 * A local construct of at most four scalar members, every one stored, lives
 * in one register per member. Its frame slot is a copy made where an
 * address is needed; nothing writes that copy but a method that changes the
 * receiver, after which the members are read back. Passing it with $ keeps
 * it in its frame slot. */
static int nativeUnpackable(const RangeNode *type)
{
    RangeNode *declaration = type ? type->resolvedDeclaration : NULL;
    if (!type || type->scalarBits || !declaration || declaration->kind != RangeNodeConstruct || !type->memberOffsets
        || !type->memberTypes || declaration->itemCount > 16 || bytesType(type)) return 0;
    size_t stored = 0;
    for (size_t i = 0; i < declaration->itemCount; ++i) {
        RangeNode *item = declaration->items[i];
        if (item->kind == RangeNodeDerived || item->kind == RangeNodeBinding || (item->flags & RangeFlagMany)) return 0;
        if (type->memberOffsets[i] == SIZE_MAX) continue;
        // A value a method gives, `Dial(value: $n)`, may write the member later.
        if (!type->memberTypes[i] || !type->memberTypes[i]->scalarBits || (item->found & RangeFlagHeld)) return 0;
        ++stored;
    }
    return stored && stored <= 4;
}

/* Whether a name of `declaration` is ever passed with $ in node. */
static int nativeBound(Native *native, RangeNode *node, RangeNode *declaration, int depth)
{
    if (!node) return 0;
    if (depth > 400) return 1;
    RangeFacts *facts = found(native->key,node);
    if (node->kind == RangeNodeBindingArgument) {
        RangeNode *root = node->a;
        while (root && root->kind == RangeNodeMemberAccess) root = root->a;
        if (root && root->kind == RangeNodeName && found(native->key,root)->resolvedDeclaration == declaration) return 1;
    }
    if (nativeBound(native,node->a,declaration,depth + 1) || nativeBound(native,node->b,declaration,depth + 1)
        || nativeBound(native,node->c,declaration,depth + 1)) return 1;
    for (size_t i = 0; i < node->itemCount; ++i) if (nativeBound(native,node->items[i],declaration,depth + 1)) return 1;
    return facts->lowered && facts->lowered != node && nativeBound(native,facts->lowered,declaration,depth + 1);
}

static void nativeLoadScalar(Native *, int, int, size_t, RangeNode *);
static void nativeStoreScalar(Native *, int, int, size_t, RangeNode *);
static void nativeUnpackLoad(Native *native, NativeSlot *slot, int base)
{
    RangeNode *type = slot->type;
    for (size_t i = 0; i < type->resolvedDeclaration->itemCount && i < 16; ++i)
        if (slot->fields[i]) nativeLoadScalar(native,slot->fields[i],base,type->memberOffsets[i],type->memberTypes[i]);
}

static void nativeFrameAddress(Native *, int, int32_t);
/* The slot's members into its frame slot; x0 = its address. */
static void nativeMaterialize(Native *native, NativeSlot *slot)
{
    RangeNode *type = slot->type;
    nativeFrameAddress(native,0,slot->offset);
    for (size_t i = 0; i < type->resolvedDeclaration->itemCount && i < 16; ++i)
        if (slot->fields[i]) nativeStoreScalar(native,slot->fields[i],0,type->memberOffsets[i],type->memberTypes[i]);
}

/* Registers for an unpackable type's stored members, from x28 down; 0 when too few are free. */
static int nativeFieldRegisters(Native *native, RangeNode *type, int fields[16])
{
    int next = NativeLastSaved;
    memset(fields,0,16 * sizeof(int));
    for (size_t i = 0; i < type->resolvedDeclaration->itemCount; ++i) {
        if (type->memberOffsets[i] == SIZE_MAX) continue;
        while (next >= NativeFirstSaved + native->held && nativeLocalIn(native,next)) --next;
        if (next < NativeFirstSaved + native->held) return 0;
        fields[i] = next--;
    }
    for (int i = 0; i < 16; ++i) if (fields[i]) native->registers |= 1u << fields[i];
    return 1;
}

/* Unpack the newest slot, a local just stored in its frame slot, if it can
 * be: its members are read into registers. It is declared in `function`,
 * typed under key; NULL is the body being compiled. */
static void nativeUnpackIn(Native *native, RangeNode *declaration, RangeNode *function, RangeNode *key)
{
    NativeSlot *slot = &native->slots[native->slotCount - 1];
    if (!function) { function = native->region ? native->region->function : native->function; key = native->key; }
    if (native->asWritten || !nativeUnpackable(slot->type) || (declaration->found & RangeFlagHeld) || !function) return;
    RangeNode *running = native->key;
    native->key = key;
    int bound = nativeBound(native,function,declaration,0);
    native->key = running;
    int fields[16];
    if (bound || !nativeFieldRegisters(native,slot->type,fields)) return;
    slot = &native->slots[native->slotCount - 1];
    memcpy(slot->fields,fields,sizeof(fields));
    slot->unpacked = 1;
    nativeFrameAddress(native,0,slot->offset);
    nativeUnpackLoad(native,slot,0);
}

static void nativeUnpack(Native *native, RangeNode *declaration) { nativeUnpackIn(native,declaration,NULL,NULL); }

/* x0 = the receiver's address. A receiver held unpacked and given no
 * address yet gets one now: a copy of its members, valid while the body,
 * which never changes it, runs. */
static void nativeLoad(Native *, int, int32_t);
static void nativeSelfAddress(Native *native)
{
    if (native->selfUnpacked && !native->selfSlot && (size_t)native->selfUnpacked <= native->slotCount
        && native->slots[native->selfUnpacked - 1].unpacked) {
        nativeMaterialize(native,&native->slots[native->selfUnpacked - 1]);
        return;
    }
    nativeLoad(native,0,native->selfSlot);
}

/* The register holding a member read of an unpacked construct: `p.x` on an
 * unpacked local, or `x` in a method whose receiver is one. 0 otherwise. */
static NativeSlot *nativeSlotOf(Native *, RangeNode *);
static int nativeUnpackedField(Native *native, RangeNode *expr, NativeSlot **owner, size_t *index)
{
    RangeFacts *facts = expr ? found(native->key,expr) : NULL;
    if (!facts || facts->lowered || facts->narrowed || facts->promoted || !facts->resolvedDeclaration) return 0;
    NativeSlot *slot = NULL;
    if (expr->kind == RangeNodeMemberAccess && expr->a && expr->a->kind == RangeNodeName) {
        RangeFacts *receiver = found(native->key,expr->a);
        if (receiver->lowered || receiver->narrowed || !receiver->resolvedDeclaration) return 0;
        slot = nativeSlotOf(native,receiver->resolvedDeclaration);
    } else if (expr->kind == RangeNodeName && native->selfUnpacked && native->owner
               && (size_t)native->selfUnpacked <= native->slotCount) {
        slot = &native->slots[native->selfUnpacked - 1];
        if (!slot->unpacked || slot->type != native->self) return 0;
    } else return 0;
    if (!slot || !slot->unpacked) return 0;
    size_t i = nativeMemberIndex(slot->type->resolvedDeclaration,facts->resolvedDeclaration);
    if (i >= 16 || !slot->fields[i]) return 0;
    if (owner) *owner = slot;
    if (index) *index = i;
    return slot->fields[i];
}

/* The local slot of a plain name read or assigned, when it lives in a register. */
static NativeSlot *nativeSlotOf(Native *, RangeNode *);
static NativeSlot *nativeRegisterSlot(Native *native, RangeNode *name)
{
    if (!name || name->kind != RangeNodeName) return NULL;
    RangeFacts *facts = found(native->key,name);
    if (facts->lowered || facts->narrowed || !facts->resolvedDeclaration) return NULL;
    NativeSlot *slot = nativeSlotOf(native,facts->resolvedDeclaration);
    return slot && slot->reg ? slot : NULL;
}

static void nativeConstant(Native *native, int rd, uint64_t value)
{
    nativeEmit(native,armMovz(rd,(uint16_t)value,0));
    for (int shift = 16; shift < 64; shift += 16)
        if ((uint16_t)(value >> shift)) nativeEmit(native,armMovk(rd,(uint16_t)(value >> shift),shift));
}

/* Branch to a trap stub with a located message when the branch is taken. */
static void nativeTrap(Native *native, uint32_t branch, RangeNode *at, const char *format, ...)
{
    char text[512]; va_list args; va_start(args,format);
    int prefix = snprintf(text,sizeof(text),"%s:%d:%d: ",at->path,at->line,at->column);
    vsnprintf(text + prefix,sizeof(text) - (size_t)prefix,format,args); va_end(args);
    size_t length = strlen(text);
    if (length + 2 < sizeof(text)) { text[length] = '\n'; text[length + 1] = '\0'; }
    NativeTrap trap = {.at=nativeEmit(native,branch),.branch=branch,
        .message=rangeArenaIntern(native->report->arena,text,strlen(text))};
    NATIVE_PUSH(native->traps,native->trapCount,native->trapCapacity,trap);
}

/* ---- types in the function being compiled ---- */

static int nativeKind(Native *native, RangeNode *type, RangeNode *at)
{
    char name[160];
    if (deferredType(native->typer,type)) {
        nativeMissing(native,at,"this value is known only at macro time; compiled code has no value of it");
        return NativeNone;
    }
    if (macroTimeType(native->typer,type)) {
        describeType(name,sizeof(name),type);
        nativeMissing(native,at,"values of %s exist only up to macro time; compiled code has no value of it",name);
        return NativeNone;
    }
    if (!type || type->kind != RangeNodeSpecialization) {
        describeType(name,sizeof(name),type);
        nativeMissing(native,at,"native values of %s are not implemented",name);
        return NativeNone;
    }
    if (!layoutOf(native->typer,type,at)) {
        describeType(name,sizeof(name),type);
        nativeMissing(native,at,"native values of %s are not implemented: it has no runtime layout",name);
        return NativeNone;
    }
    return type->scalarBits ? NativeScalar : NativeAggregate;
}

size_t nativeMemberIndex(RangeNode *declaration, RangeNode *member)
{
    for (size_t i = 0; i < declaration->itemCount; ++i) if (declaration->items[i] == member) return i;
    return SIZE_MAX;
}

/* ---- frame ---- */

static int32_t nativeReserve(Native *native, size_t size, size_t alignment)
{
    if (alignment < 8) alignment = 8;
    size_t frame = ((size_t)native->frame + size + alignment - 1) / alignment * alignment;
    native->frame = (int32_t)frame;
    return -(int32_t)frame;
}

/* The latest slot of a declaration that the running body sees. */
static NativeSlot *nativeSlotOf(Native *native, RangeNode *declaration)
{
    for (size_t i = native->slotCount; declaration && i-- > 0;) {
        int hidden = native->slots[i].building && native->slots[i].building != native->building;
        for (size_t h = 0; h < native->hiddenCount && !hidden; ++h)
            hidden = i >= native->hidden[h].slotFrom && i < native->hidden[h].slotTo;
        if (!hidden && native->slots[i].declaration == declaration) return &native->slots[i];
    }
    return NULL;
}

static int32_t nativeNewSlot(Native *native, RangeNode *declaration, RangeNode *type, int kind)
{
    int32_t offset = kind == NativeAggregate ? nativeReserve(native,type->size ? type->size : 1,type->alignment) : nativeReserve(native,8,8);
    NativeSlot slot = {.declaration=declaration,.offset=offset,.type=type};
    NATIVE_PUSH(native->slots,native->slotCount,native->slotCapacity,slot);
    return offset;
}

static void nativeStore(Native *, int, int32_t);
/* A binding parameter's slot: the address in `reg` of the state passed with
 * $, which the body reads and writes through. It owns nothing. */
static void nativeBindingSlot(Native *native, RangeNode *parameter, RangeNode *type, int reg)
{
    int32_t offset = nativeReserve(native,8,8);
    nativeStore(native,reg,offset);
    NativeSlot slot = {.declaration=parameter,.offset=offset,.type=type,.alias=1,.through=1};
    NATIVE_PUSH(native->slots,native->slotCount,native->slotCapacity,slot);
}

/* rd = rn + offset (offset may exceed 12 bits). */
static void nativeAddOffset(Native *native, int rd, int rn, size_t offset)
{
    if (offset >> 24) { nativeMissing(native,NULL,"offsets beyond 16 MB are not implemented"); return; }
    if (!offset) { if (rd != rn) nativeEmit(native,armAddImm(rd,rn,0)); return; }
    if (offset >> 12) nativeEmit(native,armAddImmHigh(rd,rn,(uint32_t)(offset >> 12)));
    if (offset & 0xFFF) nativeEmit(native,armAddImm(rd,offset >> 12 ? rd : rn,(uint32_t)(offset & 0xFFF)));
}

/* rd = x29 + offset, offset negative. */
static void nativeFrameAddress(Native *native, int rd, int32_t offset)
{
    uint32_t distance = (uint32_t)-offset;
    if (distance >> 24) { nativeMissing(native,NULL,"frames beyond 16 MB are not implemented"); return; }
    if (distance >> 12) nativeEmit(native,armSubImmHigh(rd,29,distance >> 12));
    if ((distance & 0xFFF) || !(distance >> 12)) nativeEmit(native,armSubImm(rd,distance >> 12 ? rd : 29,distance & 0xFFF));
}

/* The register mirroring the frame slot at offset, or 0. */
static int nativeMirror(const Native *native, int32_t offset)
{
    for (size_t i = native->slotCount; offset && i-- > 0;)
        if (native->slots[i].mirror && native->slots[i].offset == offset) return native->slots[i].reg;
    return 0;
}

static int nativeLocalIn(const Native *, int);
/* Keep the frame slot at offset, just stored from rt, in a register as well. */
static void nativeMirrorSlot(Native *native, int32_t offset, int rt)
{
    int r = 0;
    for (int c = 28; c >= 19 + native->held && !r; --c) if (!nativeLocalIn(native,c)) r = c;
    if (!r) return;
    NativeSlot held = {.reg=r,.mirror=1,.offset=offset};
    NATIVE_PUSH(native->slots,native->slotCount,native->slotCapacity,held);
    native->registers |= 1u << r;
    nativeEmit(native,armMov(r,rt));
}

/* Scalar frame slots hold the full register. */
static void nativeStore(Native *native, int rt, int32_t offset)
{
    int mirror = nativeMirror(native,offset);
    if (mirror && mirror != rt) nativeEmit(native,armMov(mirror,rt));
    if (offset >= -256) { nativeEmit(native,armStur(rt,29,offset)); return; }
    nativeFrameAddress(native,9,offset);
    nativeEmit(native,armStr(rt,9,0));
}

static void nativeLoad(Native *native, int rt, int32_t offset)
{
    int mirror = nativeMirror(native,offset);
    if (mirror) { if (mirror != rt) nativeEmit(native,armMov(rt,mirror)); return; }
    if (offset >= -256) { nativeEmit(native,armLdur(rt,29,offset)); return; }
    nativeFrameAddress(native,9,offset);
    nativeEmit(native,armLdr(rt,9,0));
}

/* A scalar inside an aggregate occupies exactly its size. */
static void nativeLoadScalar(Native *native, int rt, int rn, size_t offset, RangeNode *type)
{
    size_t size = type->size;
    if (offset % size || offset / size > 4095) { nativeAddOffset(native,10,rn,offset); rn = 10; offset = 0; }
    nativeEmit(native,armLoadSized(size,type->scalarSigned,rt,rn,(uint32_t)offset));
}

static void nativeStoreScalar(Native *native, int rt, int rn, size_t offset, RangeNode *type)
{
    size_t size = type->size;
    if (offset % size || offset / size > 4095) { nativeAddOffset(native,10,rn,offset); rn = 10; offset = 0; }
    nativeEmit(native,armStoreSized(size,rt,rn,(uint32_t)offset));
}

/* Copy `size` bytes from [source] to [destination]; clobbers x10-x12. */
static void nativeCopy(Native *native, int destination, int source, size_t size)
{
    nativeEmit(native,armAddImm(12,destination,0));
    nativeEmit(native,armAddImm(10,source,0));
    size_t offset = 0;
    // A large value is copied by a loop over its words, from the last to the
    // first, so the code is as long for any size. x9 counts and is the caller's again after.
    if (size >= 128) {
        size_t words = size / 8 * 8;
        nativeEmit(native,armPush(9));
        nativeConstant(native,9,words);
        nativeEmit(native,armSubImm(9,9,8));
        nativeEmit(native,armLdrIndexed(11,10,9));
        nativeEmit(native,armStrIndexed(11,12,9));
        nativeEmit(native,armCbnz(9,-3));
        nativeEmit(native,armPop(9));
        if (words == size) return;
        nativeAddOffset(native,12,12,words); nativeAddOffset(native,10,10,words);
        size -= words;
    }
    for (size_t chunk = 8; chunk; chunk /= 2)
        while (size - offset >= chunk) {
            if (offset / chunk > 4095) {
                nativeAddOffset(native,12,12,offset); nativeAddOffset(native,10,10,offset);
                size -= offset; offset = 0;
            }
            nativeEmit(native,armLoadSized(chunk,0,11,10,(uint32_t)offset));
            nativeEmit(native,armStoreSized(chunk,11,12,(uint32_t)offset));
            offset += chunk;
        }
}

static void nativeZero(Native *native, int base, size_t size)
{
    nativeEmit(native,armAddImm(12,base,0));
    size_t offset = 0;
    // A large value is zeroed by a loop over its words, as it is copied.
    if (size >= 128) {
        size_t words = size / 8 * 8;
        nativeEmit(native,armPush(9));
        nativeConstant(native,9,words);
        nativeEmit(native,armSubImm(9,9,8));
        nativeEmit(native,armStrIndexed(31,12,9));
        nativeEmit(native,armCbnz(9,-2));
        nativeEmit(native,armPop(9));
        if (words == size) return;
        nativeAddOffset(native,12,12,words);
        size -= words;
    }
    for (size_t chunk = 8; chunk; chunk /= 2)
        while (size - offset >= chunk) {
            if (offset / chunk > 4095) { nativeAddOffset(native,12,12,offset); size -= offset; offset = 0; }
            nativeEmit(native,armStoreSized(chunk,31,12,(uint32_t)offset));
            offset += chunk;
        }
}

/* ---- what is known before run ----
 * Native code fills in every value known before run and emits machine code
 * only for what stays unknown. Each expression it reaches first asks the
 * evaluator, which runs what the expression reaches as a macro would,
 * reading the names of the body being compiled as native code holds them: a
 * known slot's value, or nothing known. A known value is emitted; anything
 * else is compiled as written, its parts asking in turn. What reads or binds
 * a name at run (a parameter, the receiver, a state, what a condition
 * binds), makes an effect, traps, exceeds the evaluator's limits, or needs
 * typing that has not run is not known. What the evaluator finds about an
 * expression at the root of the body is kept, so each is evaluated once.
 * Compiled as written, no expression asks; only leaves do (nativeLeaf). */

static size_t nativeFoldAt(const Native *native, const RangeNode *node, const RangeNode *key, size_t serial)
{
    size_t mask = native->foldCapacity - 1;
    size_t at = (((uintptr_t)node >> 4) ^ ((uintptr_t)key >> 4) ^ serial * 0x9E3779B9u) & mask;
    for (NativeFold *fold; (fold = &native->folds[at])->node; at = (at + 1) & mask)
        if (fold->node == node && fold->key == key && fold->serial == serial) break;
    return at;
}

/* What the evaluator found about an expression at the root of the body. */
void nativeRemember(Native *native, RangeNode *node, int status, const RangeValue *value)
{
    if (2 * (native->foldCount + 1) > native->foldCapacity) {
        // Grow, keeping every fold.
        NativeFold *folds = native->folds;
        size_t capacity = native->foldCapacity;
        native->foldCapacity = capacity ? capacity * 2 : 256;
        native->folds = calloc(native->foldCapacity,sizeof(*folds));
        if (!native->folds) abort();
        for (size_t i = 0; i < capacity; ++i)
            if (folds[i].node) native->folds[nativeFoldAt(native,folds[i].node,folds[i].key,folds[i].serial)] = folds[i];
        free(folds);
    }
    NativeFold *fold = &native->folds[nativeFoldAt(native,node,native->key,native->serial)];
    native->foldCount += !fold->node;
    *fold = (NativeFold){.node=node,.key=native->key,.serial=native->serial,
                         .known=status == EvalNormal && value->kind != ValueClosure,.value=*value};
}

/* The evaluator, folding the body being compiled: `root` is its frame. */
static Eval nativeEval(Native *native, EvalFrame *root)
{
    *root = (EvalFrame){.key=native->key};
    return (Eval){.vm=native->typer->vm,.typer=native->typer,.outside=native,.root=root};
}

/* Whether `expr` is known before run, and its value. */
static int nativeKnown(Native *native, RangeNode *expr, RangeValue *value)
{
    if (native->asWritten || !expr) return 0;
    NativeFold *fold = native->foldCapacity ? &native->folds[nativeFoldAt(native,expr,native->key,native->serial)] : NULL;
    if (fold && fold->node) { *value = fold->value; return fold->known; }
    EvalFrame root;
    Eval eval = nativeEval(native,&root);
    return evalExpression(&eval,&root,expr,value) == EvalNormal && value->kind != ValueClosure;
}

/* A name the evaluator reads in the body: a known slot's value. */
int nativeKnownName(Native *native, RangeNode *declaration, RangeValue *out)
{
    NativeSlot *slot = nativeSlotOf(native,declaration);
    if (!slot || !slot->known) return EvalUnknown;
    *out = *slot->known;
    return EvalNormal;
}

static size_t nativeFirstField(const RangeNode *, const RangeNode *);
static void nativeTrackTemp(Native *, int32_t, RangeNode *);

/* A known aggregate as its bytes, the image native code copies into place;
 * the bytes values in it, whose addresses in __text are patched in after;
 * and the blocks it holds, @many storage or a field stored out of line, each
 * allocated and filled from an image of its own, its address patched in.
 * Without bytes, an image notes only whether native code builds the value. */
typedef struct NativeImage {
    Typer *typer;
    unsigned char *bytes;
    size_t size;
    NativeText *texts; size_t textCount, textCapacity; /* at: the offset of the address */
    struct NativeBlock *blocks; size_t blockCount, blockCapacity;
} NativeImage;
typedef struct NativeBlock { size_t at; NativeImage image; const char *message; } NativeBlock;

static int nativeImage(NativeImage *, const RangeValue *, RangeNode *, size_t);

/* Frees what an image holds; returns how many addresses it patches in. */
static size_t nativeImageFree(NativeImage *image)
{
    size_t patches = image->textCount + image->blockCount;
    for (size_t i = 0; i < image->blockCount; ++i) patches += nativeImageFree(&image->blocks[i].image);
    free(image->texts); free(image->blocks);
    return patches;
}

/* A block of `count` values of `element` after its header, one reference
 * and the count, as native code allocates them; its address goes at `at`. */
static int nativeImageBlock(NativeImage *image, size_t at, const RangeValue *values, size_t count, RangeNode *element,
                            const char *message)
{
    NativeBlock block = {.at=at,.message=message,.image={.typer=image->typer,.size=16 + count * element->size}};
    if (image->bytes) {
        block.image.bytes = rangeArenaAllocate(image->typer->report->arena,block.image.size);
        memset(block.image.bytes,0,block.image.size);
        for (size_t i = 0; i < 8; ++i) block.image.bytes[8 + i] = (unsigned char)(count >> (8 * i));
        block.image.bytes[0] = 1;
    }
    NATIVE_PUSH(image->blocks,image->blockCount,image->blockCapacity,block);
    for (size_t i = 0; i < count; ++i)
        if (!nativeImage(&image->blocks[image->blockCount - 1].image,&values[i],element,16 + i * element->size)) return 0;
    return 1;
}

/* Lay out a known value of `type` at `offset`: a scalar as stored, a case
 * by its tag and its fields, an instance by its stored members, bytes by
 * their count and their address, @many storage by its block, or none
 * without slots. */
static int nativeImage(NativeImage *image, const RangeValue *value, RangeNode *type, size_t offset)
{
    if (!type || type->kind != RangeNodeSpecialization || value->type != type || macroTimeType(image->typer,type)
        || !layoutOf(image->typer,type,NULL)) return 0;
    RangeNode *declaration = type->resolvedDeclaration;
    uint64_t scalar = (uint64_t)(value->kind == ValueCase ? value->node->integer : value->integer);
    if (type->scalarBits && (value->kind == ValueScalar || (value->kind == ValueCase && !value->count))) {
        for (size_t i = 0; image->bytes && i < type->size; ++i) image->bytes[offset + i] = (unsigned char)(scalar >> (8 * i));
        return 1;
    }
    if (bytesType(type) && value->kind == ValueText) {
        for (size_t i = 0; image->bytes && i < 8; ++i) image->bytes[offset + 8 + i] = (unsigned char)(value->length >> (8 * i));
        NativeText text = {.at=offset,.bytes=value->text,.length=value->length};
        NATIVE_PUSH(image->texts,image->textCount,image->textCapacity,text);
        return 1;
    }
    if (type->variantTag && value->kind == ValueCase) {
        for (size_t i = 0; image->bytes && i < (size_t)type->variantTag; ++i) image->bytes[offset + i] = (unsigned char)(scalar >> (8 * i));
        for (size_t j = 0, k = nativeFirstField(declaration,value->node); j < value->count; ++j, ++k)
            if (type->memberBoxed[k] ? !nativeImageBlock(image,offset + type->memberOffsets[k],&value->values[j],1,type->memberTypes[k],
                                                         "could not allocate storage for a recursive enum field")
                : !nativeImage(image,&value->values[j],type->memberTypes[k],offset + type->memberOffsets[k])) return 0;
        return 1;
    }
    if (value->kind != ValueInstance || !type->memberOffsets || value->count != declaration->itemCount) return 0;
    for (size_t i = 0; i < value->count; ++i) {
        if (type->memberOffsets[i] == SIZE_MAX || declaration->items[i]->kind == RangeNodeDerived) continue; /* a kept result starts out of date */
        RangeNode *member = declaration->items[i], *element = member->flags & RangeFlagMany ? manyElement(image->typer,type,member) : NULL;
        // Partitioned storage is built by the code that fills it.
        if (element && value->values[i].count && (macroTimeType(image->typer,element) || macroUnion(element)
            || !layoutOf(image->typer,element,NULL)
            || !nativeImageBlock(image,offset + type->memberOffsets[i],value->values[i].values,value->values[i].count,element,
                                 "could not allocate @many storage"))) return 0;
        if (!element && !nativeImage(image,&value->values[i],type->memberTypes[i],offset + type->memberOffsets[i])) return 0;
    }
    return 1;
}

/* Whether native code builds a known value of `type`: 0 when it does not,
 * 1 when the value holds no block, 2 when it holds blocks. Each address
 * patched in, of bytes or of a block, is code; a value needing more than
 * 16 is compiled as written. */
static int nativeBuilds(Native *native, const RangeValue *value, RangeNode *type, RangeNode *at)
{
    if (!type || macroTimeType(native->typer,type) || !layoutOf(native->typer,type,at)) return 0;
    NativeImage image = {.typer=native->typer};
    int builds = nativeImage(&image,value,type,0) ? 1 + !!image.blockCount : 0;
    return nativeImageFree(&image) > 16 ? 0 : builds;
}

/* The address of where an image goes: x29 + base, or, indirect, the
 * address the frame slot at base holds. */
static void nativeImageAddress(Native *native, int rd, int32_t base, int indirect)
{
    if (indirect) nativeLoad(native,rd,base);
    else nativeFrameAddress(native,rd,base);
}

/* A live object may go away while its literal strings (including slices)
 * are still in the caller's state. Borrow those bytes from the host.
 * x1 = literal address, x2 = length. Keep x0 and x2. */
static void nativeLiveBytes(Native *native)
{
    if (!native->liveEntry) return;
    nativeEmit(native,armPush(0));
    nativeEmit(native,armPush(2));
    nativeEmit(native,armMov(0,1));
    nativeEmit(native,armMov(1,2));
    rangeCallImport(&native->machine,"_rangeLiveBytes");
    nativeEmit(native,armMov(1,0));
    nativeEmit(native,armPop(2));
    nativeEmit(native,armPop(0));
}

/* Copy an image into place, then patch in the addresses of its bytes and
 * of its blocks, each allocated and filled in turn. */
static void nativeStoreImage(Native *native, const NativeImage *image, int32_t base, int indirect, RangeNode *at)
{
    int zero = 1;
    for (size_t i = 0; i < image->size && zero; ++i) zero = !image->bytes[i];
    nativeImageAddress(native,0,base,indirect);
    if (zero) nativeZero(native,0,image->size);
    else {
        NativeText bytes = {.at=nativeEmit(native,armAdr(1,0)),.bytes=(const char *)image->bytes,.length=image->size};
        NATIVE_PUSH(native->texts,native->textCount,native->textCapacity,bytes);
        nativeCopy(native,0,1,image->size);
    }
    for (size_t i = 0; i < image->textCount; ++i) {
        NativeText text = {.at=nativeEmit(native,armAdr(1,0)),.bytes=image->texts[i].bytes,.length=image->texts[i].length};
        NATIVE_PUSH(native->texts,native->textCount,native->textCapacity,text);
        if (native->liveEntry) { nativeConstant(native,2,text.length); nativeLiveBytes(native); }
        nativeAddOffset(native,10,0,image->texts[i].at);
        nativeEmit(native,armStr(1,10,0));
    }
    for (size_t i = 0; i < image->blockCount; ++i) {
        const NativeBlock *block = &image->blocks[i];
        int32_t slot = nativeReserve(native,8,8);
        nativeConstant(native,0,block->image.size);
        rangeCallImport(&native->machine,"_malloc");
        nativeTrap(native,armCbz(0,0),at,"%s",block->message);
        nativeStore(native,0,slot);
        nativeImageAddress(native,1,base,indirect);
        nativeAddOffset(native,1,1,block->at);
        nativeEmit(native,armStr(0,1,0));
        nativeStoreImage(native,&block->image,slot,1,at);
    }
}

/* Emit a known value of `type`, which native code builds, as an expression
 * leaves it: a scalar in x0; an aggregate in a temporary, its address in x0,
 * copied from its image in __text, a temporary that owns the blocks built
 * for it. Bytes point at their text in __text, as a literal's do. */
static void nativeKnownValue(Native *native, const RangeValue *value, RangeNode *type, RangeNode *at)
{
    native->resultTemp = -1;
    if (type->scalarBits) {
        nativeConstant(native,0,(uint64_t)(value->kind == ValueCase ? value->node->integer : value->integer));
        return;
    }
    int32_t temporary = nativeReserve(native,type->size ? type->size : 1,type->alignment);
    if (value->kind == ValueText) {
        // An address and a count, and no block: the bytes are in the executable.
        NativeText text = {.at=nativeEmit(native,armAdr(1,0)),.bytes=value->text,.length=value->length};
        NATIVE_PUSH(native->texts,native->textCount,native->textCapacity,text);
        nativeConstant(native,2,text.length);
        nativeLiveBytes(native);
        nativeFrameAddress(native,0,temporary);
        nativeEmit(native,armStr(1,0,0));
        nativeEmit(native,armStr(2,0,8));
        nativeEmit(native,armStr(31,0,16));
        return;
    }
    NativeImage image = {.typer=native->typer,.bytes=rangeArenaAllocate(native->report->arena,type->size),.size=type->size};
    memset(image.bytes,0,type->size);
    nativeImage(&image,value,type,0);
    nativeStoreImage(native,&image,temporary,0,at);
    if (image.blockCount) nativeTrackTemp(native,temporary,type);
    nativeImageFree(&image);
    nativeFrameAddress(native,0,temporary);
}

/* A declaration whose value is known: a slot naming the value. One that
 * holds no block has no storage, and each read fills it in; returns 0,
 * adding none, for any other. */
static int nativeKnownSlot(Native *native, RangeNode *declaration, RangeNode *type, const RangeValue *value)
{
    if (nativeBuilds(native,value,type,declaration) != 1) return 0;
    RangeValue *known = rangeArenaAllocate(native->report->arena,sizeof(*known));
    *known = *value;
    NativeSlot slot = {.declaration=declaration,.type=type,.known=known};
    NATIVE_PUSH(native->slots,native->slotCount,native->slotCapacity,slot);
    return 1;
}

/* The value of the slot just made for `declaration`, built where it was
 * declared, is known too: a let holding blocks, read in place. */
static void nativeKnownStorage(Native *native, RangeNode *declaration, const RangeValue *value)
{
    NativeSlot *slot = native->slotCount ? &native->slots[native->slotCount - 1] : NULL;
    if (!slot || slot->declaration != declaration || !slot->offset || nativeBuilds(native,value,slot->type,declaration) != 2) return;
    slot->known = rangeArenaAllocate(native->report->arena,sizeof(*slot->known));
    *slot->known = *value;
}

/* ---- expressions: a scalar in x0, or an aggregate's address in x0 ---- */

static RangeNode *nativeExpression(Native *, RangeNode *);
static RangeNode *nativeAddress(Native *, RangeNode *, int *);
static void nativeCopyValue(Native *, int, int, RangeNode *, int);
static void nativeBranchHere(Native *, size_t, uint32_t);
static void nativeTrackTemp(Native *, int32_t, RangeNode *);
static int nativeTakeTemp(Native *);
static int nativeSharesSlots(const RangeNode *);

/* x0 holds a result of `type`; trap unless it fits the declared width. */
static void nativeFits(Native *native, RangeNode *type, RangeNode *at, const char *operation)
{
    if (type->scalarBits >= 64) return;
    nativeEmit(native,type->scalarSigned ? armSbfx(9,0,type->scalarBits) : armUbfx(9,0,type->scalarBits));
    nativeEmit(native,armCmp(9,0));
    char name[160]; describeType(name,sizeof(name),type);
    nativeTrap(native,armBcond(RangeNE,0),at,"result of '%s' does not fit %s",operation,name);
}

/* `Float(n)`, `Int<bits: 8>(n)`: x0 holds a number of type `from`, and
 * becomes that value as a `to`, or the program traps: an integer that does
 * not fit, or a value the float has no exact one for. */
static void nativeConvert(Native *native, RangeNode *from, RangeNode *to, RangeNode *at)
{
    char name[160]; describeType(name,sizeof(name),to);
    int wide = to->scalarBits == 64;
    if (!from->scalarFloat && !to->scalarFloat) {
        // A negative value is no unsigned one, and an unsigned one with its
        // top bit set no signed one.
        if (from->scalarSigned != to->scalarSigned && (from->scalarSigned || from->scalarBits == 64)) {
            nativeEmit(native,armCmpImm(0,0));
            nativeTrap(native,armBcond(RangeLT,0),at,"the value does not fit %s",name);
        }
        if (to->scalarBits < 64) {
            nativeEmit(native,to->scalarSigned ? armSbfx(9,0,to->scalarBits) : armUbfx(9,0,to->scalarBits));
            nativeEmit(native,armCmp(9,0));
            nativeTrap(native,armBcond(RangeNE,0),at,"the value does not fit %s",name);
        }
    } else if (!from->scalarFloat) {
        // Exact when the float's whole part is the integer again. The
        // largest 64-bit integer rounds up past every integer, and reads
        // back as itself.
        if (from->scalarBits == 64) {
            nativeConstant(native,9,from->scalarSigned ? 0x7FFFFFFFFFFFFFFFull : 0xFFFFFFFFFFFFFFFFull);
            nativeEmit(native,armCmp(0,9));
            nativeTrap(native,armBcond(RangeEQ,0),at,"the value has no exact %s",name);
        }
        nativeEmit(native,armIntToFloat(wide,from->scalarSigned,0,0));
        nativeEmit(native,armFloatToInt(wide,from->scalarSigned,9,0));
        nativeEmit(native,armCmp(9,0));
        nativeTrap(native,armBcond(RangeNE,0),at,"the value has no exact %s",name);
        nativeEmit(native,armFmovFromFloat(wide,0,0));
    } else if (to->scalarFloat && from->scalarBits != to->scalarBits) {
        nativeEmit(native,armFmovToFloat(!wide,0,0));
        if (wide) nativeEmit(native,armFcvtToDouble(0,0));
        else {
            nativeEmit(native,armFcvtToSingle(1,0));
            nativeEmit(native,armFcvtToDouble(2,1));
            nativeEmit(native,armFcmp(1,0,2));
            nativeTrap(native,armBcond(RangeNE,0),at,"the value has no exact %s",name);
            nativeEmit(native,armFcvtToSingle(0,0));
        }
        nativeEmit(native,armFmovFromFloat(wide,0,0));
    }
}

/* The condition a builtin comparison of scalars sets, by signedness; -1 when
 * the name is not a comparison. */
static int nativeRelation(const char *op, int isSigned)
{
    return same(op,"<") ? (isSigned ? RangeLT : RangeLO) : same(op,">") ? (isSigned ? RangeGT : RangeHI)
        : same(op,"<=") ? (isSigned ? RangeLE : RangeLS) : same(op,">=") ? (isSigned ? RangeGE : RangeHS) : -1;
}

/* x0 and x1 hold two floats' bits: move them to d0 and d1, or s0 and s1. */
static void nativeFloatOperands(Native *native, RangeNode *type)
{
    int wide = type->scalarBits == 64;
    nativeEmit(native,armFmovToFloat(wide,0,0));
    nativeEmit(native,armFmovToFloat(wide,1,1));
}

/* No float is ever not a number: an operator traps instead of making one, and
 * a call of a function C provides instead of giving one; a result too large
 * for the width is infinity. NaN is the one value that does not equal
 * itself, so comparing the result, in v`reg`, with itself finds it. `what`
 * is the operator or the function that gave it. */
static void nativeFloatCheck(Native *native, RangeNode *at, const char *what, RangeNode *type, int reg)
{
    char name[160]; describeType(name,sizeof(name),type);
    nativeEmit(native,armFcmp(type->scalarBits == 64,reg,reg));
    nativeTrap(native,armBcond(RangeVS,0),at,"result of '%s' is not a number in %s",what,name);
}

static uint32_t nativeFloatOp(const char *op, int wide, int dest, int a, int b)
{
    return same(op,"+") ? armFadd(wide,dest,a,b) : same(op,"-") ? armFsub(wide,dest,a,b)
        : same(op,"*") ? armFmul(wide,dest,a,b) : armFdiv(wide,dest,a,b);
}

/* Keep each result in a separate caller-saved register (v16..v31).
 * Only literal and local reads: no calls, writes or other traps may
 * intervene. Until the whole tree fits, emit only disposable instructions. */
typedef struct {
    int next, inputs[32], needsCheck;
    RangeNode *operations[16];
} NativeFloatGroup;

static int nativeFloatPart(Native *native, RangeNode *expr, RangeNode *type, NativeFloatGroup *group, int depth)
{
    if (depth >= 16 || group->next >= 32) return 0;
    RangeFacts *facts = found(native->key,expr);
    if (facts->type != type || facts->lowered || facts->promoted || facts->narrowed) return 0;
    int wide = type->scalarBits == 64;
    if (expr->kind == RangeNodeBinary) {
        const char *op = expr->name;
        if (!facts->resolvedDeclaration || !(facts->resolvedDeclaration->flags & RangeFlagBuiltin)
            || !(same(op,"+") || same(op,"-") || same(op,"*"))) return 0;
        int a = nativeFloatPart(native,expr->a,type,group,depth+1);
        if (!a) return 0;
        int b = nativeFloatPart(native,expr->b,type,group,depth+1);
        if (!b || group->next >= 32) return 0;
        int dest = group->next++;
        group->operations[dest-16] = expr;
        if (!facts->safeArithmetic) group->needsCheck = 1;
        nativeEmit(native,nativeFloatOp(op,wide,dest,a,b));
        return dest;
    }
    int source = 0;
    if (expr->kind == RangeNodeFloat) {
        long long raw;
        if (!floatLiteralBits(expr->name,type->scalarBits,&raw)) return 0;
        nativeConstant(native,0,(uint64_t)raw);
    } else {
        NativeSlot *slot = nativeRegisterSlot(native,expr);
        if (!slot || slot->type != type) return 0;
        source = slot->reg;
        if (group->inputs[source]) return group->inputs[source];
        group->inputs[source] = group->next;
    }
    nativeEmit(native,armFmovToFloat(wide,group->next,source));
    return group->next++;
}

/* +, - and * propagate every NaN. Check just the root on success;
 * on failure inspect saved results in evaluation order for the original
 * diagnostic. Division also traps on zero, even when the result is infinity. */
static int nativeFloatGroup(Native *native, RangeNode *expr, RangeNode *type)
{
    size_t start = native->machine.size;
    NativeFloatGroup group = {.next = 16};
    int root = nativeFloatPart(native,expr,type,&group,0);
    if (!root) { native->machine.size = start; return 0; }
    int wide = type->scalarBits == 64;
    if (group.needsCheck) {
        nativeEmit(native,armFcmp(wide,root,root));
        size_t ok = nativeEmit(native,armBcond(RangeVC,0));
        for (int reg = 16; reg <= root; reg++)
            if (group.operations[reg-16]) nativeFloatCheck(native,group.operations[reg-16],group.operations[reg-16]->name,type,reg);
        nativeBranchHere(native,ok,armBcond(RangeVC,0));
    }
    nativeEmit(native,armFmovFromFloat(wide,0,root));
    return 1;
}

static void nativeFloatArithmetic(Native *native, RangeNode *expr, RangeNode *type)
{
    const char *op = expr->name;
    int wide = type->scalarBits == 64;
    int check = native->asWritten || !found(native->key,expr)->safeArithmetic;
    nativeFloatOperands(native,type);
    if (check && same(op,"/")) {
        nativeEmit(native,armFcmpZero(wide,1));
        nativeTrap(native,armBcond(RangeEQ,0),expr,"division by zero in '/'");
    }
    nativeEmit(native,nativeFloatOp(op,wide,0,0,1));
    if (check) nativeFloatCheck(native,expr,expr->name,type,0);
    nativeEmit(native,armFmovFromFloat(wide,0,0));
}

/* divisor: 1 when the right operand is a known constant that is neither 0 nor -1. */
static void nativeArithmetic(Native *native, RangeNode *expr, RangeNode *type, int divisor)
{
    if (type->scalarFloat) { nativeFloatArithmetic(native,expr,type); return; }
    const char *op = expr->name;
    char name[160]; describeType(name,sizeof(name),type);
    int wide = type->scalarBits == 64, isSigned = type->scalarSigned;
    if (same(op,"+") || same(op,"-")) {
        int add = same(op,"+");
        if (wide) {
            nativeEmit(native,add ? armAdds(0,0,1) : armSubs(0,0,1));
            nativeTrap(native,armBcond(isSigned ? RangeVS : add ? RangeHS : RangeLO,0),expr,"result of '%s' does not fit %s",op,name);
        } else {
            nativeEmit(native,add ? armAdd(0,0,1) : armSub(0,0,1));
            nativeFits(native,type,expr,op);
        }
    } else if (same(op,"*")) {
        // The full product is checked against 64 bits, then against the width.
        nativeEmit(native,armMul(2,0,1));
        if (isSigned) {
            nativeEmit(native,armSmulh(3,0,1));
            nativeEmit(native,armCmpAsr63(3,2));
            nativeTrap(native,armBcond(RangeNE,0),expr,"result of '*' does not fit %s",name);
        } else {
            nativeEmit(native,armUmulh(3,0,1));
            nativeTrap(native,armCbnz(3,0),expr,"result of '*' does not fit %s",name);
        }
        nativeEmit(native,armMov(0,2));
        nativeFits(native,type,expr,op);
    } else if (same(op,"/") || same(op,"%")) {
        if (!divisor) nativeTrap(native,armCbz(1,0),expr,"division by zero in '%s'",op);
        if (isSigned && wide && same(op,"/") && !divisor) {
            // The minimum divided by -1 is the one quotient outside the range.
            nativeEmit(native,armCmnImm(1,1));
            nativeEmit(native,armBcond(RangeNE,3));
            nativeEmit(native,armNegs(9,0));
            nativeTrap(native,armBcond(RangeVS,0),expr,"result of '/' does not fit %s",name);
        }
        nativeEmit(native,isSigned ? armSdiv(2,0,1) : armUdiv(2,0,1));
        if (same(op,"/")) { nativeEmit(native,armMov(0,2)); nativeFits(native,type,expr,op); }
        else nativeEmit(native,armMsub(0,2,1,0));
    } else nativeMissing(native,expr,"native operator '%s' is not implemented",op);
}

/* ---- unions ----
 * A union value (an enum with payloads) is its tag at offset 0, then the
 * fields of its current case. Fields are numbered across the cases in order;
 * the specialization keeps each one's offset, type, and whether it is stored
 * out of line: then the field holds the address of a block like @many
 * storage, [references][count = 1][value], shared by copies and released
 * when its last reference ends. */

static size_t nativeFirstField(const RangeNode *declaration, const RangeNode *entry)
{
    size_t k = 0;
    for (size_t i = 0; i < declaration->itemCount && declaration->items[i] != entry; ++i)
        if (declaration->items[i]->kind == RangeNodeEnumCase) k += declaration->items[i]->itemCount;
    return k;
}

/* Whether the current case's fields need retaining or releasing. */
static int nativeCaseShares(const RangeNode *type, size_t first, size_t count)
{
    for (size_t k = first; k < first + count; ++k)
        if (type->memberBoxed[k] || nativeSharesSlots(type->memberTypes[k])) return 1;
    return 0;
}

/* Branch past this point unless the union at the address in `base` holds
 * `entry`. Uses x9 and x17. */
static size_t nativeUnlessCase(Native *native, int base, RangeNode *type, RangeNode *entry)
{
    nativeEmit(native,armLoadSized((size_t)type->variantTag,0,17,base,0));
    nativeConstant(native,9,(uint64_t)entry->integer);
    nativeEmit(native,armCmp(17,9));
    return nativeEmit(native,armBcond(RangeNE,0));
}

/* Store the value in x0, a scalar or an aggregate's address, into field k of
 * the union at frame offset `destination`: inline, or in a block of its own
 * when the field is stored out of line. A temporary moving into place is not
 * retained. */
static void nativeStoreField(Native *native, RangeNode *at, RangeNode *type, size_t k, int32_t destination, int moved)
{
    size_t offset = type->memberOffsets[k];
    RangeNode *fieldType = type->memberTypes[k];
    if (type->memberBoxed[k]) {
        nativeEmit(native,armPush(0));            /* the value */
        nativeConstant(native,0,16 + fieldType->size);
        rangeCallImport(&native->machine,"_malloc");
        nativeTrap(native,armCbz(0,0),at,"could not allocate storage for a recursive enum field");
        nativeEmit(native,armMovz(9,1,0));
        nativeEmit(native,armStr(9,0,0));         /* one reference */
        nativeEmit(native,armStr(9,0,8));         /* one slot */
        nativeEmit(native,armPop(1));
        nativeEmit(native,armPush(0));            /* the block */
        nativeEmit(native,armAddImm(0,0,16));
        if (fieldType->scalarBits) nativeStoreScalar(native,1,0,0,fieldType);
        else nativeCopyValue(native,0,1,fieldType,!moved);
        nativeEmit(native,armPop(0));
        nativeFrameAddress(native,1,destination);
        nativeAddOffset(native,1,1,offset);
        nativeEmit(native,armStr(0,1,0));
    } else {
        nativeFrameAddress(native,1,destination);
        if (fieldType->scalarBits) nativeStoreScalar(native,0,1,offset,fieldType);
        else { nativeAddOffset(native,1,1,offset); nativeCopyValue(native,1,0,fieldType,!moved); }
    }
}

/* `.value(number: 7)`: build a case of a union `type` at frame offset
 * `destination`, or in a temporary. */
static RangeNode *nativeVariant(Native *native, RangeNode *at, RangeNode *type, RangeNode *entry,
                                RangeNode **arguments, size_t count, int32_t destination)
{
    if (nativeKind(native,type,at) == NativeNone || !entry) return NULL;
    int temporary = !destination;
    if (temporary) destination = nativeReserve(native,type->size,type->alignment);
    nativeFrameAddress(native,0,destination);
    nativeZero(native,0,type->size);
    nativeConstant(native,1,(uint64_t)entry->integer);
    nativeEmit(native,armStoreSized((size_t)type->variantTag,1,0,0));
    size_t first = nativeFirstField(type->resolvedDeclaration,entry);
    for (size_t j = 0; j < entry->itemCount; ++j) {
        RangeNode *field = entry->items[j], *value = NULL;
        for (size_t i = 0; i < count; ++i) if (found(native->key,arguments[i])->resolvedDeclaration == field) value = arguments[i]->a;
        if (!value || nativeKind(native,type->memberTypes[first + j],field) == NativeNone || !nativeExpression(native,value)) continue;
        nativeStoreField(native,at,type,first + j,destination,nativeTakeTemp(native));
    }
    if (temporary) nativeTrackTemp(native,destination,type);
    else native->resultTemp = -1;
    nativeFrameAddress(native,0,destination);
    return type;
}

/* Make `context` the running one; returns the one it replaces. */
static NativeContext nativeUse(Native *native, NativeContext context)
{
    NativeContext running = {.owner=native->owner,.self=native->self,.function=native->function,.key=native->key,
                             .selfSlot=native->selfSlot,.selfUnpacked=native->selfUnpacked,.building=native->building};
    native->owner = context.owner; native->self = context.self; native->function = context.function;
    native->key = context.key; native->selfSlot = context.selfSlot; native->selfUnpacked = context.selfUnpacked;
    native->building = context.building;
    return running;
}

/* A member's default, compiled where it is declared: in the specialization
 * being constructed, under its key. */
static RangeNode *nativeDefault(Native *native, RangeNode *type, RangeNode *value, int32_t selfSlot, int32_t building)
{
    NativeContext caller = nativeUse(native,(NativeContext){.owner=type->resolvedDeclaration,.self=type,
                                                            .key=keyOf(type->resolvedDeclaration,type),.selfSlot=selfSlot,.building=building});
    RangeNode *result = nativeExpression(native,value);
    nativeUse(native,caller);
    return result;
}

/* Construct `type` at frame offset `destination` (an aggregate), or into x0 (a
 * scalar). Arguments populate the members they name; the rest take their
 * defaults; @many storage starts empty. */
static RangeNode *nativeConstruct(Native *native, RangeNode *at, RangeNode *type, RangeNode **arguments,
                                  size_t count, int32_t destination)
{
    int kind = nativeKind(native,type,at);
    if (kind == NativeNone) return NULL;
    RangeNode *declaration = type->resolvedDeclaration, *key = keyOf(declaration,type);
    if (kind == NativeScalar) {
        // A scalar's single input is the value itself.
        int defaulted;
        RangeNode *value = constructionSingle(key,declaration,arguments,count,&defaulted);
        native->resultTemp = -1;
        if (!value) nativeEmit(native,armMovz(0,0,0));
        else if (defaulted) nativeDefault(native,type,value,0,0);
        else {
            RangeNode *from = nativeExpression(native,value);
            if (from && from != type && from->scalarBits && scalarDeclaration(from->resolvedDeclaration)) nativeConvert(native,from,type,at);
        }
        return type;
    }
    int temporary = !destination;
    if (temporary) destination = nativeReserve(native,type->size ? type->size : 1,type->alignment);
    if (bytesType(type)) {
        // Like a scalar, a bytes construct's single input is the value itself:
        // `String("hi")` is the literal's bytes, and `String()` its default's.
        int defaulted;
        RangeNode *value = constructionSingle(key,declaration,arguments,count,&defaulted);
        nativeFrameAddress(native,0,destination);
        nativeZero(native,0,type->size);
        if (value) {
            if (!(defaulted ? nativeDefault(native,type,value,0,0) : nativeExpression(native,value))) return NULL;
            int moved = nativeTakeTemp(native);
            nativeFrameAddress(native,1,destination);
            nativeCopyValue(native,1,0,type,!moved);
        }
        if (temporary) nativeTrackTemp(native,destination,type);
        else native->resultTemp = -1;
        nativeFrameAddress(native,0,destination);
        return type;
    }
    if (declaration->kind == RangeNodeEnum) {
        // `Tree(.leaf(value: 1))` copies the case value given.
        if (count != 1 || !nativeExpression(native,arguments[0]->a)) return NULL;
        int moved = nativeTakeTemp(native);
        nativeFrameAddress(native,1,destination);
        nativeCopyValue(native,1,0,type,!moved);
        if (temporary) nativeTrackTemp(native,destination,type);
        else native->resultTemp = -1;
        nativeFrameAddress(native,0,destination);
        return type;
    }
    // Zeroed first, unless its members are scalars that fill it: each is then written.
    size_t filled = 0;
    int scalars = type->memberOffsets != NULL;
    for (size_t i = 0; scalars && i < declaration->itemCount; ++i) {
        if (type->memberOffsets[i] == SIZE_MAX) continue;
        RangeNode *member = type->memberTypes[i];
        if (!member || !member->scalarBits || declaration->items[i]->kind == RangeNodeBinding) scalars = 0;
        else filled += member->size;
    }
    nativeFrameAddress(native,0,destination);
    if (!scalars || filled != type->size) nativeZero(native,0,type->size);
    // Members are initialized in declaration order; a default sees the ones
    // before it by name, through slots aliasing them in place, and a derived
    // member computed on the value being built. Nothing else sees those: in
    // `Point(x: 1, y: place.move(by: 2))` the x that move sets is place's.
    int32_t selfSlot = 0;
    for (size_t i = 0; !selfSlot && i < declaration->itemCount; ++i)
        if (declaration->items[i]->kind == RangeNodeDerived || declaration->items[i]->kind == RangeNodeBinding) {
            selfSlot = nativeReserve(native,8,8);
            nativeStore(native,0,selfSlot);
        }
    size_t aliases = native->slotCount, previous = SIZE_MAX;
    for (size_t i = 0; i < declaration->itemCount; ++i) {
        RangeNode *member = declaration->items[i];
        size_t offset = type->memberOffsets ? type->memberOffsets[i] : SIZE_MAX;
        if (offset == SIZE_MAX || (member->flags & RangeFlagMany) || member->kind == RangeNodeDerived) continue;
        if (previous != SIZE_MAX && declaration->items[previous]->kind != RangeNodeBinding) {
            // The member stored before this one is initialized now; a binding
            // before it is read through the value being built.
            NativeSlot alias = {.declaration=declaration->items[previous],.offset=destination + (int32_t)type->memberOffsets[previous],
                .type=type->memberTypes[previous],.alias=1,.packed=1,.building=destination};
            NATIVE_PUSH(native->slots,native->slotCount,native->slotCapacity,alias);
        }
        previous = i;
        RangeNode *memberType = type->memberTypes[i], *value = constructionArgument(native->key,member,arguments,count);
        if (member->kind == RangeNodeBinding) {
            // `$amount`: the address of the state's cell, which the binding reads and writes.
            int frameSlot = 0;
            if (!value || value->kind != RangeNodeBindingArgument || !nativeAddress(native,value->a,&frameSlot)) continue;
            nativeFrameAddress(native,1,destination);
            nativeAddOffset(native,1,1,offset);
            nativeEmit(native,armStr(0,1,0));
            continue;
        }
        int memberKind = nativeKind(native,memberType,member);
        if (memberKind == NativeNone) continue;
        if (value) nativeExpression(native,value);
        else if ((value = declarationValue(key,member)) == member) {
            // A default that constructs: its arguments are the declaration's.
            NativeContext caller = nativeUse(native,(NativeContext){.owner=declaration,.self=type,.key=key,.selfSlot=selfSlot,.building=destination});
            nativeConstruct(native,member,memberType,member->items,member->itemCount,destination + (int32_t)offset);
            nativeUse(native,caller);
            if (memberKind == NativeScalar) { nativeFrameAddress(native,1,destination); nativeStoreScalar(native,0,1,offset,memberType); }
            continue;
        } else if (value) nativeDefault(native,type,value,selfSlot,destination);
        else continue; /* required inputs are enforced by the type checker */
        int moved = nativeTakeTemp(native);
        nativeFrameAddress(native,1,destination);
        if (memberKind == NativeScalar) nativeStoreScalar(native,0,1,offset,memberType);
        else { nativeAddOffset(native,1,1,offset); nativeCopyValue(native,1,0,memberType,!moved); }
    }
    native->slotCount = aliases;
    // A default may have read a derived member before the members after it
    // were set: no result is kept from construction.
    for (size_t i = 0; type->memberFeeds && i < declaration->itemCount; ++i) {
        if (declaration->items[i]->kind != RangeNodeDerived || type->memberOffsets[i] == SIZE_MAX) continue;
        nativeFrameAddress(native,9,destination);
        nativeAddOffset(native,9,9,type->memberOffsets[i] + type->memberTypes[i]->size);
        nativeEmit(native,armStoreSized(1,31,9,0));
    }
    if (temporary) nativeTrackTemp(native,destination,type);
    else native->resultTemp = -1;
    nativeFrameAddress(native,0,destination);
    return type;
}

/* ---- ownership ----
 * Values holding @many storage own references to their blocks. A local or
 * parameter ends at the end of its block (a return ends every value in
 * scope); a temporary ends with its statement unless it is moved into place;
 * an overwritten value ends when its place is assigned. Ending releases each
 * block through a subroutine per type; a block whose references reach zero
 * releases its elements and is freed. */

static size_t nativeHelper(Native *native, RangeNode *type, int block)
{
    for (size_t i = 0; i < native->helperCount; ++i)
        if (native->helpers[i].type == type && native->helpers[i].block == block) return i;
    NativeHelper helper = {.type=type,.block=block};
    NATIVE_PUSH(native->helpers,native->helperCount,native->helperCapacity,helper);
    return native->helperCount - 1;
}

static void nativeCallToward(Native *native, RangeNode *type, RangeNode *toward)
{
    size_t index = native->helperCount;
    for (size_t i = 0; i < native->helperCount && index == native->helperCount; ++i)
        if (native->helpers[i].type == type && native->helpers[i].block == NativeReleaseToward && native->helpers[i].toward == toward) index = i;
    if (index == native->helperCount) {
        NativeHelper helper = {.type=type,.block=NativeReleaseToward,.toward=toward};
        NATIVE_PUSH(native->helpers,native->helperCount,native->helperCapacity,helper);
    }
    NativeHelperCall call = {.at=nativeEmit(native,armBl(0)),.helper=index};
    NATIVE_PUSH(native->helperCalls,native->helperCallCount,native->helperCallCapacity,call);
}

static void nativeCallHelper(Native *native, RangeNode *type, int block)
{
    NativeHelperCall call = {.at=nativeEmit(native,armBl(0)),.helper=nativeHelper(native,type,block)};
    NATIVE_PUSH(native->helperCalls,native->helperCallCount,native->helperCallCapacity,call);
}

/* Release the value of `type` at the address in x0. Clobbers caller-saved registers. */
static void nativeRelease(Native *native, RangeNode *type)
{
    if (nativeSharesSlots(type)) nativeCallHelper(native,type,0);
}

static void nativeTrackTemp(Native *native, int32_t offset, RangeNode *type)
{
    native->resultTemp = -1;
    if (!nativeSharesSlots(type)) return;
    NativeTemp temp = {.offset=offset,.type=type};
    NATIVE_PUSH(native->temps,native->tempCount,native->tempCapacity,temp);
    native->resultTemp = (long)native->tempCount - 1;
}

/* The last expression's temporary moves into place: it no longer ends. */
static int nativeTakeTemp(Native *native)
{
    if (native->resultTemp < 0) return 0;
    native->temps[native->resultTemp].consumed = 1;
    native->resultTemp = -1;
    return 1;
}

static void nativeReleaseTemps(Native *native, size_t from)
{
    for (size_t i = native->tempCount; i-- > from;) {
        if (native->temps[i].consumed) continue;
        nativeFrameAddress(native,0,native->temps[i].offset);
        nativeRelease(native,native->temps[i].type);
    }
    native->tempCount = from;
    native->resultTemp = -1;
}

static void nativeReleaseSlots(Native *native, size_t from)
{
    for (size_t i = native->slotCount; i-- > from;) {
        RangeNode *type = native->slots[i].type;
        if (!type || native->slots[i].alias || !native->slots[i].offset || type->scalarBits || !nativeSharesSlots(type)) continue;
        nativeFrameAddress(native,0,native->slots[i].offset);
        nativeRelease(native,type);
    }
}

/* ---- @many storage ----
 * A @many member holds the address of a C heap block, or zero while empty:
 * [references: 8 bytes][slot count: 8 bytes][slots]. Storage is copy-on-write:
 * copying a value retains each block it reaches, and resize or write on a
 * shared block first give the writer its own block (cloned with libSystem
 * malloc and memcpy, retaining its elements; the old block loses a reference).
 * resize grows with realloc and zero-fills new slots, or releases the slots
 * it gives back; read and write check the index against the count C keeps.
 * Blocks are never released when values end,
 * and never freed. The block belongs to the construct's single @many member;
 * its element size comes from that member's declared type in this
 * specialization. */

/* filled: the offset of the integer that says how many slots are filled, of
 * type count; SIZE_MAX when no member applies @filled. */
typedef struct { size_t offset; RangeNode *element; size_t filled; RangeNode *count; } NativeSlots;

static size_t nativePartCount(const RangeNode *);

static int nativeSlotsOf(Native *native, RangeNode *self, RangeNode *at, NativeSlots *slots)
{
    RangeNode *declaration = self->resolvedDeclaration, *member = NULL;
    size_t index = SIZE_MAX, found = 0;
    for (size_t i = 0; i < declaration->itemCount; ++i)
        if (rangeNodeDeclaresValue(declaration->items[i]->kind) && (declaration->items[i]->flags & RangeFlagMany)) {
            member = declaration->items[i]; index = i; ++found;
        }
    if (found != 1 || !layoutOf(native->typer,self,at) || !self->memberOffsets || self->memberOffsets[index] == SIZE_MAX) {
        nativeMissing(native,at,"slot builtins need exactly one @many member with a layout");
        return 0;
    }
    RangeNode *element = manyElement(native->typer,self,member);
    if (nativeKind(native,element,member) == NativeNone) return 0;
    for (size_t k = 0; macroUnion(element) && k < nativePartCount(element); ++k)
        if (element->memberBoxed[k]) {
            nativeMissing(native,at,"@many storage of %s values is not implemented when %s holds %s values",
                          element->name,element->resolvedDeclaration->items[k]->name,element->name);
            return 0;
        }
    slots->offset = self->memberOffsets[index];
    slots->element = element;
    size_t filled = filledMember(declaration);
    slots->filled = filled == SIZE_MAX ? SIZE_MAX : self->memberOffsets[filled];
    slots->count = filled == SIZE_MAX ? NULL : self->memberTypes[filled];
    if (filled != SIZE_MAX && (slots->filled == SIZE_MAX || !slots->count->scalarBits || slots->count->scalarFloat || isEnum(slots->count))) {
        nativeMissing(native,declaration->items[filled],"@filled marks an integer state");
        return 0;
    }
    return 1;
}

/* A value of `type` holds @many storage, directly or in a member. */
static int nativeSharesSlots(const RangeNode *type)
{
    if (bytesType(type)) return 1; /* its owning block, when it has one */
    if (!type || type->kind != RangeNodeSpecialization || type->scalarBits || !type->memberOffsets) return 0;
    RangeNode *declaration = type->resolvedDeclaration;
    if (type->variantTag) {
        size_t fields = nativeFirstField(declaration,NULL);
        return nativeCaseShares(type,0,fields);
    }
    for (size_t i = 0; i < declaration->itemCount; ++i) {
        if (type->memberOffsets[i] == SIZE_MAX) continue;
        if ((declaration->items[i]->flags & RangeFlagMany) || nativeSharesSlots(type->memberTypes[i])) return 1;
    }
    return 0;
}

/* Retain every block the value at [base + offset] holds. Uses x9, x11, x13. */
static void nativeRetainBlock(Native *native, int base, size_t at)
{
    nativeAddOffset(native,13,base,at);
    nativeEmit(native,armLdr(9,13,0));
    nativeEmit(native,armCbz(9,4));
    nativeEmit(native,armLdr(11,9,0));
    nativeEmit(native,armAddImm(11,11,1));
    nativeEmit(native,armStr(11,9,0));
}

static void nativeCallHelper(Native *, RangeNode *, int);
static void nativeRetain(Native *, int, size_t, RangeNode *);

/* How many blocks a retain of `type` written in line would reach, a union
 * counting as more than is written in line: past two, the retain is the
 * type's subroutine, compiled once, as its release is. */
static size_t nativeRetainWeight(const RangeNode *type)
{
    if (bytesType(type)) return 1;
    if (type->variantTag) return 3;
    size_t weight = 0;
    const RangeNode *declaration = type->resolvedDeclaration;
    for (size_t i = 0; type->memberOffsets && i < declaration->itemCount && weight < 3; ++i) {
        if (type->memberOffsets[i] == SIZE_MAX) continue;
        if (declaration->items[i]->flags & RangeFlagMany) ++weight;
        else if (nativeSharesSlots(type->memberTypes[i])) weight += nativeRetainWeight(type->memberTypes[i]);
    }
    return weight;
}

static void nativeRetainHere(Native *native, int base, size_t offset, RangeNode *type)
{
    RangeNode *declaration = type->resolvedDeclaration;
    if (bytesType(type)) { nativeRetainBlock(native,base,offset + 16); return; }
    if (type->variantTag) {
        // Only the current case's fields hold references.
        for (size_t i = 0, k = 0; i < declaration->itemCount; ++i) {
            RangeNode *entry = declaration->items[i];
            if (entry->kind != RangeNodeEnumCase) continue;
            size_t first = k;
            k += entry->itemCount;
            if (!nativeCaseShares(type,first,entry->itemCount)) continue;
            nativeAddOffset(native,13,base,offset);
            size_t skip = nativeUnlessCase(native,13,type,entry);
            for (size_t f = first; f < k; ++f) {
                if (type->memberBoxed[f]) nativeRetainBlock(native,base,offset + type->memberOffsets[f]);
                else if (nativeSharesSlots(type->memberTypes[f])) nativeRetain(native,base,offset + type->memberOffsets[f],type->memberTypes[f]);
            }
            nativeBranchHere(native,skip,armBcond(RangeNE,0));
        }
        return;
    }
    for (size_t i = 0; i < declaration->itemCount; ++i) {
        if (!type->memberOffsets || type->memberOffsets[i] == SIZE_MAX) continue;
        size_t at = offset + type->memberOffsets[i];
        if (declaration->items[i]->flags & RangeFlagMany) nativeRetainBlock(native,base,at);
        else if (nativeSharesSlots(type->memberTypes[i])) nativeRetain(native,base,at,type->memberTypes[i]);
    }
}

static void nativeRetain(Native *native, int base, size_t offset, RangeNode *type)
{
    if (nativeRetainWeight(type) < 3) { nativeRetainHere(native,base,offset,type); return; }
    nativeAddOffset(native,13,base,offset);
    nativeCallHelper(native,type,NativeRetainValue);
}

/* Retain the elements of the block in x6, x7 slots long. Uses x14-x16. */
static void nativeRetainElements(Native *native, RangeNode *element)
{
    if (!nativeSharesSlots(element)) return;
    nativeEmit(native,armMovz(14,0,0));
    size_t top = native->machine.size;
    nativeEmit(native,armCmp(14,7));
    size_t done = nativeEmit(native,armBcond(RangeHS,0));
    nativeConstant(native,16,element->size);
    nativeEmit(native,armMul(15,14,16));
    nativeEmit(native,armAdd(15,15,6));
    nativeEmit(native,armAddImm(15,15,16));
    nativeRetain(native,15,0,element);
    nativeEmit(native,armAddImm(14,14,1));
    nativeEmit(native,armB(-(int32_t)((native->machine.size - top) / 4)));
    rangePatch(&native->machine,done,armBcond(RangeHS,(int32_t)((native->machine.size - done) / 4)));
}

/* Copy a value; with `retain`, the copy also holds references to its blocks.
 * A temporary moving into place is not retained. */
static void nativeCopyValue(Native *native, int destination, int source, RangeNode *type, int retain)
{
    nativeCopy(native,destination,source,type->size);
    if (retain && nativeSharesSlots(type)) nativeRetain(native,destination,0,type);
}

/* x1 = the block of the receiver at the address x1 holds; x2 = its slot
 * count, or with `filled` how many of them are filled. What says so can be
 * written by anyone, so it never counts more than there are. */
static void nativeLoadSlots(Native *native, NativeSlots *slots, int filled)
{
    filled = filled && slots->count;
    if (filled) nativeLoadScalar(native,9,1,slots->filled,slots->count);
    nativeAddOffset(native,1,1,slots->offset);
    nativeEmit(native,armLdr(1,1,0));
    nativeEmit(native,armMovz(2,0,0));
    nativeEmit(native,armCbz(1,2));
    nativeEmit(native,armLdr(2,1,8));
    if (!filled) return;
    nativeEmit(native,armCmp(9,2));
    nativeEmit(native,armCsel(2,9,2,RangeLO));
}

/* The same of the receiver whose address is at [sp + depth]. */
static void nativeLoadBlock(Native *native, NativeSlots *slots, uint32_t depth, int filled)
{
    nativeEmit(native,armLdr(1,31,depth));
    nativeLoadSlots(native,slots,filled);
}

/* Trap unless x3 < x2, as nativeLoadSlots leaves it. */
static void nativeSlotCheck(Native *native, NativeSlots *slots, RangeNode *at)
{
    nativeEmit(native,armCmp(3,2));
    if (!slots->count) { nativeTrap(native,armBcond(RangeHS,0),at,"slot index is outside the @many storage"); return; }
    nativeTrap(native,armBcond(RangeHS,0),at,"no element at ");
    NativeTrap *trap = &native->traps[native->trapCount - 1];
    trap->message = rangeArenaIntern(native->report->arena,trap->message,strlen(trap->message) - 1); /* no newline yet */
    trap->element = 1;
}

/* x0 = the address of slot x3 in the block in x1, after checking x3 < x2. */
static void nativeSlotAddress(Native *native, NativeSlots *slots, RangeNode *at)
{
    nativeSlotCheck(native,slots,at);
    size_t size = slots->element->size;
    nativeEmit(native,armAddImm(0,1,16));
    if (size && !(size & (size - 1)) && size <= 4096) {
        int shift = 0;
        while ((size_t)1 << shift < size) ++shift;
        nativeEmit(native,0x8B000000u | 3u << 16 | (uint32_t)shift << 10 | 0u << 5 | 0u); /* add x0, x0, x3, lsl #shift */
        return;
    }
    nativeConstant(native,4,size);
    nativeEmit(native,armMul(4,3,4));
    nativeEmit(native,armAdd(0,0,4));
}

/* Give the receiver at [sp + depth] a block no other value shares. */
static void nativeUnique(Native *native, NativeSlots *slots, uint32_t depth, RangeNode *at)
{
    nativeEmit(native,armLdr(1,31,depth));
    nativeAddOffset(native,1,1,slots->offset);
    nativeEmit(native,armLdr(1,1,0));
    size_t empty = nativeEmit(native,armCbz(1,0));
    nativeEmit(native,armLdr(2,1,0));
    nativeEmit(native,armCmpImm(2,1));
    size_t owned = nativeEmit(native,armBcond(RangeLS,0));
    nativeEmit(native,armLdr(3,1,8));
    nativeConstant(native,4,slots->element->size);
    nativeEmit(native,armMul(4,3,4));
    nativeEmit(native,armAddImm(4,4,16));    /* bytes */
    nativeEmit(native,armPush(1));            /* old block */
    nativeEmit(native,armPush(4));            /* bytes */
    nativeEmit(native,armMov(0,4));
    rangeCallImport(&native->machine,"_malloc");
    nativeTrap(native,armCbz(0,0),at,"could not allocate @many storage");
    nativeEmit(native,armLdr(2,31,0));        /* bytes */
    nativeEmit(native,armLdr(1,31,16));       /* old block */
    nativeEmit(native,armPush(0));            /* new block */
    rangeCallImport(&native->machine,"_memcpy");
    nativeEmit(native,armLdr(6,31,0));
    nativeEmit(native,armMovz(9,1,0));
    nativeEmit(native,armStr(9,6,0));         /* the new block has one reference */
    nativeEmit(native,armLdr(7,6,8));
    nativeRetainElements(native,slots->element);
    nativeEmit(native,armLdr(1,31,32));       /* old block loses a reference */
    nativeEmit(native,armLdr(2,1,0));
    nativeEmit(native,armSubImm(2,2,1));
    nativeEmit(native,armStr(2,1,0));
    nativeEmit(native,armLdr(6,31,0));
    nativeEmit(native,armAddImm(31,31,48));
    nativeEmit(native,armLdr(1,31,depth));
    nativeAddOffset(native,1,1,slots->offset);
    nativeEmit(native,armStr(6,1,0));         /* the receiver holds the new block */
    nativeBranchHere(native,empty,armCbz(1,0));
    nativeBranchHere(native,owned,armBcond(RangeLS,0));
}

/* ---- partitioned @many storage ----
 * A @many member whose elements are a macro's values (see macroUnion) keeps
 * them partitioned by type: each type applying the macro has a block of its
 * own, holding its values alone, in their order among the elements, as
 * ordinary @many storage does; and one order list says, per position, which
 * type's block holds that element and where. The member's block is
 *
 *   [references][slots][live][block 0][count 0] … [block k-1][count k-1][order: slots × 8]
 *
 * where live is one past the last position holding an element, and an order
 * entry is zero for an empty position, else (case + 1) << 32 | the index in
 * that case's block. Each case's block is [references][slots][values], its
 * slots past its count zero. Copies share the member's block and each
 * case's, each copied on write apart. resize, read and write act on it
 * through subroutines emitted once per element type; reading a position is
 * O(1), and writing another type there moves the entries after it, O(n).
 * resize to fewer positions than live takes the elements past them out of
 * their cases' blocks, the last first. */

static int nativePartitioned(const RangeNode *element) { return macroUnion(element); }

static size_t nativePartCount(const RangeNode *type)
{
    size_t cases = 0;
    for (size_t i = 0; i < type->resolvedDeclaration->itemCount; ++i)
        if (type->resolvedDeclaration->items[i]->kind == RangeNodeEnumCase) ++cases;
    return cases;
}

static uint32_t armLsr(int rd, int rn, int shift) { return 0xD340FC00u | (uint32_t)shift << 16 | (uint32_t)rn << 5 | (uint32_t)rd; }
static uint32_t armLsl(int rd, int rn, int shift)
{
    return 0xD3400000u | (uint32_t)((64 - shift) & 63) << 16 | (uint32_t)(63 - shift) << 10 | (uint32_t)rn << 5 | (uint32_t)rd;
}

/* A subroutine's locals, below its frame pointer. */
static void nativeLocalLoad(Native *native, int rt, int local) { nativeEmit(native,armLdur(rt,29,-8 * (local + 1))); }
static void nativeLocalStore(Native *native, int rt, int local) { nativeEmit(native,armStur(rt,29,-8 * (local + 1))); }

/* x0 = the member's block, from the member's address in local 0. */
static void nativePartsBlock(Native *native, int rd)
{
    nativeLocalLoad(native,rd,0);
    nativeEmit(native,armLdr(rd,rd,0));
}

/* Branch past this point unless x5 holds case t + 1. Uses x9. */
static size_t nativeUnlessPart(Native *native, size_t t)
{
    nativeConstant(native,9,t + 1);
    nativeEmit(native,armCmp(5,9));
    return nativeEmit(native,armBcond(RangeNE,0));
}

/* rd = the address of value x[index] of the case block in rb, `size` bytes each. Uses x9. */
static void nativePartSlot(Native *native, int rd, int rb, int index, size_t size)
{
    nativeConstant(native,9,size);
    nativeEmit(native,armMul(9,index,9));
    nativeEmit(native,armAdd(rd,rb,9));
    nativeEmit(native,armAddImm(rd,rd,16));
}

/* Order entries of case x5 whose index compares to local `bound` as `cond`
 * selects move by `step` (1 or -1). Uses x4, x6-x9, x13, x14. */
static void nativePartsShift(Native *native, size_t header, int bound, int cond, int step)
{
    nativePartsBlock(native,0);
    nativeEmit(native,armLdr(7,0,16));
    nativeConstant(native,13,header);
    nativeEmit(native,armAdd(13,0,13));
    nativeEmit(native,armMovz(14,0,0));
    nativeLocalLoad(native,8,bound);
    size_t top = native->machine.size;
    nativeEmit(native,armCmp(14,7));
    size_t done = nativeEmit(native,armBcond(RangeHS,0));
    nativeEmit(native,armLsl(9,14,3));
    nativeEmit(native,armAdd(9,13,9));
    nativeEmit(native,armLdr(4,9,0));
    nativeEmit(native,armLsr(6,4,32));
    nativeEmit(native,armCmp(6,5));
    size_t other = nativeEmit(native,armBcond(RangeNE,0));
    nativeEmit(native,armUbfx(6,4,32));
    nativeEmit(native,armCmp(6,8));
    size_t kept = nativeEmit(native,armBcond(cond ^ 1,0));
    nativeEmit(native,step > 0 ? armAddImm(4,4,1) : armSubImm(4,4,1));
    nativeEmit(native,armStr(4,9,0));
    nativeBranchHere(native,other,armBcond(RangeNE,0));
    nativeBranchHere(native,kept,armBcond(cond ^ 1,0));
    nativeEmit(native,armAddImm(14,14,1));
    nativeEmit(native,armB(-(int32_t)((native->machine.size - top) / 4)));
    nativeBranchHere(native,done,armBcond(RangeHS,0));
}

static void nativePartsBody(Native *native, RangeNode *type, int kind)
{
    RangeNode *declaration = type->resolvedDeclaration;
    size_t cases = nativePartCount(type), header = 24 + 16 * cases;
    nativeEmit(native,armSubImm(31,31,96));  /* twelve locals */
    NativeJump ends[256], done[256];
    size_t endCount = 0, doneCount = 0;
    if (cases > 256) { nativeMissing(native,declaration,"partitioned @many storage of more than 256 types is not implemented"); return; }
    switch (kind) {
    case NativePartsRelease: {
        // x0 = the block: drop one reference; at zero release each case's block and free it.
        size_t empty = nativeEmit(native,armCbz(0,0));
        nativeEmit(native,armLdr(1,0,0));
        nativeEmit(native,armSubImm(1,1,1));
        nativeEmit(native,armStr(1,0,0));
        size_t shared = nativeEmit(native,armCbnz(1,0));
        nativeLocalStore(native,0,0);
        for (size_t t = 0; t < cases; ++t) {
            nativeLocalLoad(native,0,0);
            nativeEmit(native,armLdr(0,0,24 + 16 * t));
            nativeCallHelper(native,type->memberTypes[t],NativeReleaseBlock);
        }
        nativeLocalLoad(native,0,0);
        rangeCallImport(&native->machine,"_free");
        nativeBranchHere(native,empty,armCbz(0,0));
        nativeBranchHere(native,shared,armCbnz(1,0));
        break;
    }
    case NativeUniqueBlock: {
        // x0 = the address of a block of `type` values: give it a block no other value shares.
        nativeLocalStore(native,0,0);
        nativeEmit(native,armLdr(1,0,0));
        size_t empty = nativeEmit(native,armCbz(1,0));
        nativeEmit(native,armLdr(2,1,0));
        nativeEmit(native,armCmpImm(2,1));
        size_t owned = nativeEmit(native,armBcond(RangeLS,0));
        nativeLocalStore(native,1,1);
        nativeEmit(native,armLdr(3,1,8));
        nativeConstant(native,4,type->size);
        nativeEmit(native,armMul(3,3,4));
        nativeEmit(native,armAddImm(0,3,16));
        nativeLocalStore(native,0,2);
        rangeCallImport(&native->machine,"_malloc");
        nativeTrap(native,armCbz(0,0),type->resolvedDeclaration,"could not allocate @many storage");
        nativeLocalStore(native,0,3);
        nativeLocalLoad(native,1,1);
        nativeLocalLoad(native,2,2);
        rangeCallImport(&native->machine,"_memcpy");
        nativeLocalLoad(native,6,3);
        nativeEmit(native,armMovz(9,1,0));
        nativeEmit(native,armStr(9,6,0));
        nativeEmit(native,armLdr(7,6,8));
        nativeRetainElements(native,type);
        nativeLocalLoad(native,1,1);
        nativeEmit(native,armLdr(2,1,0));
        nativeEmit(native,armSubImm(2,2,1));
        nativeEmit(native,armStr(2,1,0));
        nativeLocalLoad(native,0,0);
        nativeLocalLoad(native,6,3);
        nativeEmit(native,armStr(6,0,0));
        nativeBranchHere(native,empty,armCbz(1,0));
        nativeBranchHere(native,owned,armBcond(RangeLS,0));
        break;
    }
    case NativePartsUnique: {
        // x0 = the member's address: give it a block no other value shares;
        // the case blocks stay shared, each gaining a reference.
        nativeLocalStore(native,0,0);
        nativeEmit(native,armLdr(1,0,0));
        size_t empty = nativeEmit(native,armCbz(1,0));
        nativeEmit(native,armLdr(2,1,0));
        nativeEmit(native,armCmpImm(2,1));
        size_t owned = nativeEmit(native,armBcond(RangeLS,0));
        nativeLocalStore(native,1,1);
        nativeEmit(native,armLdr(3,1,8));
        nativeEmit(native,armLsl(3,3,3));
        nativeConstant(native,4,header);
        nativeEmit(native,armAdd(0,3,4));
        nativeLocalStore(native,0,2);
        rangeCallImport(&native->machine,"_malloc");
        nativeTrap(native,armCbz(0,0),declaration,"could not allocate @many storage");
        nativeLocalStore(native,0,3);
        nativeLocalLoad(native,1,1);
        nativeLocalLoad(native,2,2);
        rangeCallImport(&native->machine,"_memcpy");
        nativeLocalLoad(native,6,3);
        nativeEmit(native,armMovz(9,1,0));
        nativeEmit(native,armStr(9,6,0));
        for (size_t t = 0; t < cases; ++t) nativeRetainBlock(native,6,24 + 16 * t);
        nativeLocalLoad(native,1,1);
        nativeEmit(native,armLdr(2,1,0));
        nativeEmit(native,armSubImm(2,2,1));
        nativeEmit(native,armStr(2,1,0));
        nativeLocalLoad(native,0,0);
        nativeLocalLoad(native,6,3);
        nativeEmit(native,armStr(6,0,0));
        nativeBranchHere(native,empty,armCbz(1,0));
        nativeBranchHere(native,owned,armBcond(RangeLS,0));
        break;
    }
    case NativePartsResize: {
        // x0 = the member's address, x1 = the slot count.
        nativeLocalStore(native,0,0);
        nativeLocalStore(native,1,1);
        nativeCallHelper(native,type,NativePartsUnique);
        nativePartsBlock(native,1);
        nativeLocalStore(native,1,2);
        nativeEmit(native,armMovz(2,0,0));
        size_t none = nativeEmit(native,armCbz(1,0));
        // Fewer slots than live: the elements at positions n and past end,
        // the last first, each leaving its case's block, as resize of
        // storage that is not partitioned releases the slots past n.
        size_t top = native->machine.size;
        nativePartsBlock(native,1);
        nativeEmit(native,armLdr(3,1,16));       /* live */
        nativeLocalLoad(native,4,1);
        nativeEmit(native,armCmp(4,3));
        size_t within = nativeEmit(native,armBcond(RangeHS,0));
        nativeEmit(native,armSubImm(3,3,1));
        nativeEmit(native,armStr(3,1,16));
        nativeConstant(native,6,header);
        nativeEmit(native,armAdd(6,1,6));
        nativeEmit(native,armLsl(7,3,3));
        nativeEmit(native,armAdd(6,6,7));
        nativeEmit(native,armLdr(4,6,0));
        nativeEmit(native,armStr(31,6,0));       /* the entry empties */
        nativeEmit(native,armCbz(4,-(int32_t)((native->machine.size - top) / 4)));
        nativeLocalLoad(native,0,0);
        nativeEmit(native,armLsr(1,4,32));
        nativeEmit(native,armUbfx(2,4,32));
        nativeCallHelper(native,type,NativePartsTake);
        nativeEmit(native,armB(-(int32_t)((native->machine.size - top) / 4)));
        nativeBranchHere(native,within,armBcond(RangeHS,0));
        nativeEmit(native,armLdr(2,1,8));        /* the old slot count */
        nativeBranchHere(native,none,armCbz(1,0));
        nativeLocalStore(native,2,3);
        nativeLocalLoad(native,1,1);
        nativeEmit(native,armLsl(1,1,3));
        nativeConstant(native,4,header);
        nativeEmit(native,armAdd(1,1,4));
        nativeLocalLoad(native,0,2);
        rangeCallImport(&native->machine,"_realloc");
        nativeTrap(native,armCbz(0,0),declaration,"resize could not allocate @many storage");
        nativeLocalStore(native,0,4);
        nativeLocalLoad(native,1,0);
        nativeEmit(native,armStr(0,1,0));        /* the member holds the block */
        nativeEmit(native,armMovz(9,1,0));
        nativeEmit(native,armStr(9,0,0));
        nativeLocalLoad(native,3,1);
        nativeEmit(native,armStr(3,0,8));
        // A new block starts with nothing in it.
        nativeLocalLoad(native,2,2);
        size_t had = nativeEmit(native,armCbnz(2,0));
        nativeEmit(native,armAddImm(0,0,16));
        nativeEmit(native,armMovz(1,0,0));
        nativeConstant(native,2,header - 16);
        rangeCallImport(&native->machine,"_memset");
        nativeBranchHere(native,had,armCbnz(2,0));
        // Zero the order entries past the old slot count.
        nativeLocalLoad(native,2,3);
        nativeLocalLoad(native,3,1);
        nativeEmit(native,armCmp(3,2));
        size_t smaller = nativeEmit(native,armBcond(RangeLS,0));
        nativeEmit(native,armSub(5,3,2));
        nativeEmit(native,armLsl(5,5,3));
        nativeEmit(native,armLsl(6,2,3));
        nativeLocalLoad(native,0,4);
        nativeConstant(native,7,header);
        nativeEmit(native,armAdd(0,0,7));
        nativeEmit(native,armAdd(0,0,6));
        nativeEmit(native,armMovz(1,0,0));
        nativeEmit(native,armMov(2,5));
        rangeCallImport(&native->machine,"_memset");
        nativeBranchHere(native,smaller,armBcond(RangeLS,0));
        break;
    }
    case NativePartsRead: {
        // x0 = the block, x1 = the position, x2 = where the value goes. x0 = 1
        // when the position holds an element, which is copied there, holding
        // its own references; else 0.
        nativeLocalStore(native,0,0);
        nativeLocalStore(native,2,2);
        nativeConstant(native,3,header);
        nativeEmit(native,armAdd(3,0,3));
        nativeEmit(native,armLsl(4,1,3));
        nativeEmit(native,armAdd(3,3,4));
        nativeEmit(native,armLdr(4,3,0));
        nativeEmit(native,armMovz(0,0,0));
        size_t empty = nativeEmit(native,armCbz(4,0));
        nativeEmit(native,armLsr(5,4,32));
        nativeEmit(native,armUbfx(6,4,32));
        nativeLocalStore(native,6,3);
        for (size_t t = 0; t < cases; ++t) {
            RangeNode *payload = type->memberTypes[t];
            size_t skip = nativeUnlessPart(native,t);
            nativeLocalLoad(native,1,0);
            nativeEmit(native,armLdr(1,1,24 + 16 * t));
            nativeLocalLoad(native,6,3);
            nativePartSlot(native,1,1,6,payload->size);
            nativeLocalLoad(native,0,2);
            nativeZero(native,0,type->size);
            nativeConstant(native,9,t);
            nativeEmit(native,armStoreSized((size_t)type->variantTag,9,0,0));
            nativeAddOffset(native,0,0,type->memberOffsets[t]);
            nativeCopyValue(native,0,1,payload,1);
            ends[endCount++] = (NativeJump){.at=nativeEmit(native,armB(0)),.base=armB(0)};
            nativeBranchHere(native,skip,armBcond(RangeNE,0));
        }
        for (size_t i = 0; i < endCount; ++i) nativeBranchHere(native,ends[i].at,ends[i].base);
        nativeEmit(native,armMovz(0,1,0));
        nativeBranchHere(native,empty,armCbz(4,0));
        break;
    }
    case NativePartsTake: {
        // x0 = the member's address (its block its own), x1 = case + 1, x2 =
        // the index in that case's block: release that value; the ones after
        // it move down one, and so do their order entries.
        nativeLocalStore(native,0,0);
        nativeLocalStore(native,1,1);
        nativeLocalStore(native,2,2);
        for (size_t t = 0; t < cases; ++t) {
            RangeNode *payload = type->memberTypes[t];
            nativeLocalLoad(native,5,1);
            size_t skip = nativeUnlessPart(native,t);
            nativePartsBlock(native,0);
            nativeAddOffset(native,0,0,24 + 16 * t);
            nativeCallHelper(native,payload,NativeUniqueBlock);
            nativePartsBlock(native,0);
            nativeEmit(native,armLdr(1,0,24 + 16 * t));
            nativeLocalStore(native,1,4);
            nativeEmit(native,armLdr(3,0,32 + 16 * t));
            nativeLocalStore(native,3,5);
            nativeLocalLoad(native,2,2);
            nativePartSlot(native,0,1,2,payload->size);
            nativeLocalStore(native,0,6);
            nativeRelease(native,payload);
            nativeLocalLoad(native,0,6);
            nativeConstant(native,4,payload->size);
            nativeEmit(native,armAdd(1,0,4));
            nativeLocalLoad(native,3,5);
            nativeLocalLoad(native,2,2);
            nativeEmit(native,armSub(2,3,2));
            nativeEmit(native,armSubImm(2,2,1));
            nativeEmit(native,armMul(2,2,4));
            rangeCallImport(&native->machine,"_memmove");
            nativeLocalLoad(native,1,4);
            nativeLocalLoad(native,3,5);
            nativeEmit(native,armSubImm(3,3,1));
            nativePartSlot(native,0,1,3,payload->size);
            nativeEmit(native,armMovz(1,0,0));
            nativeConstant(native,2,payload->size);
            rangeCallImport(&native->machine,"_memset");
            nativePartsBlock(native,0);
            nativeEmit(native,armLdr(3,0,32 + 16 * t));
            nativeEmit(native,armSubImm(3,3,1));
            nativeEmit(native,armStr(3,0,32 + 16 * t));
            ends[endCount++] = (NativeJump){.at=nativeEmit(native,armB(0)),.base=armB(0)};
            nativeBranchHere(native,skip,armBcond(RangeNE,0));
        }
        for (size_t i = 0; i < endCount; ++i) nativeBranchHere(native,ends[i].at,ends[i].base);
        nativeLocalLoad(native,5,1);
        nativePartsShift(native,header,2,RangeHI,-1);
        break;
    }
    case NativePartsWrite: {
        // x0 = the member's address, x1 = the position, x2 = the value's
        // address, x3 = 1 when the value moves in, holding its references.
        nativeLocalStore(native,0,0);
        nativeLocalStore(native,1,1);
        nativeLocalStore(native,2,2);
        nativeLocalStore(native,3,3);
        nativeCallHelper(native,type,NativePartsUnique);
        nativeLocalLoad(native,2,2);
        nativeEmit(native,armLoadSized((size_t)type->variantTag,0,5,2,0));
        nativeEmit(native,armAddImm(5,5,1));
        nativeLocalStore(native,5,4);            /* case + 1 */
        nativePartsBlock(native,0);
        nativeConstant(native,3,header);
        nativeEmit(native,armAdd(3,0,3));
        nativeLocalLoad(native,1,1);
        nativeEmit(native,armLsl(4,1,3));
        nativeEmit(native,armAdd(3,3,4));
        nativeLocalStore(native,3,5);            /* the order entry's address */
        nativeEmit(native,armLdr(4,3,0));
        size_t empty = nativeEmit(native,armCbz(4,0));
        nativeEmit(native,armLsr(6,4,32));
        nativeEmit(native,armCmp(6,5));
        size_t other = nativeEmit(native,armBcond(RangeNE,0));
        // The same type: the value replaces the one in place.
        nativeEmit(native,armUbfx(6,4,32));
        nativeLocalStore(native,6,6);
        for (size_t t = 0; t < cases; ++t) {
            RangeNode *payload = type->memberTypes[t];
            nativeLocalLoad(native,5,4);
            size_t skip = nativeUnlessPart(native,t);
            nativePartsBlock(native,0);
            nativeAddOffset(native,0,0,24 + 16 * t);
            nativeCallHelper(native,payload,NativeUniqueBlock);
            nativePartsBlock(native,0);
            nativeEmit(native,armLdr(1,0,24 + 16 * t));
            nativeLocalLoad(native,6,6);
            nativePartSlot(native,1,1,6,payload->size);
            nativeLocalStore(native,1,7);
            if (nativeSharesSlots(payload)) {
                // Retain the new value first, then release the one it replaces.
                nativeLocalLoad(native,3,3);
                size_t moved = nativeEmit(native,armCbnz(3,0));
                nativeLocalLoad(native,2,2);
                nativeAddOffset(native,2,2,type->memberOffsets[t]);
                nativeRetain(native,2,0,payload);
                nativeBranchHere(native,moved,armCbnz(3,0));
                nativeLocalLoad(native,0,7);
                nativeRelease(native,payload);
            }
            nativeLocalLoad(native,0,7);
            nativeLocalLoad(native,1,2);
            nativeAddOffset(native,1,1,type->memberOffsets[t]);
            nativeCopy(native,0,1,payload->size);
            done[doneCount++] = (NativeJump){.at=nativeEmit(native,armB(0)),.base=armB(0)};
            nativeBranchHere(native,skip,armBcond(RangeNE,0));
        }
        // Another type: its element leaves its case's block, and the position empties.
        nativeBranchHere(native,other,armBcond(RangeNE,0));
        nativeLocalLoad(native,3,5);
        nativeEmit(native,armLdr(4,3,0));
        nativeLocalLoad(native,0,0);
        nativeEmit(native,armLsr(1,4,32));
        nativeEmit(native,armUbfx(2,4,32));
        nativeCallHelper(native,type,NativePartsTake);
        nativeLocalLoad(native,3,5);
        nativeEmit(native,armStr(31,3,0));
        nativeBranchHere(native,empty,armCbz(4,0));
        // Its index among its type: past every element, the end of its
        // case's block; else the elements of its type before it.
        nativePartsBlock(native,0);
        nativeEmit(native,armLdr(7,0,16));
        nativeLocalLoad(native,1,1);
        nativeLocalLoad(native,5,4);
        nativeEmit(native,armCmp(1,7));
        size_t inside = nativeEmit(native,armBcond(RangeLO,0));
        nativeEmit(native,armLsl(9,5,4));
        nativeEmit(native,armAdd(9,0,9));
        nativeEmit(native,armLdr(8,9,16));       /* count of case + 1 - 1, at 32 + 16 * case */
        nativeEmit(native,armMovz(10,1,0));
        size_t counted = nativeEmit(native,armB(0));
        nativeBranchHere(native,inside,armBcond(RangeLO,0));
        nativeConstant(native,13,header);
        nativeEmit(native,armAdd(13,0,13));
        nativeEmit(native,armMovz(14,0,0));
        nativeEmit(native,armMovz(8,0,0));
        size_t top = native->machine.size;
        nativeEmit(native,armCmp(14,1));
        size_t scanned = nativeEmit(native,armBcond(RangeHS,0));
        nativeEmit(native,armLsl(9,14,3));
        nativeEmit(native,armAdd(9,13,9));
        nativeEmit(native,armLdr(4,9,0));
        nativeEmit(native,armLsr(6,4,32));
        nativeEmit(native,armCmp(6,5));
        nativeEmit(native,armBcond(RangeNE,2));
        nativeEmit(native,armAddImm(8,8,1));
        nativeEmit(native,armAddImm(14,14,1));
        nativeEmit(native,armB(-(int32_t)((native->machine.size - top) / 4)));
        nativeBranchHere(native,scanned,armBcond(RangeHS,0));
        nativeEmit(native,armMovz(10,0,0));
        nativeBranchHere(native,counted,armB(0));
        nativeLocalStore(native,8,6);            /* the index */
        nativeLocalStore(native,10,8);           /* appended */
        for (size_t t = 0; t < cases; ++t) {
            RangeNode *payload = type->memberTypes[t];
            nativeLocalLoad(native,5,4);
            size_t skip = nativeUnlessPart(native,t);
            nativePartsBlock(native,0);
            nativeAddOffset(native,0,0,24 + 16 * t);
            nativeCallHelper(native,payload,NativeUniqueBlock);
            // Room for one more: double the slots, starting at four.
            nativePartsBlock(native,0);
            nativeEmit(native,armLdr(1,0,24 + 16 * t));
            nativeEmit(native,armLdr(3,0,32 + 16 * t));
            nativeEmit(native,armMovz(2,0,0));
            nativeEmit(native,armCbz(1,2));
            nativeEmit(native,armLdr(2,1,8));
            nativeEmit(native,armCmp(3,2));
            size_t roomy = nativeEmit(native,armBcond(RangeLO,0));
            nativeLocalStore(native,2,9);
            nativeEmit(native,armAdd(4,2,2));
            nativeEmit(native,armCmpImm(4,4));
            nativeEmit(native,armBcond(RangeHS,2));
            nativeEmit(native,armMovz(4,4,0));
            nativeLocalStore(native,4,10);
            nativeEmit(native,armMov(0,1));
            nativeConstant(native,9,payload->size);
            nativeEmit(native,armMul(1,4,9));
            nativeEmit(native,armAddImm(1,1,16));
            rangeCallImport(&native->machine,"_realloc");
            nativeTrap(native,armCbz(0,0),declaration,"could not allocate @many storage");
            nativeEmit(native,armMovz(9,1,0));
            nativeEmit(native,armStr(9,0,0));
            nativeLocalLoad(native,4,10);
            nativeEmit(native,armStr(4,0,8));
            nativePartsBlock(native,1);
            nativeEmit(native,armStr(0,1,24 + 16 * t));
            nativeLocalLoad(native,2,9);
            nativeLocalLoad(native,4,10);
            nativeEmit(native,armSub(5,4,2));
            nativeConstant(native,9,payload->size);
            nativeEmit(native,armMul(5,5,9));
            nativeEmit(native,armMul(2,2,9));
            nativeEmit(native,armAdd(0,0,2));
            nativeEmit(native,armAddImm(0,0,16));
            nativeEmit(native,armMovz(1,0,0));
            nativeEmit(native,armMov(2,5));
            rangeCallImport(&native->machine,"_memset");
            nativeBranchHere(native,roomy,armBcond(RangeLO,0));
            // Make room at the index: memmove(slot + 1, slot, (count - index) * size).
            nativePartsBlock(native,0);
            nativeEmit(native,armLdr(1,0,24 + 16 * t));
            nativeEmit(native,armLdr(3,0,32 + 16 * t));
            nativeLocalLoad(native,6,6);
            nativePartSlot(native,1,1,6,payload->size);
            nativeLocalStore(native,1,7);
            nativeConstant(native,9,payload->size);
            nativeEmit(native,armAdd(0,1,9));
            nativeEmit(native,armSub(2,3,6));
            nativeEmit(native,armMul(2,2,9));
            rangeCallImport(&native->machine,"_memmove");
            // The value goes in, holding its own references unless it moves in.
            nativeLocalLoad(native,0,7);
            nativeLocalLoad(native,1,2);
            nativeAddOffset(native,1,1,type->memberOffsets[t]);
            nativeCopy(native,0,1,payload->size);
            if (nativeSharesSlots(payload)) {
                nativeLocalLoad(native,3,3);
                size_t moved = nativeEmit(native,armCbnz(3,0));
                nativeLocalLoad(native,0,7);
                nativeRetain(native,0,0,payload);
                nativeBranchHere(native,moved,armCbnz(3,0));
            }
            nativePartsBlock(native,0);
            nativeEmit(native,armLdr(3,0,32 + 16 * t));
            nativeEmit(native,armAddImm(3,3,1));
            nativeEmit(native,armStr(3,0,32 + 16 * t));
            ends[endCount++] = (NativeJump){.at=nativeEmit(native,armB(0)),.base=armB(0)};
            nativeBranchHere(native,skip,armBcond(RangeNE,0));
        }
        for (size_t i = 0; i < endCount; ++i) nativeBranchHere(native,ends[i].at,ends[i].base);
        // Inserted before others of its type, they move up one.
        nativeLocalLoad(native,9,8);
        size_t appended = nativeEmit(native,armCbnz(9,0));
        nativeLocalLoad(native,5,4);
        nativePartsShift(native,header,6,RangeHS,1);
        nativeBranchHere(native,appended,armCbnz(9,0));
        // The entry, and live past it.
        nativeLocalLoad(native,5,4);
        nativeEmit(native,armLsl(4,5,32));
        nativeLocalLoad(native,6,6);
        nativeEmit(native,armAdd(4,4,6));
        nativeLocalLoad(native,3,5);
        nativeEmit(native,armStr(4,3,0));
        nativePartsBlock(native,0);
        nativeEmit(native,armLdr(7,0,16));
        nativeLocalLoad(native,1,1);
        nativeEmit(native,armCmp(1,7));
        size_t within = nativeEmit(native,armBcond(RangeLO,0));
        nativeEmit(native,armAddImm(1,1,1));
        nativeEmit(native,armStr(1,0,16));
        nativeBranchHere(native,within,armBcond(RangeLO,0));
        for (size_t i = 0; i < doneCount; ++i) nativeBranchHere(native,done[i].at,done[i].base);
        break;
    }
    }
}

/* Trap unless the position at [sp] is below the slot count of the receiver
 * at [sp + depth]. */
static void nativePartsPosition(Native *native, NativeSlots *slots, uint32_t depth, RangeNode *at)
{
    nativeEmit(native,armLdr(3,31,0));
    nativeLoadBlock(native,slots,depth,1);
    nativeSlotCheck(native,slots,at);
}

/* resize, read and write on partitioned storage, the receiver's
 * address pushed. */
static RangeNode *nativePartsCall(Native *native, RangeNode *call, RangeBuiltin which, NativeSlots *slots)
{
    RangeNode *element = slots->element;
    native->resultTemp = -1;
    if (which == BuiltinResize) {
        if (!nativeExpression(native,call->items[0]->a)) return NULL;
        nativeEmit(native,armCmpImm(0,0));
        nativeTrap(native,armBcond(RangeLT,0),call,"resize to a negative slot count");
        nativeEmit(native,armMov(1,0));
        nativeEmit(native,armLdr(0,31,0));
        nativeAddOffset(native,0,0,slots->offset);
        nativeCallHelper(native,element,NativePartsResize);
        nativeEmit(native,armAddImm(31,31,16));
        native->resultTemp = -1;
        return NULL;
    }
    if (which == BuiltinWrite) {
        RangeNode *at = call->items[0]->a, *value = call->items[1]->a;
        if (!at || !value || !nativeExpression(native,value)) return NULL;
        int moved = nativeTakeTemp(native);
        nativeEmit(native,armPush(0));            /* the value */
        if (!nativeExpression(native,at)) return NULL;
        nativeEmit(native,armPush(0));            /* the position */
        nativePartsPosition(native,slots,32,call);
        nativeEmit(native,armPop(1));
        nativeEmit(native,armPop(2));
        nativeEmit(native,armLdr(0,31,0));
        nativeAddOffset(native,0,0,slots->offset);
        nativeConstant(native,3,(uint64_t)moved);
        nativeCallHelper(native,element,NativePartsWrite);
        nativeEmit(native,armAddImm(31,31,16));
        native->resultTemp = -1;
        return NULL;
    }
    if (!nativeExpression(native,call->items[0]->a)) return NULL;
    nativeEmit(native,armPush(0));                /* the position */
    nativePartsPosition(native,slots,16,call);
    int32_t copy = nativeReserve(native,element->size,element->alignment);
    nativeEmit(native,armPop(1));
    nativeEmit(native,armLdr(0,31,0));
    nativeAddOffset(native,0,0,slots->offset);
    nativeEmit(native,armLdr(0,0,0));
    nativeFrameAddress(native,2,copy);
    nativeCallHelper(native,element,NativePartsRead);
    nativeTrap(native,armCbz(0,0),call,"this position of the @many storage holds no element");
    nativeEmit(native,armAddImm(31,31,16));      /* drop the receiver */
    nativeTrackTemp(native,copy,element);
    nativeFrameAddress(native,0,copy);
    return element;
}

static RangeNode *nativeSlotCall(Native *native, RangeNode *call, RangeBuiltin which, RangeNode *self)
{
    NativeSlots slots;
    RangeNode *element;
    // The receiver address is pushed; arguments follow in parameter order.
    if (!nativeSlotsOf(native,self,call,&slots)) return NULL;
    element = slots.element;
    if (nativePartitioned(element)) return nativePartsCall(native,call,which,&slots);
    size_t size = element->size;
    if (which == BuiltinRead) {
        if (!nativeExpression(native,call->items[0]->a)) return NULL;
        nativeEmit(native,armMov(3,0));
        nativeLoadBlock(native,&slots,0,1);
        nativeSlotAddress(native,&slots,call);
        nativeEmit(native,armAddImm(31,31,16)); /* drop the receiver */
        if (element->scalarBits) { nativeLoadScalar(native,0,0,0,element); native->resultTemp = -1; return element; }
        // The element stays in the block, so the copy holds its own references.
        int32_t copy = nativeReserve(native,size ? size : 1,element->alignment);
        nativeFrameAddress(native,1,copy);
        nativeCopyValue(native,1,0,element,1);
        nativeTrackTemp(native,copy,element);
        nativeFrameAddress(native,0,copy);
        return element;
    }
    if (which == BuiltinWrite) {
        RangeNode *at = call->items[0]->a, *value = call->items[1]->a;
        // Evaluate first: a copy made while evaluating must not see the write.
        if (!at || !value || !nativeExpression(native,value)) return NULL;
        int moved = nativeTakeTemp(native);
        nativeEmit(native,armPush(0));
        if (!nativeExpression(native,at)) return NULL;
        nativeEmit(native,armPush(0));
        nativeUnique(native,&slots,32,call);   /* receiver below value and index */
        nativeEmit(native,armPop(3));           /* index */
        nativeLoadBlock(native,&slots,16,1);
        nativeSlotAddress(native,&slots,call);
        nativeEmit(native,armPop(1));           /* the value */
        nativeEmit(native,armAddImm(31,31,16)); /* drop the receiver */
        native->resultTemp = -1;
        if (element->scalarBits) { nativeStoreScalar(native,1,0,0,element); return NULL; }
        if (!nativeSharesSlots(element)) { nativeCopy(native,0,1,size); return NULL; }
        // Retain the new element first, then release the one it replaces.
        nativeEmit(native,armPush(0));          /* slot: [sp + 16] */
        nativeEmit(native,armPush(1));          /* value: [sp] */
        if (!moved) { nativeEmit(native,armLdr(1,31,0)); nativeRetain(native,1,0,element); }
        nativeEmit(native,armLdr(0,31,16));
        nativeRelease(native,element);
        nativeEmit(native,armPop(1));
        nativeEmit(native,armPop(0));
        nativeCopy(native,0,1,size);
        return NULL;
    }
    // resize(to: n): count checks, a block of its own, then realloc(block, 16 + n * size).
    if (!nativeExpression(native,call->items[0]->a)) return NULL;
    nativeEmit(native,armCmpImm(0,0));
    nativeTrap(native,armBcond(RangeLT,0),call,"resize to a negative slot count");
    nativeConstant(native,4,size);
    nativeEmit(native,armUmulh(5,0,4));
    nativeTrap(native,armCbnz(5,0),call,"resize exceeds addressable memory");
    nativeEmit(native,armPush(0));           /* n */
    nativeUnique(native,&slots,16,call);
    if (nativeSharesSlots(element)) {
        // Elements past the new count end: release slots n ..< old count.
        nativeEmit(native,armLdr(0,31,0));
        nativeEmit(native,armPush(0));       /* index, from n: [sp]; n: [sp + 16] */
        size_t top = native->machine.size;
        nativeEmit(native,armLdr(3,31,0));
        nativeLoadBlock(native,&slots,32,0);   /* receiver below index and n */
        nativeEmit(native,armCmp(3,2));
        size_t done = nativeEmit(native,armBcond(RangeHS,0));
        nativeConstant(native,4,size);
        nativeEmit(native,armMul(4,3,4));
        nativeEmit(native,armAddImm(0,1,16));
        nativeEmit(native,armAdd(0,0,4));
        nativeRelease(native,element);
        nativeEmit(native,armLdr(3,31,0));
        nativeEmit(native,armAddImm(3,3,1));
        nativeEmit(native,armStr(3,31,0));
        nativeEmit(native,armB(-(int32_t)((native->machine.size - top) / 4)));
        nativeBranchHere(native,done,armBcond(RangeHS,0));
        nativeEmit(native,armAddImm(31,31,16));
    }
    nativeEmit(native,armPop(0));
    nativeConstant(native,4,size);
    nativeEmit(native,armMul(5,0,4));        /* x5 = n * size */
    nativeEmit(native,armAddImm(5,5,16));    /* plus the header */
    nativeLoadBlock(native,&slots,0,0);        /* x1 = old block, x2 = old count */
    nativeEmit(native,armPush(0));           /* n */
    nativeEmit(native,armPush(2));           /* old count */
    nativeEmit(native,armMov(0,1));
    nativeEmit(native,armMov(1,5));
    rangeCallImport(&native->machine,"_realloc");
    nativeTrap(native,armCbz(0,0),call,"resize could not allocate @many storage");
    nativeEmit(native,armPop(2));            /* old count */
    nativeEmit(native,armPop(3));            /* n */
    nativeEmit(native,armMovz(9,1,0));
    nativeEmit(native,armStr(9,0,0));        /* a block of its own: one reference */
    nativeEmit(native,armStr(3,0,8));        /* the block records its count */
    nativeEmit(native,armLdr(1,31,0));       /* receiver */
    nativeAddOffset(native,1,1,slots.offset);
    nativeEmit(native,armStr(0,1,0));        /* the member holds the block */
    // Zero the slots beyond the old count: memset(block + 16 + old * size, 0, (n - old) * size).
    nativeEmit(native,armCmp(3,2));
    size_t skip = nativeEmit(native,armBcond(RangeLS,0));
    nativeConstant(native,4,size);
    nativeEmit(native,armSub(5,3,2));
    nativeEmit(native,armMul(5,5,4));        /* bytes */
    nativeEmit(native,armMul(4,2,4));
    nativeEmit(native,armAddImm(0,0,16));
    nativeEmit(native,armAdd(0,0,4));        /* first new slot */
    nativeEmit(native,armMovz(1,0,0));
    nativeEmit(native,armMov(2,5));
    rangeCallImport(&native->machine,"_memset");
    rangePatch(&native->machine,skip,armBcond(RangeLS,(int32_t)((native->machine.size - skip) / 4)));
    nativeEmit(native,armAddImm(31,31,16)); /* drop the receiver */
    native->resultTemp = -1;
    return NULL;
}

static NativeInstance *nativeInstance(Native *, RangeNode *, RangeNode *, RangeNode *, uint64_t);

/* x0 holds the address of text as C keeps it, ended by a zero byte: its
 * bytes are copied into a block a new value of `type` owns. The value's
 * frame offset. */
static int32_t nativeTextFromC(Native *native, RangeNode *at, RangeNode *type)
{
    nativeEmit(native,armPush(0));            /* C's text: [sp] */
    rangeCallImport(&native->machine,"_strlen");
    nativeEmit(native,armPush(0));            /* the count: [sp]; C's text: [sp + 16] */
    nativeEmit(native,armAddImm(0,0,16));
    rangeCallImport(&native->machine,"_malloc");
    nativeTrap(native,armCbz(0,0),at,"could not allocate storage for text");
    nativeEmit(native,armMovz(9,1,0));
    nativeEmit(native,armStr(9,0,0));         /* one reference */
    nativeEmit(native,armLdr(2,31,0));
    nativeEmit(native,armStr(2,0,8));         /* the count */
    nativeEmit(native,armPush(0));            /* the block: [sp]; the count: [sp + 16]; C's text: [sp + 32] */
    nativeEmit(native,armAddImm(0,0,16));
    nativeEmit(native,armLdr(1,31,32));
    rangeCallImport(&native->machine,"_memcpy");
    nativeEmit(native,armPop(0));             /* the block */
    nativeEmit(native,armAddImm(31,31,32));
    int32_t value = nativeReserve(native,type->size,type->alignment);
    nativeFrameAddress(native,1,value);
    nativeEmit(native,armAddImm(2,0,16));
    nativeEmit(native,armStr(2,1,0));
    nativeEmit(native,armLdr(2,0,8));
    nativeEmit(native,armStr(2,1,8));
    nativeEmit(native,armStr(0,1,16));
    nativeTrackTemp(native,value,type);
    return value;
}

/* What the program was started with, as the system holds it: how many
 * words, and one of them as text of its own. */
static RangeNode *nativeStartWord(Native *native, RangeNode *call, RangeNode *target)
{
    RangeNode *output = found(native->key,target)->type;
    if (isBuiltin(target,BuiltinArgumentCount)) {
        rangeCallImport(&native->machine,"__NSGetArgc");
        nativeEmit(native,armLoadSized(4,1,0,0,0));
        native->resultTemp = -1;
        return output;
    }
    if (!output || nativeKind(native,output,call) != NativeAggregate || !bytesType(output)) {
        nativeMissing(native,call,"'argument' gives text: a construct that holds bytes");
        return NULL;
    }
    if (!nativeExpression(native,call->items[0]->a)) return NULL;
    nativeEmit(native,armPush(0));            /* the position: [sp] */
    rangeCallImport(&native->machine,"__NSGetArgc");
    nativeEmit(native,armLoadSized(4,1,1,0,0));
    nativeEmit(native,armLdr(0,31,0));
    nativeEmit(native,armCmp(0,1));
    nativeTrap(native,armBcond(RangeHS,0),call,"argument position is outside the arguments");
    rangeCallImport(&native->machine,"__NSGetArgv");
    nativeEmit(native,armLdr(0,0,0));
    nativeEmit(native,armPop(1));
    nativeEmit(native,armLsl(1,1,3));
    nativeEmit(native,armAdd(0,0,1));
    nativeEmit(native,armLdr(0,0,0));
    int32_t value = nativeTextFromC(native,call,output);
    native->resultTemp = -1;
    nativeFrameAddress(native,0,value);
    return output;
}

/* What an @extern declaration says in its arguments: `symbol`, the name C
 * knows it by when that differs from the declaration's, as for the several
 * shapes of objc_msgSend; `library`, the path of the library that provides
 * it, when that is not libSystem. Each is text written as a literal. */
static const char *nativeExternText(RangeNode *target, const char *label)
{
    RangeNode *attributes = target->c;
    for (size_t i = 0; attributes && i < attributes->itemCount; ++i) {
        RangeNode *attribute = attributes->items[i];
        if (!attribute->name || strcmp(attribute->name,"extern")) continue;
        for (size_t k = 0; k < attribute->itemCount; ++k) {
            RangeNode *argument = attribute->items[k];
            RangeNode *text = argument->a;
            if (!argument->name || strcmp(argument->name,label) || !text || text->kind != RangeNodeString
                || text->itemCount != 1 || !(text->items[0]->flags & RangeFlagLiteral)) continue;
            return text->items[0]->name;
        }
    }
    return NULL;
}

/* How C passes a value of `type`, by the Arm64 procedure call standard: an
 * integer in one x register, a float in one v register, a construct of up
 * to four floats of one width in that many v registers (a homogeneous
 * floating-point aggregate), and any other construct of up to 16 bytes as
 * its bytes in one or two x registers. A construct passes when every stored
 * member is a `let` holding a scalar. */
typedef struct {
    int floats, wide, count;
    size_t offsets[4], sizes[4];
} NativeCShape;

static int nativeCShape(RangeNode *type, NativeCShape *shape)
{
    memset(shape,0,sizeof(*shape));
    if (!type || type->kind != RangeNodeSpecialization) return 0;
    if (type->scalarBits) {
        shape->floats = type->scalarFloat; shape->wide = type->scalarBits == 64; shape->count = 1;
        shape->sizes[0] = 8;
        return 1;
    }
    if (bytesType(type) || type->variantTag || !type->memberOffsets || !type->memberTypes) return 0;
    RangeNode *declaration = type->resolvedDeclaration;
    size_t members = 0;
    int floats = 1, bits = 0;
    for (size_t i = 0; i < declaration->itemCount; ++i) {
        if (type->memberOffsets[i] == SIZE_MAX) continue;
        RangeNode *item = declaration->items[i], *member = type->memberTypes[i];
        if (item->kind != RangeNodeLet || (item->flags & RangeFlagMany) || !member || !member->scalarBits) return 0;
        if (!member->scalarFloat || (bits && bits != member->scalarBits)) floats = 0;
        bits = member->scalarBits;
        if (members < 4) { shape->offsets[members] = type->memberOffsets[i]; shape->sizes[members] = member->size; }
        members += 1;
    }
    if (!members) return 0;
    if (floats && members <= 4) {
        shape->floats = 1; shape->wide = bits == 64; shape->count = (int)members;
        return 1;
    }
    if (type->size > 16) return 0;
    shape->count = type->size > 8 ? 2 : 1;
    shape->offsets[0] = 0; shape->offsets[1] = 8; shape->sizes[0] = shape->sizes[1] = 8;
    return 1;
}

/* A construct C reads in place: its stored members are `let`s holding
 * scalars, or constructs like it in turn, such as a Quad holding a Color,
 * laid out inside it with no storage of their own. */
static int nativePlainConstruct(RangeNode *element)
{
    if (!element || element->kind != RangeNodeSpecialization || bytesType(element) || element->variantTag
        || !element->memberOffsets || nativeSharesSlots(element)) return 0;
    RangeNode *inner = element->resolvedDeclaration;
    for (size_t i = 0; i < inner->itemCount; ++i) {
        if (element->memberOffsets[i] == SIZE_MAX) continue;
        RangeNode *member = element->memberTypes[i];
        if (inner->items[i]->kind != RangeNodeLet || !member) return 0;
        if (!member->scalarBits && !nativePlainConstruct(member)) return 0;
    }
    return 1;
}

/* A collection C reads in place: a construct whose one @many member holds
 * plain elements, scalars or constructs of scalars with no storage of their
 * own, so its slots are laid out as a C array of them. C gets the address
 * of the first slot, or NULL while there are none; `*offset` is where the
 * construct keeps its block. C reads the elements during the call only. */
static int nativePlainSlots(Native *native, RangeNode *type, size_t *offset)
{
    if (!type || type->kind != RangeNodeSpecialization || type->scalarBits || bytesType(type)
        || type->variantTag || !type->memberOffsets) return 0;
    RangeNode *declaration = type->resolvedDeclaration, *member = NULL;
    size_t index = SIZE_MAX, found = 0;
    for (size_t i = 0; i < declaration->itemCount; ++i)
        if (rangeNodeDeclaresValue(declaration->items[i]->kind) && (declaration->items[i]->flags & RangeFlagMany)) {
            member = declaration->items[i]; index = i; ++found;
        }
    if (found != 1 || type->memberOffsets[index] == SIZE_MAX) return 0;
    RangeNode *element = manyElement(native->typer,type,member);
    if (!element || element->kind != RangeNodeSpecialization || !layoutOf(native->typer,element,member)) return 0;
    if (!element->scalarBits && !nativePlainConstruct(element)) return 0;
    *offset = type->memberOffsets[index];
    return 1;
}

/* A call of a function another language provides, by its name or the
 * symbol its @extern names, as C calls it: integers in x0-x7, floats in
 * v0-v7, and a construct of scalars as nativeCShape lays it out; the result
 * comes back the same way, an integer read at the width its type has. Text
 * goes as C reads it, the address of a copy of its bytes ended by a zero
 * byte, freed after the call; text that comes back, an address C keeps, is
 * copied up to its zero byte into a value of its own. The linker finds the
 * function; a program written without one finds it when it starts, in
 * libSystem or the library the @extern names. */
static RangeNode *nativeExternCall(Native *native, RangeNode *call, RangeNode *target)
{
    RangeNode *key = native->key;
    if (target->typeName || call->itemCount > 8) {
        nativeMissing(native,call,"a call of '%s', which another language provides, takes up to 8 values and no receiver",target->name);
        return NULL;
    }
    int32_t copies[8];
    size_t copied = 0;
    RangeNode *types[8];
    int integers = 0, floats = 0;
    for (size_t i = 0; i < call->itemCount; ++i) {
        RangeNode *type = nativeExpression(native,call->items[i]->a);
        if (!type) return NULL;
        types[i] = type;
        NativeCShape shape;
        size_t slots;
        if (nativePlainSlots(native,type,&slots)) {
            // x0 holds the collection's address: C gets its first slot's, past the block's header.
            nativeAddOffset(native,0,0,slots);
            nativeEmit(native,armLdr(0,0,0));
            nativeEmit(native,armCbz(0,2));
            nativeEmit(native,armAddImm(0,0,16));
            integers += 1;
        } else if (bytesType(type)) {
            // x0 holds the text's address: its bytes and a zero byte, in a block of their own.
            nativeEmit(native,armPush(0));            /* the text: [sp] */
            nativeEmit(native,armLdr(0,0,8));
            nativeEmit(native,armAddImm(0,0,1));
            rangeCallImport(&native->machine,"_malloc");
            nativeTrap(native,armCbz(0,0),call->items[i],"could not allocate the text passed to '%s'",target->name);
            nativeEmit(native,armLdr(1,31,0));
            nativeEmit(native,armLdr(2,1,8));
            nativeEmit(native,armLdr(1,1,0));
            rangeCallImport(&native->machine,"_memcpy"); /* x0 = the copy */
            nativeEmit(native,armPop(1));
            nativeEmit(native,armLdr(2,1,8));
            nativeEmit(native,armAdd(3,0,2));
            nativeEmit(native,armMovz(9,0,0));
            nativeEmit(native,armStoreSized(1,9,3,0));
            copies[copied] = nativeReserve(native,8,8);
            nativeStore(native,0,copies[copied++]);
            integers += 1;
        } else if (!nativeCShape(type,&shape)) {
            char name[160]; describeType(name,sizeof(name),type);
            nativeMissing(native,call->items[i],"'%s', which another language provides, takes integers, floats, text, "
                          "constructs of scalars that C passes in registers, and collections of plain elements so far; this is %s",target->name,name);
            return NULL;
        } else if (shape.floats) floats += shape.count;
        else integers += shape.count;
        nativeEmit(native,armPush(0));
    }
    if (integers > 8 || floats > 8) {
        nativeMissing(native,call,"a call of '%s' needs more than 8 integer or 8 float registers; C would pass the rest on the stack, "
                      "which is not implemented",target->name);
        return NULL;
    }
    // Each value pushed is at [sp + 16 * (later values)]; each goes to the next registers of its kind.
    int x = 0, v = 0;
    for (size_t i = 0; i < call->itemCount; ++i) {
        uint32_t at = 16 * (uint32_t)(call->itemCount - 1 - i);
        NativeCShape shape;
        size_t slots;
        if (bytesType(types[i]) || nativePlainSlots(native,types[i],&slots) || (nativeCShape(types[i],&shape) && types[i]->scalarBits && !shape.floats)) {
            nativeEmit(native,armLdr(x++,31,at));
        } else if (types[i]->scalarBits) {
            nativeEmit(native,armLdr(9,31,at));
            nativeEmit(native,armFmovToFloat(shape.wide,v++,9));
        } else {
            nativeEmit(native,armLdr(9,31,at));       /* the construct's address */
            for (int k = 0; k < shape.count; ++k) {
                if (!shape.floats) { nativeEmit(native,armLdr(x++,9,(uint32_t)shape.offsets[k])); continue; }
                nativeEmit(native,armLoadSized(shape.sizes[k],0,10,9,(uint32_t)shape.offsets[k]));
                nativeEmit(native,armFmovToFloat(shape.wide,v++,10));
            }
        }
    }
    if (call->itemCount) nativeEmit(native,armAddImm(31,31,16 * (uint32_t)call->itemCount));
    const char *name = nativeExternText(target,"symbol");
    if (!name) name = target->name;
    size_t length = strlen(name);
    char *symbol = rangeArenaAllocate(native->report->arena,length + 2);
    symbol[0] = '_';
    memcpy(symbol + 1,name,length + 1);
    rangeCallImportFrom(&native->machine,symbol,nativeExternText(target,"library"));
    native->resultTemp = -1;
    RangeNode *output = found(key,target)->type;
    int kind = output ? nativeKind(native,output,call) : NativeNone;
    int32_t value = 0;
    NativeCShape shape = {0};
    if (kind != NativeNone && bytesType(output)) {
        nativeTrap(native,armCbz(0,0),call,"'%s' gave no text",target->name);
        value = nativeTextFromC(native,call,output);
    } else if (kind != NativeNone && !nativeCShape(output,&shape)) {
        char name[160]; describeType(name,sizeof(name),output);
        nativeMissing(native,call,"'%s', which another language provides, gives an integer, a float, text or a construct of "
                      "scalars that C returns in registers so far; this is %s",target->name,name);
        return NULL;
    } else if (kind == NativeScalar && shape.floats) {
        nativeFloatCheck(native,call,target->name,output,0);
        nativeEmit(native,armFmovFromFloat(shape.wide,0,0));
    } else if (kind == NativeAggregate) {
        // The registers C gave back are the construct's members, stored into a value of its own.
        value = nativeReserve(native,output->size ? (output->size + 7) / 8 * 8 : 8,output->alignment);
        nativeFrameAddress(native,9,value);
        for (int k = 0; k < shape.count; ++k) {
            if (!shape.floats) { nativeEmit(native,armStr(k,9,(uint32_t)shape.offsets[k])); continue; }
            nativeEmit(native,armFmovFromFloat(shape.wide,10,k));
            nativeEmit(native,armStoreSized(shape.sizes[k],10,9,(uint32_t)shape.offsets[k]));
        }
        // Each float among them, also one that came beside an integer in an x register.
        for (size_t i = 0; i < output->resolvedDeclaration->itemCount; ++i) {
            RangeNode *member = output->memberOffsets[i] == SIZE_MAX ? NULL : output->memberTypes[i];
            if (!member || !member->scalarFloat) continue;
            nativeEmit(native,armLoadSized(member->size,0,10,9,(uint32_t)output->memberOffsets[i]));
            nativeEmit(native,armFmovToFloat(member->scalarBits == 64,0,10));
            nativeFloatCheck(native,call,target->name,member,0);
        }
        nativeTrackTemp(native,value,output);
    }
    // The copies C read are freed once what it gave is taken: it may have given one back.
    if (copied) {
        nativeEmit(native,armPush(0));
        for (size_t i = 0; i < copied; ++i) { nativeLoad(native,0,copies[i]); rangeCallImport(&native->machine,"_free"); }
        nativeEmit(native,armPop(0));
    }
    if (value) { nativeFrameAddress(native,0,value); return output; }
    if (kind == NativeNone) return output;
    if (output->size < 8 && !shape.floats) {
        // C leaves the bits above a narrower result unset: read it at its width.
        int32_t slot = nativeReserve(native,8,8);
        nativeStore(native,0,slot);
        nativeFrameAddress(native,1,slot);
        nativeLoadScalar(native,0,1,0,output);
    }
    return output;
}

static void nativeCallFunction(Native *native, RangeNode *function, RangeNode *key, RangeNode *self, uint64_t shape)
{
    if (native->liveEntry && function == native->liveEntry) {
        rangeCallImport(&native->machine,"_rangeLiveDispatch");
        return;
    }
    NativeCall site = {.at=nativeEmit(native,armBl(0)),.function=function,.key=key,.self=self,.shape=shape};
    NATIVE_PUSH(native->calls,native->callCount,native->callCapacity,site);
    nativeInstance(native,function,key,self,shape);
}

/* x0 = 1 when the values in x0 and x1 (scalars, or aggregates' addresses) are
 * equal. A type's equality function is called as x0.=(other: x1); any other
 * type is compared structurally: scalars directly, other values through a
 * subroutine emitted once per type a program compares. Typing checked that
 * every type compared here compares. */
static void nativeEquals(Native *native, RangeNode *type)
{
    RangeNode *function = equalityFunction(type);
    if (function) {
        // The receiver is an address: a scalar is passed through the stack.
        if (type->scalarBits) { nativeEmit(native,armPush(0)); nativeEmit(native,armAddImm(0,31,0)); }
        nativeCallFunction(native,function,keyOf(function->owner,type),type,0);
        if (type->scalarBits) nativeEmit(native,armAddImm(31,31,16));
        native->resultTemp = -1;
    } else if (type->scalarBits) {
        // A float compares by value: -0.0 and 0.0 are equal.
        if (type->scalarFloat) { nativeFloatOperands(native,type); nativeEmit(native,armFcmp(type->scalarBits == 64,0,1)); }
        else nativeEmit(native,armCmp(0,1));
        nativeEmit(native,armCset(0,RangeEQ));
    } else nativeCallHelper(native,type,NativeEqual);
}

/* One member or payload field of a structural comparison: x0 and x1 hold the
 * two fields' addresses. A scalar compared structurally compares inline;
 * anything else goes through its own type's `=`. */
static void nativeEqualField(Native *native, RangeNode *fieldType, NativeJump **fails, size_t *failCount, size_t *failCapacity)
{
    if (fieldType->scalarBits) {
        nativeLoadScalar(native,0,0,0,fieldType);
        nativeLoadScalar(native,1,1,0,fieldType);
        if (!equalityFunction(fieldType)) {
            if (fieldType->scalarFloat) { nativeFloatOperands(native,fieldType); nativeEmit(native,armFcmp(fieldType->scalarBits == 64,0,1)); }
            else nativeEmit(native,armCmp(0,1));
            NativeJump jump = {.at=nativeEmit(native,armBcond(RangeNE,0)),.base=armBcond(RangeNE,0)};
            NATIVE_PUSH(*fails,*failCount,*failCapacity,jump);
            return;
        }
    }
    nativeEquals(native,fieldType);
    NativeJump jump = {.at=nativeEmit(native,armCbz(0,0)),.base=armCbz(0,0)};
    NATIVE_PUSH(*fails,*failCount,*failCapacity,jump);
}

/* x0 = 1 when the values at x0 and x1 are equal: the structural comparison a
 * builtin function '=' stands for. Bytes compare their counts, then their
 * bytes through libSystem memcmp. A union compares its tags, then the fields
 * of its case; a construct compares every stored member in order. */
static void nativeEqualBody(Native *native, RangeNode *type)
{
    nativeEmit(native,armSubImm(31,31,16));
    nativeStore(native,0,-8);
    nativeStore(native,1,-16);
    NativeJump *fails = NULL;
    size_t failCount = 0, failCapacity = 0;
    if (bytesType(type)) {
        nativeEmit(native,armLdr(2,0,8));
        nativeEmit(native,armLdr(3,1,8));
        nativeEmit(native,armCmp(2,3));
        NativeJump differ = {.at=nativeEmit(native,armBcond(RangeNE,0)),.base=armBcond(RangeNE,0)};
        NATIVE_PUSH(fails,failCount,failCapacity,differ);
        nativeEmit(native,armLdr(0,0,0));
        nativeEmit(native,armLdr(1,1,0));
        rangeCallImport(&native->machine,"_memcmp");
        nativeEmit(native,0x7100001Fu);           /* cmp w0, #0: memcmp returns an int */
        nativeEmit(native,armCset(0,RangeEQ));
        size_t end = nativeEmit(native,armB(0));
        for (size_t i = 0; i < failCount; ++i) nativeBranchHere(native,fails[i].at,fails[i].base);
        nativeEmit(native,armMovz(0,0,0));
        nativeBranchHere(native,end,armB(0));
        free(fails);
        return;
    }
    RangeNode *declaration = type->resolvedDeclaration;
    NativeJump *equal = NULL;
    size_t equalCount = 0, equalCapacity = 0;
    if (!type->variantTag) {
        for (size_t i = 0; i < declaration->itemCount; ++i) {
            if (!type->memberOffsets || type->memberOffsets[i] == SIZE_MAX) continue;
            if (declaration->items[i]->kind == RangeNodeDerived) continue; /* a kept result is not part of the value */
            if (declaration->items[i]->flags & RangeFlagMany) { nativeMissing(native,declaration->items[i],"'=' cannot compare @many storage"); continue; }
            for (int side = 0; side < 2; ++side) {
                nativeLoad(native,side,side ? -16 : -8);
                nativeAddOffset(native,side,side,type->memberOffsets[i]);
            }
            nativeEqualField(native,type->memberTypes[i],&fails,&failCount,&failCapacity);
        }
    } else {
        size_t tag = (size_t)type->variantTag;
        nativeEmit(native,armLoadSized(tag,0,9,0,0));
        nativeEmit(native,armLoadSized(tag,0,10,1,0));
        nativeEmit(native,armCmp(9,10));
        NativeJump differ = {.at=nativeEmit(native,armBcond(RangeNE,0)),.base=armBcond(RangeNE,0)};
        NATIVE_PUSH(fails,failCount,failCapacity,differ);
        for (size_t i = 0, k = 0; i < declaration->itemCount; ++i) {
            RangeNode *entry = declaration->items[i];
            if (entry->kind != RangeNodeEnumCase) continue;
            size_t first = k;
            k += entry->itemCount;
            if (!entry->itemCount) continue;
            nativeLoad(native,0,-8);
            size_t other = nativeUnlessCase(native,0,type,entry);
            for (size_t f = first; f < k; ++f) {
                for (int side = 0; side < 2; ++side) {
                    nativeLoad(native,side,side ? -16 : -8);
                    nativeAddOffset(native,side,side,type->memberOffsets[f]);
                    if (type->memberBoxed[f]) { nativeEmit(native,armLdr(side,side,0)); nativeEmit(native,armAddImm(side,side,16)); }
                }
                nativeEqualField(native,type->memberTypes[f],&fails,&failCount,&failCapacity);
            }
            NativeJump jump = {.at=nativeEmit(native,armB(0)),.base=armB(0)};
            NATIVE_PUSH(equal,equalCount,equalCapacity,jump);
            nativeBranchHere(native,other,armBcond(RangeNE,0));
        }
    }
    // Equal tags of a case without fields, or every field equal.
    for (size_t i = 0; i < equalCount; ++i) nativeBranchHere(native,equal[i].at,equal[i].base);
    nativeEmit(native,armMovz(0,1,0));
    size_t end = nativeEmit(native,armB(0));
    for (size_t i = 0; i < failCount; ++i) nativeBranchHere(native,fails[i].at,fails[i].base);
    nativeEmit(native,armMovz(0,0,0));
    nativeBranchHere(native,end,armB(0));
    free(fails); free(equal);
}

/* snprintf(text, 64, format, digits, value): on this platform a variadic
 * function's arguments are on the stack, each in its own 8 bytes. */
static void nativeFormatFloat(Native *native, const char *format, uint32_t textOffset)
{
    NativeText text = {.at=nativeEmit(native,armAdr(1,0)),.bytes=format,.length=strlen(format) + 1};
    NATIVE_PUSH(native->texts,native->textCount,native->textCapacity,text);
    nativeEmit(native,armMov(2,1));
    nativeEmit(native,armMovz(1,64,0));
    nativeEmit(native,armAddImm(0,31,textOffset));
    rangeCallImport(&native->machine,"_snprintf");
}

/* Write a float as floatText does: the fewest digits that read back as exactly
 * this value, with a fraction, and an exponent when very large or small. The
 * stack holds snprintf's two arguments, the bits, the descriptor, and the text. */
static void nativeWriteFloatBody(Native *native, int wide, int text)
{
    enum { Digits = 0, Value = 8, Bits = 16, Descriptor = 24, Text = 32, Frame = 96 };
    nativeEmit(native,armSubImm(31,31,Frame));
    nativeEmit(native,armStr(0,31,Bits));
    nativeEmit(native,armStr(1,31,Descriptor));
    if (!wide) {
        nativeEmit(native,armFmovToFloat(0,0,0));
        nativeEmit(native,armFcvtToDouble(0,0));
        nativeEmit(native,armFmovFromFloat(1,0,0));
    }
    nativeEmit(native,armStr(0,31,Value));
    nativeEmit(native,armStr(31,31,Digits));
    size_t again = native->machine.size;
    nativeFormatFloat(native,"%.*e",Text);
    nativeEmit(native,armAddImm(0,31,Text));
    nativeEmit(native,armMovz(1,0,0));
    rangeCallImport(&native->machine,wide ? "_strtod" : "_strtof");
    nativeEmit(native,armFmovFromFloat(wide,9,0));
    nativeEmit(native,armLdr(10,31,Bits));
    nativeEmit(native,armCmp(9,10));
    size_t found = nativeEmit(native,armBcond(RangeEQ,0));
    nativeEmit(native,armLdr(9,31,Digits));
    nativeEmit(native,armAddImm(9,9,1));
    nativeEmit(native,armStr(9,31,Digits));
    nativeEmit(native,armB(-(int32_t)((native->machine.size - again) / 4)));
    nativeBranchHere(native,found,armBcond(RangeEQ,0));
    // inf and -inf have no exponent, and -4 up to 16 keeps none.
    nativeEmit(native,armAddImm(0,31,Text));
    nativeEmit(native,armMovz(1,'e',0));
    rangeCallImport(&native->machine,"_strchr");
    size_t infinite = nativeEmit(native,armCbz(0,0));
    nativeEmit(native,armAddImm(0,0,1));
    rangeCallImport(&native->machine,"_atoi");
    nativeEmit(native,armSbfx(0,0,32));
    nativeEmit(native,armAddImm(9,0,4));
    nativeEmit(native,armCmpImm(9,20));
    size_t exponent = nativeEmit(native,armBcond(RangeHS,0));
    nativeEmit(native,armLdr(9,31,Digits));
    nativeEmit(native,armSub(9,9,0));
    nativeEmit(native,armCmpImm(9,1));
    nativeEmit(native,armBcond(RangeGE,2));
    nativeEmit(native,armMovz(9,1,0));
    nativeEmit(native,armStr(9,31,Digits));
    nativeFormatFloat(native,"%.*f",Text);
    nativeBranchHere(native,infinite,armCbz(0,0));
    nativeBranchHere(native,exponent,armBcond(RangeHS,0));
    nativeEmit(native,armAddImm(0,31,Text));
    rangeCallImport(&native->machine,"_strlen");
    if (text) nativeEmit(native,armStr(0,31,Digits)); /* the length; the descriptor's place holds the buffer */
    nativeEmit(native,armMov(2,0));
    nativeEmit(native,armAddImm(1,31,Text));
    nativeEmit(native,armLdr(0,31,Descriptor));
    rangeCallImport(&native->machine,text ? "_memcpy" : "_write");
    if (text) nativeEmit(native,armLdr(1,31,Digits));
}

static void nativeWriteText(Native *, int, const char *, size_t);
/* Emit one release subroutine. */
static void nativeHelperBody(Native *native, size_t index)
{
    NativeHelper helper = native->helpers[index];
    native->helpers[index].offset = native->machine.size;
    native->helpers[index].compiled = 1;
    RangeNode *type = helper.type;
    // A subroutine sees no slot of the function compiled before it, and holds nothing in x19 up.
    native->slotCount = 0;
    native->held = 0;
    nativeEmit(native,armPushFrame());
    nativeEmit(native,armAddImm(29,31,0));
    if (helper.block == NativeEqual) nativeEqualBody(native,type);
    else if (helper.block == NativeFaceCall) {
        // The case the value holds chooses the function; what it returns is what this returns.
        NativeJump *ends = NULL;
        size_t endCount = 0, endCapacity = 0;
        for (size_t i = 0; i < helper.armCount; ++i) {
            NativeFaceArm *arm = &helper.arms[i];
            size_t skip = nativeUnlessCase(native,0,type,arm->entry);
            nativeAddOffset(native,0,0,arm->at);
            if (arm->boxed) { nativeEmit(native,armLdr(0,0,0)); nativeEmit(native,armAddImm(0,0,16)); }
            nativeCallFunction(native,arm->function,arm->key,arm->self,arm->shape);
            NativeJump end = {.at=nativeEmit(native,armB(0)),.base=armB(0)};
            NATIVE_PUSH(ends,endCount,endCapacity,end);
            nativeBranchHere(native,skip,armBcond(RangeNE,0));
        }
        for (size_t i = 0; i < endCount; ++i) nativeBranchHere(native,ends[i].at,ends[i].base);
        free(ends);
    }
    else if (helper.block == NativeRetainValue) {
        // x12 holds the address while the members are retained, and is the caller's again after.
        nativeEmit(native,armPush(12));
        nativeEmit(native,armAddImm(12,13,0));
        nativeRetainHere(native,12,0,type);
        nativeEmit(native,armLdr(12,31,0));
    }
    else if (helper.block == NativeNoElement) {
        nativeEmit(native,armPush(2));
        nativeEmit(native,armPush(3));
        nativeEmit(native,armMov(2,4));
        nativeEmit(native,armMovz(0,2,0));
        rangeCallImport(&native->machine,"_write");
        for (uint32_t at = 0; at < 2; ++at) {
            nativeEmit(native,armLdr(0,31,16 * at));
            nativeEmit(native,armMovz(1,2,0));
            nativeCallHelper(native,NULL,NativeWriteSigned);
            nativeWriteText(native,2,at ? "\n" : ": count is ",at ? 1 : 11);
        }
        nativeEmit(native,armMovz(0,134,0));
        rangeCallImport(&native->machine,"_exit");
    }
    else if (helper.block >= NativePartsRelease && helper.block != NativeReleaseToward) nativePartsBody(native,type,helper.block);
    else if (helper.block == NativeWriteFloat32 || helper.block == NativeWriteFloat64) nativeWriteFloatBody(native,helper.block == NativeWriteFloat64,0);
    else if (helper.block == NativeTextFloat32 || helper.block == NativeTextFloat64) nativeWriteFloatBody(native,helper.block == NativeTextFloat64,1);
    else if (helper.block == NativeWriteSigned || helper.block == NativeWriteUnsigned
             || helper.block == NativeTextSigned || helper.block == NativeTextUnsigned) {
        // Digits are written backwards into a 32-byte buffer: on the stack
        // to write them, the caller's to keep them.
        int text = helper.block == NativeTextSigned || helper.block == NativeTextUnsigned;
        if (!text) nativeEmit(native,armSubImm(31,31,32));
        nativeEmit(native,armMov(9,0));              /* the magnitude */
        nativeEmit(native,armMov(10,1));             /* the file descriptor, or the buffer */
        nativeEmit(native,armMovz(11,0,0));          /* negative */
        if (helper.block == NativeWriteSigned || helper.block == NativeTextSigned) {
            nativeEmit(native,armCmpImm(9,0));
            nativeEmit(native,armBcond(RangeGE,3));
            nativeEmit(native,armNeg(9,9));          /* the minimum stays as its unsigned magnitude */
            nativeEmit(native,armMovz(11,1,0));
        }
        nativeEmit(native,armAddImm(3,text ? 10 : 31,32)); /* cursor, past the buffer */
        nativeEmit(native,armMovz(13,10,0));
        size_t digit = native->machine.size;
        nativeEmit(native,armUdiv(12,9,13));
        nativeEmit(native,armMsub(14,12,13,9));
        nativeEmit(native,armAddImm(14,14,'0'));
        nativeEmit(native,armSubImm(3,3,1));
        nativeEmit(native,armStoreSized(1,14,3,0));
        nativeEmit(native,armMov(9,12));
        nativeEmit(native,armCbnz(9,-(int32_t)((native->machine.size - digit) / 4)));
        nativeEmit(native,armCbz(11,4));
        nativeEmit(native,armMovz(14,'-',0));
        nativeEmit(native,armSubImm(3,3,1));
        nativeEmit(native,armStoreSized(1,14,3,0));
        nativeEmit(native,armAddImm(2,text ? 10 : 31,32));
        nativeEmit(native,armSub(2,2,3));            /* length */
        nativeEmit(native,armMov(1,text ? 2 : 3));
        nativeEmit(native,armMov(0,text ? 3 : 10));
        if (!text) rangeCallImport(&native->machine,"_write");
    } else if (!helper.block || helper.block == NativeReleaseToward) {
        // A value: release each block it holds, directly or in members.
        // Toward a block type, the last of them is given back in place of being released.
        RangeNode *toward = helper.toward;
        if (toward) { nativeEmit(native,armMovz(1,0,0)); nativeEmit(native,armPush(1)); } /* the block given back: [sp + 16] */
        nativeEmit(native,armPush(0));
        RangeNode *declaration = type->resolvedDeclaration;
        if (bytesType(type)) {
            // Bytes own a block of their own, [references][count][bytes], or none.
            nativeEmit(native,armLdr(0,0,16));
            nativeCallHelper(native,NULL,NativeReleaseBlock);
        } else if (type->variantTag) for (size_t i = 0, k = 0; i < declaration->itemCount; ++i) {
            // A union releases the fields of its current case.
            RangeNode *entry = declaration->items[i];
            if (entry->kind != RangeNodeEnumCase) continue;
            size_t first = k;
            k += entry->itemCount;
            if (!nativeCaseShares(type,first,entry->itemCount)) continue;
            nativeEmit(native,armLdr(0,31,0));
            size_t skip = nativeUnlessCase(native,0,type,entry), last = SIZE_MAX;
            for (size_t f = first; toward && f < k; ++f) if (type->memberBoxed[f] || nativeSharesSlots(type->memberTypes[f])) last = f;
            for (size_t f = first; f < k; ++f) {
                if (!type->memberBoxed[f] && !nativeSharesSlots(type->memberTypes[f])) continue;
                nativeEmit(native,armLdr(0,31,0));
                nativeAddOffset(native,0,0,type->memberOffsets[f]);
                if (type->memberBoxed[f]) {
                    nativeEmit(native,armLdr(0,0,0));
                    if (f == last && type->memberTypes[f] == toward) nativeEmit(native,armStr(0,31,16));
                    else nativeCallHelper(native,type->memberTypes[f],1);
                } else if (f == last) {
                    nativeCallToward(native,type->memberTypes[f],toward);
                    nativeEmit(native,armStr(0,31,16));
                } else nativeCallHelper(native,type->memberTypes[f],0);
            }
            nativeBranchHere(native,skip,armBcond(RangeNE,0));
        }
        else for (size_t i = 0, last = SIZE_MAX; i < declaration->itemCount; ++i) {
            for (size_t j = 0; toward && !i && type->memberOffsets && j < declaration->itemCount; ++j)
                if (type->memberOffsets[j] != SIZE_MAX && ((declaration->items[j]->flags & RangeFlagMany) || nativeSharesSlots(type->memberTypes[j])))
                    last = declaration->items[j]->flags & RangeFlagMany ? SIZE_MAX : j;
            if (!type->memberOffsets || type->memberOffsets[i] == SIZE_MAX) continue;
            RangeNode *member = declaration->items[i];
            if (member->flags & RangeFlagMany) {
                RangeNode *element = manyElement(native->typer,type,member);
                if (!element || nativeKind(native,element,member) == NativeNone) continue;
                nativeEmit(native,armLdr(0,31,0));
                nativeAddOffset(native,0,0,type->memberOffsets[i]);
                nativeEmit(native,armLdr(0,0,0));
                nativeCallHelper(native,element,nativePartitioned(element) ? NativePartsRelease : NativeReleaseBlock);
            } else if (nativeSharesSlots(type->memberTypes[i])) {
                nativeEmit(native,armLdr(0,31,0));
                nativeAddOffset(native,0,0,type->memberOffsets[i]);
                if (i == last) { nativeCallToward(native,type->memberTypes[i],toward); nativeEmit(native,armStr(0,31,16)); }
                else nativeCallHelper(native,type->memberTypes[i],0);
            }
        }
        if (toward) nativeEmit(native,armLdr(0,31,16));
    } else {
        // A block: drop one reference; at zero release its elements and free it.
        // What its last element would release last, a block of this type, is
        // given back and released here in turn: a chain ends in a loop.
        size_t again = native->machine.size;
        size_t empty = nativeEmit(native,armCbz(0,0));
        nativeEmit(native,armLdr(1,0,0));
        nativeEmit(native,armSubImm(1,1,1));
        nativeEmit(native,armStr(1,0,0));
        size_t shared = nativeEmit(native,armCbnz(1,0));
        if (nativeSharesSlots(type)) {
            nativeEmit(native,armPush(0));            /* block: [sp + 48] */
            nativeEmit(native,armLdr(1,0,8));
            nativeEmit(native,armPush(1));            /* count: [sp + 32] */
            nativeEmit(native,armMovz(1,0,0));
            nativeEmit(native,armPush(1));            /* index: [sp + 16] */
            nativeEmit(native,armPush(1));            /* the block given back: [sp] */
            size_t top = native->machine.size;
            nativeEmit(native,armLdr(1,31,16));
            nativeEmit(native,armLdr(2,31,32));
            nativeEmit(native,armCmp(1,2));
            size_t done = nativeEmit(native,armBcond(RangeHS,0));
            nativeEmit(native,armLdr(0,31,48));
            nativeConstant(native,3,type->size);
            nativeEmit(native,armMul(3,1,3));
            nativeEmit(native,armAdd(0,0,3));
            nativeEmit(native,armAddImm(0,0,16));
            nativeEmit(native,armAddImm(1,1,1));
            nativeEmit(native,armCmp(1,2));
            size_t final = nativeEmit(native,armBcond(RangeEQ,0));
            nativeCallHelper(native,type,0);
            size_t next = nativeEmit(native,armB(0));
            nativeBranchHere(native,final,armBcond(RangeEQ,0));
            nativeCallToward(native,type,type);
            nativeEmit(native,armStr(0,31,0));
            nativeBranchHere(native,next,armB(0));
            nativeEmit(native,armLdr(1,31,16));
            nativeEmit(native,armAddImm(1,1,1));
            nativeEmit(native,armStr(1,31,16));
            nativeEmit(native,armB(-(int32_t)((native->machine.size - top) / 4)));
            nativeBranchHere(native,done,armBcond(RangeHS,0));
            nativeEmit(native,armLdr(0,31,48));
            rangeCallImport(&native->machine,"_free");
            nativeEmit(native,armLdr(0,31,0));
            nativeEmit(native,armAddImm(31,29,0));
            nativeEmit(native,armB(-(int32_t)((native->machine.size - again) / 4)));
        } else rangeCallImport(&native->machine,"_free");
        nativeBranchHere(native,empty,armCbz(0,0));
        nativeBranchHere(native,shared,armCbnz(1,0));
    }
    nativeEmit(native,armAddImm(31,29,0));
    nativeEmit(native,armPopFrame());
    nativeEmit(native,armRet());
}

/* One compiled function per function, specialization, receiver and shape:
 * a call that replaces filled lets runs a variant that takes them as
 * parameters and skips their lines. */
static NativeInstance *nativeInstance(Native *native, RangeNode *function, RangeNode *key, RangeNode *self, uint64_t shape)
{
    for (size_t i = 0; i < native->instanceCount; ++i)
        if (native->instances[i].function == function && native->instances[i].key == key && native->instances[i].self == self
            && native->instances[i].shape == shape)
            return &native->instances[i];
    NativeInstance instance = {.function=function,.key=key,.self=self,.shape=shape};
    NATIVE_PUSH(native->instances,native->instanceCount,native->instanceCapacity,instance);
    return &native->instances[native->instanceCount - 1];
}

/* ---- closures ----
 * A function with a function-typed parameter is compiled inline where it is
 * called, never on its own: its parameters are slots of the caller's frame,
 * and each function-typed one holds the closure the call passes. Calling that
 * parameter compiles the closure's body inline there, in the context the
 * closure was written in, with its parameters as slots and the slots of the
 * calls inlined since hidden, so its names mean what they mean where it was
 * written. Nothing is allocated and nothing is called indirectly; a closure
 * reads and changes its caller's values in place. A body's `return` ends its
 * own inlined body only. */

static void nativeBlock(Native *, RangeNode *);
static void nativeReleaseSlots(Native *, size_t);
static void nativeEndTemps(Native *, size_t);
static void nativeReleaseTemps(Native *, size_t);

/* What each argument of a call to `function` fills: an open slot, or a
 * filled let it replaces; and the call's shape, the replaced lets' bits. */
static RangeNode **nativeInputs(Native *native, RangeNode *function, RangeNode *call, uint64_t *shape)
{
    RangeNode **inputs = rangeArenaAllocate(native->report->arena,(call->itemCount ? call->itemCount : 1) * sizeof(*inputs));
    callInputs(function,call,inputs);
    *shape = 0;
    for (size_t i = 0; i < call->itemCount; ++i)
        if (inputs[i] && inputs[i]->kind == RangeNodeLet) *shape |= (uint64_t)1 << filledIndex(function,inputs[i]);
    return inputs;
}

/* An instance's parameters, in line order: the open slots and the filled
 * lets its shape replaces. */
static size_t nativeShapeInputs(Native *native, RangeNode *function, uint64_t shape, RangeNode ***inputs)
{
    size_t count = 0;
    *inputs = rangeArenaAllocate(native->report->arena,(function->itemCount + 64) * sizeof(**inputs));
    for (size_t i = 0; i < function->itemCount; ++i) (*inputs)[count++] = function->items[i];
    for (size_t i = 0, k = 0; shape && function->a && i < function->a->itemCount; ++i) {
        RangeNode *line = function->a->items[i];
        if (!filledLet(function,line)) continue;
        if (k++ < 64 && (shape >> (k - 1) & 1)) {
            size_t at = count++;
            while (at > 0 && lineBefore(line,(*inputs)[at - 1])) { (*inputs)[at] = (*inputs)[at - 1]; --at; }
            (*inputs)[at] = line;
        }
    }
    return count;
}

/* Whether a function takes a closure, and so is compiled only inline. */
static int nativeInlined(const RangeNode *function)
{
    for (size_t i = 0; function && function->kind == RangeNodeFunction && i < function->itemCount; ++i)
        if (function->items[i]->flags & RangeFlagFunction) return 1;
    return 0;
}

/* Whether a call of `function` is compiled inline as an optimization: its
 * body is small. A call inside it may be inlined in turn, at most three deep
 * and never into a body that is already being inlined, so inlining ends.
 * Reading a derived value or calling an operator with a body stops it. */
typedef struct { RangeNode *key; size_t nodes; int calls; } NativeSize;

static void nativeSizeOf(NativeSize *size, RangeNode *node, int depth)
{
    if (!node || size->calls) return;
    if (++size->nodes > 64 || depth > 64) { size->calls = 1; return; }
    RangeFacts *facts = found(size->key,node);
    RangeNode *declaration = node->kind == RangeNodeCall && node->a ? found(size->key,node->a)->resolvedDeclaration : facts->resolvedDeclaration;
    if (declaration && (declaration->kind == RangeNodeDerived || (declaration->flags & RangeFlagFunction)
                        || (node->kind != RangeNodeCall && declaration->kind == RangeNodeFunction
                            && !(declaration->flags & (RangeFlagBuiltin | RangeFlagExtern)))))
        size->calls = 1;
    if (node->kind == RangeNodeClosure || node->kind == RangeNodeMain) size->calls = 1;
    // A call's callee names the function called: only its receiver is read.
    RangeNode *callee = node->kind == RangeNodeCall ? node->a : NULL;
    if (callee && (callee->kind == RangeNodeName || callee->kind == RangeNodeMemberAccess)) {
        if (callee->kind == RangeNodeMemberAccess) nativeSizeOf(size,callee->a,depth + 1);
    } else nativeSizeOf(size,node->a,depth + 1);
    nativeSizeOf(size,node->b,depth + 1);
    nativeSizeOf(size,node->c,depth + 1);
    for (size_t i = 0; i < node->itemCount; ++i) nativeSizeOf(size,node->items[i],depth + 1);
    if (facts->lowered && facts->lowered != node) nativeSizeOf(size,facts->lowered,depth + 1);
}

static int nativeSmall(Native *native, RangeNode *function, RangeNode *key)
{
    if (function == native->liveEntry) return 0;
    if (native->asWritten || !function || function->kind != RangeNodeFunction || !function->a
        || (function->flags & (RangeFlagBuiltin | RangeFlagExtern))) return 0;
    size_t depth = 0;
    for (NativeRegion *region = native->region; region; region = region->outer, ++depth)
        if (region->function == function || depth >= 3) return 0;
    NativeSize size = {.key=key ? key : NULL};
    nativeSizeOf(&size,function->a,0);
    return !size.calls;
}

/* The closure a function-typed parameter holds, as the running body sees it. */
static NativeClosure *nativeClosureOf(Native *native, RangeNode *parameter)
{
    for (size_t i = native->closureCount; parameter && i-- > 0;) {
        int hidden = 0;
        for (size_t h = 0; h < native->hiddenCount && !hidden; ++h)
            hidden = i >= native->hidden[h].closureFrom && i < native->hidden[h].closureTo;
        if (!hidden && native->closures[i].parameter == parameter) return &native->closures[i];
    }
    return NULL;
}

/* Evaluate an argument where the call is written and keep it at `offset`. */
static int nativeArgument(Native *native, RangeNode *value, RangeNode *type, int kind, int32_t offset)
{
    if (!nativeExpression(native,value)) return 0;
    if (kind == NativeScalar) { nativeStore(native,0,offset); return 1; }
    int moved = nativeTakeTemp(native);
    nativeFrameAddress(native,1,offset);
    nativeCopyValue(native,1,0,type,!moved);
    return 1;
}

/* `expr` when it is a construction, `Point(x: 1, y: 2)`, that can be built
 * straight into a place: not known before run, not lowered or promoted. */
static RangeNode *nativeConstruction(Native *native, RangeNode *expr)
{
    RangeFacts *facts = expr ? found(native->key,expr) : NULL;
    RangeValue known;
    if (!facts || facts->lowered || facts->promoted || expr->kind != RangeNodeCall || !expr->a) return NULL;
    RangeNode *target = found(native->key,expr->a)->resolvedDeclaration;
    if (callForm(target) != CallConstruct || nativeKnown(native,expr,&known)) return NULL;
    return expr;
}

/* Compile `body` inline, in `context`, with the slots from `slots` on as its
 * parameters; or, given `value`, the expression a closure yields. Its result
 * is left as a call's: a scalar in x0, or an aggregate temporary's address. */
static RangeNode *nativeRegion(Native *native, RangeNode *at, RangeNode *function, RangeNode *output,
                               NativeContext *context, RangeNode *body, RangeNode *value, size_t slots)
{
    int kind = output ? nativeKind(native,output,at) : NativeNone;
    if (output && kind == NativeNone) return NULL;
    NativeRegion region = {.function=function,.key=context->key,.resultType=output,.resultKind=kind,.outer=native->region,
                           .valueDepth=native->valueDepth + 1,.slots=slots,.temps=native->tempCount};
    if (native->pendingDispatch && native->pendingDispatch->call == at && !value && output == native->pendingDispatch->type) {
        region.dispatch = native->pendingDispatch;
        native->pendingDispatch = NULL;
    }
    // The result starts zeroed, for a body that ends without returning.
    RangeNode *lastLine = body && body->kind == RangeNodeBlock && body->itemCount ? body->items[body->itemCount - 1] : NULL;
    if (kind == NativeAggregate && !value && !native->asWritten && nativeUnpackable(output) && nativeFieldRegisters(native,output,region.resultFields)) {
        // Held as its members, in registers a slot of no declaration keeps for the body.
        region.result = nativeReserve(native,output->size ? output->size : 1,output->alignment);
        region.resultUnpacked = 1;
        NativeSlot held = {.unpacked=1,.offset=region.result,.type=output};
        memcpy(held.fields,region.resultFields,sizeof(held.fields));
        NATIVE_PUSH(native->slots,native->slotCount,native->slotCapacity,held);
        if (!lastLine || lastLine->kind != RangeNodeReturn)
            for (int f = 0; f < 16; ++f) if (region.resultFields[f]) nativeEmit(native,armMov(region.resultFields[f],31));
    } else if (kind == NativeAggregate) {
        region.result = nativeReserve(native,output->size ? output->size : 1,output->alignment);
        if (!value && !nativeSharesSlots(output))
            for (int r = NativeLastSaved; r >= NativeFirstSaved + native->held && !region.resultReg; --r)
                if (!nativeLocalIn(native,r)) region.resultReg = r;
        region.resultAddress = region.resultReg != 0;
        RangeNode *last = body && body->kind == RangeNodeBlock && body->itemCount ? body->items[body->itemCount - 1] : NULL;
        if (!region.resultAddress || !last || last->kind != RangeNodeReturn) {
            nativeFrameAddress(native,0,region.result);
            nativeZero(native,0,output->size);
        }
        if (region.resultAddress) {
            NativeSlot held = {.reg=region.resultReg};
            NATIVE_PUSH(native->slots,native->slotCount,native->slotCapacity,held);
            native->registers |= 1u << region.resultReg;
            nativeFrameAddress(native,region.resultReg,region.result);
        }
    } else if (kind == NativeScalar) {
        region.result = nativeReserve(native,8,8);
        for (int r = NativeLastSaved; r >= NativeFirstSaved + native->held && !region.resultReg; --r)
            if (!nativeLocalIn(native,r)) region.resultReg = r;
        if (region.resultReg) {
            // The register is held by a slot of no declaration, which ends with the body.
            NativeSlot held = {.reg=region.resultReg};
            NATIVE_PUSH(native->slots,native->slotCount,native->slotCapacity,held);
            native->registers |= 1u << region.resultReg;
            nativeEmit(native,armMov(region.resultReg,31));
        } else nativeStore(native,31,region.result);
    }
    region.stack = nativeReserve(native,8,8);
    size_t saveFrom = native->machine.size;
    nativeEmit(native,armAddImm(10,31,0)); /* mov x10, sp */
    nativeStore(native,10,region.stack);
    size_t saveTo = native->machine.size;
    NativeContext saved = nativeUse(native,*context);
    size_t serial = native->serial;
    native->serial = ++native->serials; /* its own known values */
    native->region = &region;
    native->valueDepth += 1;
    if (value) {
        size_t temps = native->tempCount;
        RangeNode *type = nativeExpression(native,value);
        if (type && kind == NativeScalar && region.resultReg) nativeEmit(native,armMov(region.resultReg,0));
        else if (type && kind == NativeScalar) nativeStore(native,0,region.result);
        else if (type && kind == NativeAggregate) {
            int moved = nativeTakeTemp(native);
            nativeFrameAddress(native,1,region.result);
            nativeCopyValue(native,1,0,output,!moved);
        }
        nativeReleaseTemps(native,temps);
    } else nativeBlock(native,body);
    nativeReleaseSlots(native,slots);
    native->slotCount = slots;
    for (size_t i = 0; i < region.returnCount; ++i) nativeBranchHere(native,region.returns[i].at,region.returns[i].base);
    free(region.returns);
    // No return needed sp back: saving it was for nothing.
    if (!region.stackUsed) for (size_t at = saveFrom; at < saveTo; at += 4) rangePatch(&native->machine,at,armNop());
    native->valueDepth -= 1;
    native->region = region.outer;
    native->serial = serial;
    nativeUse(native,saved);
    native->resultTemp = -1;
    if (region.resultUnpacked) {
        // Straight into the members of the local it is assigned to, or into the frame as a value.
        NativeSlot *want = native->wantCall == at && native->wantSlot && native->wantSlot <= native->slotCount
            ? &native->slots[native->wantSlot - 1] : NULL;
        if (want && want->unpacked && want->type == output) {
            for (int f = 0; f < 16; ++f) if (region.resultFields[f]) nativeEmit(native,armMov(want->fields[f],region.resultFields[f]));
            native->gotUnpacked = 1;
            native->wantCall = NULL;
        } else {
            nativeFrameAddress(native,0,region.result);
            for (size_t f = 0; f < 16 && f < output->resolvedDeclaration->itemCount; ++f)
                if (region.resultFields[f]) nativeStoreScalar(native,region.resultFields[f],0,output->memberOffsets[f],output->memberTypes[f]);
        }
        return output;
    }
    if (kind == NativeScalar && region.resultReg) nativeEmit(native,armMov(0,region.resultReg));
    else if (kind == NativeScalar) nativeLoad(native,0,region.result);
    else if (region.resultAddress) nativeEmit(native,armMov(0,region.resultReg)); /* nothing in it to release */
    else if (kind == NativeAggregate) { nativeTrackTemp(native,region.result,output); nativeFrameAddress(native,0,region.result); }
    return output;
}

/* Whether running `node` may write the place `place` names: see mayWrite. */
static int nativeWrites(Native *native, RangeNode *place, RangeNode *node)
{
    return mayWrite(native->typer,native->key,native->owner,place,node);
}

/* x0 holds the address of a value of `type` read from a place, and what
 * runs next may write that place: the value as it is now is copied to a
 * temporary, whose address x0 then holds. A scalar is already its value. */
static void nativeHold(Native *native, RangeNode *type, RangeNode *at)
{
    if (!type || native->resultTemp >= 0 || nativeKind(native,type,at) != NativeAggregate) return;
    int32_t temporary = nativeReserve(native,type->size ? type->size : 1,type->alignment);
    nativeFrameAddress(native,1,temporary);
    nativeCopyValue(native,1,0,type,1);
    nativeTrackTemp(native,temporary,type);
    nativeFrameAddress(native,0,temporary);
}

/* The same for a receiver, whose address a scalar is read through too. */
static void nativeHoldReceiver(Native *native, RangeNode *type, int frameSlot, RangeNode *at)
{
    if (!type || !type->scalarBits) { nativeHold(native,type,at); return; }
    if (frameSlot) nativeEmit(native,armLdr(0,0,0));
    else nativeLoadScalar(native,0,0,0,type);
    int32_t temporary = nativeReserve(native,8,8);
    nativeStore(native,0,temporary);
    nativeFrameAddress(native,0,temporary);
}

/* Whether an argument of `call` after the first `from` may write `place`. */
static int nativeLaterWrites(Native *native, RangeNode *place, RangeNode *call, size_t from)
{
    for (size_t i = from; i < call->itemCount; ++i) if (nativeWrites(native,place,call->items[i]->a)) return 1;
    return 0;
}

/* `xs.filter { m in m.unread }`: the callee's body inline, its
 * receiver's address and its parameters in slots, each closure bound to its
 * parameter. A function-typed argument that is itself a parameter passes on
 * the closure it holds. */
static RangeNode *nativeInline(Native *native, RangeNode *call, RangeNode *target, RangeNode *key)
{
    RangeNode *callee = call->a, *self = NULL;
    // Inlining ends only if no such function reaches itself: through the
    // bodies it inlines, or, more deeply, through the closures they call.
    size_t depth = 0;
    for (NativeRegion *region = native->region; region; region = region->outer) ++depth;
    for (NativeRegion *region = native->region; region && region->function; region = region->outer)
        if (region->function == target && region->key == key) depth = SIZE_MAX;
    if (depth > 64) {
        nativeMissing(native,call,"'%s' takes a closure, so it is compiled inline where it is called; it cannot reach itself",target->name);
        return NULL;
    }
    int32_t selfSlot = 0;
    size_t unpacked = 0;
    int changes = 0, held = 0;
    if (callee->kind == RangeNodeMemberAccess) {
        int frameSlot = 0;
        unpacked = nativeUnpackedName(native,callee->a);
        changes = changesReceiver(native->typer,target,key);
        // A receiver the method only reads is its value now, whatever an argument, or a closure given, then writes.
        held = !changes && nativeWrites(native,callee->a,call);
        if (unpacked && !changes && !held) {
            // Read from its registers; an address is made only if the body needs one (nativeSelfAddress).
            self = native->slots[unpacked - 1].type;
        } else {
            self = nativeAddress(native,callee->a,&frameSlot);
            if (!self) return NULL;
            if (held) { nativeHoldReceiver(native,self,frameSlot,call); unpacked = 0; }
            selfSlot = nativeReserve(native,8,8);
            nativeStore(native,0,selfSlot);
        }
    } else if (target->typeName) {
        // A sibling call inside a method acts on the same receiver.
        if (!native->owner) { nativeMissing(native,call,"method '%s' called without a receiver",target->name); return NULL; }
        self = native->self;
        selfSlot = native->selfSlot;
        // As with a receiver that is written: one the method only reads is its value now.
        if (!changesReceiver(native->typer,target,key) && nativeWrites(native,callee,call)) {
            nativeSelfAddress(native);
            nativeHoldReceiver(native,self,0,call);
            selfSlot = nativeReserve(native,8,8);
            nativeStore(native,0,selfSlot);
            held = 1;
        }
    }
    NativeContext caller = {.owner=native->owner,.self=native->self,.function=native->function,.key=native->key,
                            .selfSlot=native->selfSlot,.selfUnpacked=native->selfUnpacked,.building=native->building};
    size_t slots = native->slotCount, closures = native->closureCount;
    // The receiver's address, still in x0, stays in a register while the body runs.
    if (callee->kind == RangeNodeMemberAccess && selfSlot) nativeMirrorSlot(native,selfSlot,0);
    uint64_t shape;
    RangeNode **inputs = nativeInputs(native,target,call,&shape);
    // In `swap(a: b, b: a)` within swap, inlined in itself, each argument
    // reads the inputs of the call around it, not those filled here so far.
    NativeHidden filled = {.slotFrom=slots,.closureFrom=closures};
    NATIVE_PUSH(native->hidden,native->hiddenCount,native->hiddenCapacity,filled);
    for (size_t i = 0; i < call->itemCount; ++i) {
        RangeNode *parameter = inputs[i], *value = call->items[i]->a;
        if (!parameter) continue;
        native->hidden[native->hiddenCount - 1].slotTo = native->slotCount;
        native->hidden[native->hiddenCount - 1].closureTo = native->closureCount;
        if (parameter->flags & RangeFlagFunction) {
            NativeClosure bound = {.parameter=parameter,.closure=value,.site=call,.context=&caller,.slots=slots,.closures=closures};
            if (value->kind != RangeNodeClosure) {
                NativeClosure *passed = value->kind == RangeNodeName ? nativeClosureOf(native,found(native->key,value)->resolvedDeclaration) : NULL;
                if (!passed) { nativeMissing(native,value,"no closure is bound to '%s' here",value->name ? value->name : "this argument"); return NULL; }
                bound = *passed;
                bound.parameter = parameter;
            }
            NATIVE_PUSH(native->closures,native->closureCount,native->closureCapacity,bound);
            continue;
        }
        RangeNode *type = found(key,parameter)->type;
        int kind = nativeKind(native,type,parameter);
        if (kind == NativeNone) return NULL;
        if (parameter->flags & RangeFlagBinding) {
            // `$amount`: the address of the state's cell, which the body reads and writes.
            int frameSlot = 0;
            if (value->kind != RangeNodeBindingArgument || !nativeAddress(native,value->a,&frameSlot)) return NULL;
            nativeBindingSlot(native,parameter,type,0);
            continue;
        }
        // A known argument is known in the body inlined here.
        RangeValue known;
        int argument = nativeKnown(native,value,&known);
        if (argument && nativeKnownSlot(native,parameter,type,&known)) continue;
        int32_t offset = kind == NativeAggregate ? nativeReserve(native,type->size ? type->size : 1,type->alignment) : nativeReserve(native,8,8);
        // A scalar parameter the body only reads and assigns is a register; its argument is evaluated first.
        int reg = 0;
        if (kind == NativeScalar && !argument) {
            if (!nativeExpression(native,value)) return NULL;
            reg = nativeRegisterIn(native,parameter,type,target,key);
            if (reg) nativeEmit(native,armMov(reg,0));
            else nativeStore(native,0,offset);
        } else if (kind == NativeAggregate && !argument && nativeConstruction(native,value)) {
            // Built in the parameter's slot, as the argument's value moved there.
            if (!nativeConstruct(native,value,type,value->items,value->itemCount,offset)) return NULL;
        } else if (!nativeArgument(native,value,type,kind,offset)) return NULL;
        NativeSlot slot = {.declaration=parameter,.offset=offset,.type=type,.reg=reg};
        NATIVE_PUSH(native->slots,native->slotCount,native->slotCapacity,slot);
        if (kind == NativeAggregate && !argument) nativeUnpackIn(native,parameter,target,key);
        if (argument) nativeKnownStorage(native,parameter,&known);
    }
    native->hiddenCount -= 1;
    // A receiver the method changes is as its arguments left it.
    if (changes && unpacked && nativeLaterWrites(native,callee->a,call,0)) nativeMaterialize(native,&native->slots[unpacked - 1]);
    // A receiver the body only reads is read from its registers when it is an unpacked local.
    NativeContext context = {.owner=self ? self->resolvedDeclaration : NULL,.self=self,.function=target,.key=key,
                             .selfSlot=selfSlot,.selfUnpacked=unpacked && !changes ? (int)unpacked : 0};
    if (callee->kind != RangeNodeMemberAccess && target->typeName) {
        context.selfUnpacked = held || changesReceiver(native->typer,target,key) ? 0 : native->selfUnpacked;
        context.building = native->building;
    }
    RangeNode *output = found(key,target)->type;
    RangeNode *result = nativeRegion(native,call,target,output,&context,target->a,NULL,slots);
    if (changes) nativeUnpackAgain(native,unpacked);
    native->closureCount = closures;
    return result;
}

static void nativeMark(Native *, RangeNode *, int);
static void nativeMarkCall(Native *, RangeNode *, int);
static void nativeKeepLocal(Native *, RangeNode *);

/* `where(element)`: the closure the parameter holds, inline, where it was
 * written. Its arguments are evaluated here first. */
static RangeNode *nativeCallClosure(Native *native, RangeNode *call, RangeNode *parameter)
{
    NativeClosure *bound = nativeClosureOf(native,parameter);
    if (!bound) { nativeMissing(native,call,"no closure is bound to '%s' here",parameter->name); return NULL; }
    NativeClosure closure = *bound;
    RangeNode *literal = closure.closure;
    size_t count = literal->itemCount;
    int32_t offsets[count ? count : 1];
    RangeNode *types[count ? count : 1];
    RangeValue known[count ? count : 1];
    for (size_t i = 0; i < count && i < call->itemCount; ++i) {
        types[i] = found(closure.context->key,literal->items[i])->type;
        int kind = nativeKind(native,types[i],literal->items[i]);
        if (kind == NativeNone) return NULL;
        // A known argument is known in the closure's body.
        offsets[i] = 0;
        if (!nativeKnown(native,call->items[i]->a,&known[i])) known[i].kind = ValueNone;
        else if (nativeBuilds(native,&known[i],types[i],literal->items[i]) == 1) continue;
        offsets[i] = kind == NativeAggregate ? nativeReserve(native,types[i]->size ? types[i]->size : 1,types[i]->alignment) : nativeReserve(native,8,8);
        if (!nativeArgument(native,call->items[i]->a,types[i],kind,offsets[i])) return NULL;
    }
    NativeHidden hidden = {.slotFrom=closure.slots,.slotTo=native->slotCount,.closureFrom=closure.closures,.closureTo=native->closureCount};
    NATIVE_PUSH(native->hidden,native->hiddenCount,native->hiddenCapacity,hidden);
    size_t slots = native->slotCount;
    for (size_t i = 0; i < count; ++i) {
        if (!offsets[i]) { nativeKnownSlot(native,literal->items[i],types[i],&known[i]); continue; }
        NativeSlot slot = {.declaration=literal->items[i],.offset=offsets[i],.type=types[i]};
        NATIVE_PUSH(native->slots,native->slotCount,native->slotCapacity,slot);
        nativeKnownStorage(native,literal->items[i],&known[i]);
    }
    // The call the closure was written at is still running, and may have
    // written its receiver or a state it was given with $: what the
    // closure reads of them is marked before it runs, as it is after the call.
    NativeContext running = nativeUse(native,*closure.context);
    nativeMarkCall(native,closure.site,0);
    nativeUse(native,running);
    RangeNode *type = found(closure.context->key,literal)->type;
    RangeNode *output = type ? type->a : NULL;
    RangeNode *result = nativeRegion(native,call,NULL,output,closure.context,literal->a,
                                     closureResult(native->typer,closure.context->key,literal),slots);
    native->hiddenCount -= 1;
    return result;
}

static void nativeWriteMessage(Native *, int, const char *, RangeNode *);

/* The builtin function print writes its message to standard output;
 * warning writes it, located at the call and marked a warning, to standard
 * error and continues; diagnostic writes it, located at the call, to
 * standard error and exits 134, as a law violation does. The message is
 * streamed as it is written, part by part. */
static void nativeEffect(Native *native, RangeNode *call, RangeNode *function)
{
    int print = isBuiltin(function,BuiltinPrint), warning = isBuiltin(function,BuiltinWarning);
    char location[512] = "";
    RangeNode *site = call->a ? call->a : call;
    if (!print) snprintf(location,sizeof(location),"%s:%d:%d: %s",site->path,site->line,site->column,warning ? "warning: " : "");
    nativeWriteMessage(native,print ? 1 : 2,rangeArenaIntern(native->report->arena,location,strlen(location)),call->items[0]->a);
    if (!print && !warning) {
        nativeEmit(native,armMovz(0,134,0));
        rangeCallImport(&native->machine,"_exit");
    }
}

/* A byte array block and a text block both hold [references, size,
 * bytes]. Keep the owner, not just an interior pointer. A later array
 * write will detach through nativeUnique. Only the visible span changes. */
static RangeNode *nativeByteRegion(Native *native, RangeNode *call, int array)
{
    RangeNode *type = found(native->key,call)->type;
    if (!bytesType(type) || nativeKind(native,type,call) != NativeAggregate) {
        nativeMissing(native,call,"a byte region must give text");
        return NULL;
    }
    RangeNode *source = nativeExpression(native,call->items[0]->a);
    if (!source) return NULL;
    NativeSlots slots;
    if (array ? !source->memberOffsets || !nativeSlotsOf(native,source,call,&slots) || slots.element->scalarBits != 8
              : !bytesType(source)) {
        nativeMissing(native,call,"a byte region needs text or byte slots");
        return NULL;
    }
    if (nativeLaterWrites(native,call->items[0]->a,call,1)) nativeHold(native,source,call);
    nativeSave(native,0);
    for (size_t i = 1; i < call->itemCount; ++i) {
        RangeNode *index = nativeExpression(native,call->items[i]->a);
        if (!index || !index->scalarBits || index->scalarFloat) {
            nativeMissing(native,call,"byte positions must be integers");
            return NULL;
        }
        if (i + 1 < call->itemCount) nativeSave(native,0);
    }
    // x0: end, x1: start, x2: data, x3: available, x4: owning block.
    if (array) {
        nativeRestore(native,4);
        nativeAddOffset(native,4,4,slots.offset);
        nativeEmit(native,armLdr(4,4,0));
        nativeEmit(native,armMovz(3,0,0));
        // An empty array need not have a block. Give even a zero-length
        // span a valid address for callers such as C's memcpy.
        NativeText empty = {.at=nativeEmit(native,armAdr(1,0)),.bytes="",.length=1};
        NATIVE_PUSH(native->texts,native->textCount,native->textCapacity,empty);
        if (native->liveEntry) {
            nativeEmit(native,armPush(4));
            nativeEmit(native,armMovz(2,0,0));
            nativeLiveBytes(native);
            nativeEmit(native,armPop(4));
            nativeEmit(native,armMovz(3,0,0));
        }
        nativeEmit(native,armMov(2,1));
        nativeEmit(native,armMovz(1,0,0));
        nativeEmit(native,armCbz(4,3));
        nativeEmit(native,armLdr(3,4,8));
        nativeEmit(native,armAddImm(2,4,16));
    } else {
        nativeRestore(native,1);
        nativeRestore(native,4);
        nativeEmit(native,armLdr(2,4,0));
        nativeEmit(native,armLdr(3,4,8));
        nativeEmit(native,armLdr(4,4,16));
    }
    nativeEmit(native,armCmp(0,3));
    nativeTrap(native,armBcond(RangeHI,0),call,"byte region is outside the storage");
    nativeEmit(native,armCmp(1,0));
    nativeTrap(native,armBcond(RangeHI,0),call,"byte region is outside the storage");
    nativeEmit(native,armSub(0,0,1));
    nativeEmit(native,armAdd(2,2,1));
    int32_t value = nativeReserve(native,type->size,type->alignment);
    nativeFrameAddress(native,1,value);
    nativeEmit(native,armStr(2,1,0));
    nativeEmit(native,armStr(0,1,8));
    nativeEmit(native,armStr(4,1,16));
    nativeRetainBlock(native,1,16);
    nativeTrackTemp(native,value,type);
    nativeFrameAddress(native,0,value);
    return type;
}

/* Each access is one instruction of the declared width, never a padded or
 * split access. The address is the first argument of both primitives. */
static RangeNode *nativeVolatile(Native *native, RangeNode *call, int store)
{
    RangeNode *pointer = found(native->key,call->items[0]->a)->type;
    RangeNode *value = found(native->key,store ? call->items[1]->a : call)->type;
    if (!pointer || nativeKind(native,pointer,call) != NativeScalar || pointer->scalarBits != 64 ||
        pointer->scalarSigned || pointer->scalarFloat) {
        nativeMissing(native,call,"volatile access requires an unsigned native address");
        return NULL;
    }
    if (!value || nativeKind(native,value,call) != NativeScalar || !scalarDeclaration(value->resolvedDeclaration) ||
        value->scalarFloat || value->scalarBits != (int)value->size * 8) {
        nativeMissing(native,call,"volatile access requires an 8, 16, 32 or 64 bit integer");
        return NULL;
    }
    if (!nativeExpression(native,call->items[0]->a)) return NULL;
    if (store) {
        nativeSave(native,0);
        if (!nativeExpression(native,call->items[1]->a)) return NULL;
        nativeRestore(native,1);
    }
    int base = store ? 1 : 0;
    if (value->size > 1) {
        int bits = value->size == 8 ? 3 : value->size == 4 ? 2 : 1;
        nativeEmit(native,armUbfx(9,base,bits));
        nativeTrap(native,armCbnz(9,0),call,"misaligned volatile access");
    }
    native->resultTemp = -1;
    if (store) {
        nativeStoreScalar(native,0,base,0,value);
        return NULL;
    }
    nativeLoadScalar(native,0,base,0,value);
    return value;
}

/* `word.xor(other)`, `word.shiftedRight(by: 8)`: the integer builtins on
 * a scalar's bits. The receiver is in x0 and the argument in x1, each as
 * its type holds it: sign- or zero-extended from its width. No result
 * traps: bits moved past either end are dropped, and a shift by the width
 * or more leaves zero, or the sign in every bit of a signed value moved
 * right. A rotation's count is taken modulo the width. A negative count
 * traps. */
static RangeNode *nativeBits(Native *native, RangeNode *call, RangeNode *target, RangeBuiltin which)
{
    RangeNode *callee = call->a;
    if (callee->kind != RangeNodeMemberAccess) { nativeMissing(native,call,"'%s' called without a receiver",target->name); return NULL; }
    RangeNode *type = nativeExpression(native,callee->a);
    if (!type) return NULL;
    if (nativeKind(native,type,call) != NativeScalar || type->scalarFloat || !type->scalarBits) {
        nativeMissing(native,call,"native calls to builtin function '%s' are not implemented on this receiver",target->name);
        return NULL;
    }
    int bits = (int)type->scalarBits, isSigned = type->scalarSigned;
    if (call->itemCount) {
        nativeSave(native,0);
        if (!nativeExpression(native,call->items[0]->a)) return NULL;
        nativeEmit(native,armMov(1,0));
        nativeRestore(native,0);
    }
    native->resultTemp = -1;
    if (which == BuiltinAnd) { nativeEmit(native,armAnd(0,0,1)); return type; }
    if (which == BuiltinOr) { nativeEmit(native,armOrr(0,0,1)); return type; }
    if (which == BuiltinXor) { nativeEmit(native,armEor(0,0,1)); return type; }
    if (which == BuiltinInverted) nativeEmit(native,armMvn(0,0));
    else {
        nativeEmit(native,armCmpImm(1,0));
        nativeTrap(native,armBcond(RangeLT,0),call,"'%s' by a negative count",target->name);
        if (which == BuiltinShiftedLeft) {
            nativeEmit(native,armLslv(2,0,1));
            nativeEmit(native,armCmpImm(1,(uint32_t)bits));
            nativeEmit(native,armCsel(0,2,31,RangeLO));
        } else if (which == BuiltinShiftedRight && isSigned) {
            // The value fills the register with its sign, so 63 places is every place.
            nativeConstant(native,3,63);
            nativeEmit(native,armCmp(1,3));
            nativeEmit(native,armCsel(1,1,3,RangeLO));
            nativeEmit(native,armAsrv(0,0,1));
        } else if (which == BuiltinShiftedRight) {
            nativeEmit(native,armLsrv(2,0,1));
            nativeEmit(native,armCmpImm(1,64));
            nativeEmit(native,armCsel(0,2,31,RangeLO));
        } else {
            // Right by n is (z >> n) | (z << (bits - n)) on the zero-extended bits; left by n is right by bits - n.
            if (bits < 64 && isSigned) nativeEmit(native,armUbfx(0,0,bits));
            nativeConstant(native,3,(uint64_t)bits);
            nativeEmit(native,armUdiv(9,1,3));
            nativeEmit(native,armMsub(1,9,3,1));
            if (which == BuiltinRotatedLeft) nativeEmit(native,armSub(1,3,1));
            nativeEmit(native,armLsrv(2,0,1));
            nativeEmit(native,armSub(9,3,1));
            nativeEmit(native,armLslv(9,0,9));
            nativeEmit(native,armOrr(0,2,9));
        }
    }
    // Back to the width: what lies past it is dropped.
    if (bits < 64 && !(which == BuiltinShiftedRight)) nativeEmit(native,isSigned ? armSbfx(0,0,bits) : armUbfx(0,0,bits));
    return type;
}

static RangeNode *nativeCallOf(Native *native, RangeNode *call)
{
    RangeNode *callee = call->a;
    RangeFacts *facts = callee ? found(native->key,callee) : NULL;
    RangeNode *target = facts ? facts->resolvedDeclaration : NULL, *key = facts ? facts->specialization : NULL;
    int form = callForm(target);
    if (form == CallClosure) return nativeCallClosure(native,call,target);
    if (form == CallConstruct) return nativeConstruct(native,call,found(native->key,call)->type,call->items,call->itemCount,0);
    if (form == CallCase) return nativeVariant(native,call,found(native->key,call)->type,target,call->items,call->itemCount,0);
    if (form != CallFunction) { nativeMissing(native,call,"native call target is not implemented"); return NULL; }
    if (nativeInlined(target) || nativeSmall(native,target,key)) {
        size_t hidden = native->hiddenCount;
        RangeNode *type = nativeInline(native,call,target,key);
        native->hiddenCount = hidden; /* an input that failed left its own */
        return type;
    }
    RangeBuiltin which = target->flags & RangeFlagBuiltin ? builtinOf(target) : BuiltinNone;
    if (which != BuiltinNone && call->itemCount != target->itemCount) {
        nativeMissing(native,call,"native calls to builtin function '%s' with a filled slot are not implemented",target->name);
        return NULL;
    }
    if (which >= BuiltinAnd && which <= BuiltinRotatedRight) return nativeBits(native,call,target,which);
    if (which == BuiltinVolatileLoad || which == BuiltinVolatileStore)
        return nativeVolatile(native,call,which == BuiltinVolatileStore);
    if (which == BuiltinPrint || which == BuiltinWarning || which == BuiltinDiagnostic) {
        nativeEffect(native,call,target);
        return NULL;
    }
    if (which == BuiltinArgumentCount || which == BuiltinArgument)
        return nativeStartWord(native,call,target);
    if (which == BuiltinByteRegion || which == BuiltinByteStorage)
        return nativeByteRegion(native,call,which == BuiltinByteStorage);
    // The text of the program's GPU code, in the executable as a literal's bytes are.
    if (which == BuiltinMetalSource) {
        RangeNode *output = found(native->key,call)->type;
        if (!native->typer->metal || !output || !bytesType(output)) { nativeMissing(native,call,"the program's GPU code was not written"); return NULL; }
        RangeValue text = {.kind=ValueText,.type=output,.text=native->typer->metal,.length=native->typer->metalLength};
        nativeKnownValue(native,&text,output,call);
        return output;
    }
    if ((target->flags & RangeFlagBuiltin) && appliesBuiltin(target,BuiltinMetal)) {
        nativeMissing(native,call,"'%s' has a value only in GPU code",target->name);
        return NULL;
    }
    RangeNode *self = NULL;
    int hasSelf = 0;
    size_t unpackedSelf = callee->kind == RangeNodeMemberAccess ? nativeUnpackedName(native,callee->a) : 0;
    if (callee->kind == RangeNodeMemberAccess) {
        int frameSlot = 0;
        self = nativeAddress(native,callee->a,&frameSlot);
        if (!self) return NULL;
        // A receiver the method only reads is its value now, whatever an argument then writes.
        if (!changesReceiver(native->typer,target,key) && nativeWrites(native,callee->a,call)) nativeHoldReceiver(native,self,frameSlot,call);
        nativeSave(native,0);
        hasSelf = 1;
    } else if (target->typeName) {
        // A sibling call inside a method acts on the same receiver.
        if (!native->owner) { nativeMissing(native,call,"method '%s' called without a receiver",target->name); return NULL; }
        nativeSelfAddress(native);
        // As with a receiver that is written: one the method only reads is its value now.
        if (!changesReceiver(native->typer,target,key) && nativeWrites(native,callee,call)) nativeHoldReceiver(native,native->self,0,call);
        nativeSave(native,0);
        self = native->self;
        hasSelf = 1;
    }
    if (which == BuiltinByte && hasSelf && bytesType(self)) {
        // One byte, zero-extended; the index is checked against the count,
        // unless the loop around proved it inside (nativeProvenIndex).
        RangeNode *position = call->items[0]->a;
        int inside = native->provenBytes && position->kind == RangeNodeName && callee->kind == RangeNodeMemberAccess
            && callee->a->kind == RangeNodeName && found(native->key,position)->resolvedDeclaration == native->provenIndex
            && found(native->key,callee->a)->resolvedDeclaration == native->provenBytes
            && !found(native->key,position)->lowered && !found(native->key,callee->a)->lowered;
        if (!nativeExpression(native,position)) return NULL;
        nativeRestore(native,1);
        if (!inside) {
            nativeEmit(native,armLdr(2,1,8));
            nativeEmit(native,armCmp(0,2));
            nativeTrap(native,armBcond(RangeHS,0),call,"byte index is outside the bytes");
        }
        nativeEmit(native,armLdr(1,1,0));
        nativeEmit(native,armLdrbIndexed(0,1,0));
        native->resultTemp = -1;
        return found(key,target)->type;
    }
    if ((target->flags & RangeFlagExtern) && !(target->flags & RangeFlagBuiltin)) return nativeExternCall(native,call,target);
    if (target->flags & (RangeFlagBuiltin | RangeFlagExtern)) {
        if ((which != BuiltinResize && which != BuiltinRead && which != BuiltinWrite) || !hasSelf) {
            nativeMissing(native,call,"native calls to builtin function '%s' are not implemented",target->name);
            return NULL;
        }
        NativeSlots slots;
        if (which == BuiltinRead && !nativeSlotsOf(native,self,call,&slots)) return NULL; /* reported */
        if (which == BuiltinRead && !nativePartitioned(slots.element)) {
            // read(at:): the receiver stays held while the position is computed.
            if (!nativeExpression(native,call->items[0]->a)) return NULL;
            nativeEmit(native,armMov(3,0));
            nativeRestore(native,1);
            // element(at:), which for … in calls, has asked for the count itself: the slots are enough.
            nativeLoadSlots(native,&slots,!native->function || !appliesBuiltin(native->function,BuiltinIteration));
            nativeSlotAddress(native,&slots,call);
            RangeNode *element = slots.element;
            if (element->scalarBits) { nativeLoadScalar(native,0,0,0,element); native->resultTemp = -1; return element; }
            int32_t copy = nativeReserve(native,element->size ? element->size : 1,element->alignment);
            nativeFrameAddress(native,1,copy);
            nativeCopyValue(native,1,0,element,1);
            nativeTrackTemp(native,copy,element);
            nativeFrameAddress(native,0,copy);
            return element;
        }
        // The other slot primitives find the receiver's address on the stack.
        nativeRestore(native,9);
        nativeEmit(native,armPush(9));
        return nativeSlotCall(native,call,which,self);
    }
    size_t registers = call->itemCount + (size_t)hasSelf;
    if (registers > 8) { nativeMissing(native,call,"calls with more than 8 arguments are not implemented"); return NULL; }
    uint64_t shape;
    RangeNode **inputs = nativeInputs(native,target,call,&shape);
    for (size_t i = 0; i < call->itemCount; ++i) {
        RangeNode *value = call->items[i]->a;
        if (inputs[i] && (inputs[i]->flags & RangeFlagBinding)) {
            // `$amount`: the address of the state's cell is the argument.
            int frameSlot = 0;
            if (value->kind != RangeNodeBindingArgument || !nativeAddress(native,value->a,&frameSlot)) return NULL;
        } else {
            // An argument is its value where it is written: a later argument that writes its place does not change it.
            RangeNode *type = nativeExpression(native,value);
            if (!type) return NULL;
            if (nativeLaterWrites(native,value,call,i + 1)) nativeHold(native,type,value);
        }
        nativeSave(native,0);
    }
    // A receiver the method changes is as its arguments left it.
    if (unpackedSelf && changesReceiver(native->typer,target,key) && nativeLaterWrites(native,callee->a,call,0))
        nativeMaterialize(native,&native->slots[unpackedSelf - 1]);
    RangeNode *output = found(key,target)->type;
    int outputKind = output ? nativeKind(native,output,call) : NativeNone;
    int32_t result = 0;
    if (outputKind == NativeAggregate) result = nativeReserve(native,output->size ? output->size : 1,output->alignment);
    for (size_t i = registers; i-- > 0;) nativeRestore(native,(int)i);
    if (result) nativeFrameAddress(native,8,result);
    nativeCallFunction(native,target,key,self,shape);
    if (unpackedSelf && changesReceiver(native->typer,target,key)) nativeUnpackAgain(native,unpackedSelf);
    native->resultTemp = -1;
    if (result) { nativeTrackTemp(native,result,output); nativeFrameAddress(native,0,result); }
    return output;
}

/* A call, then what it wrote: a method that changes its receiver wrote the
 * receiver, and a function that writes its binding parameter wrote the state
 * passed with $, so the kept derived members that read them are out of date.
 * The callee marks what the types it writes in derive; the caller, here,
 * what holds the place. */
static void nativeMarkCall(Native *native, RangeNode *call, int keep)
{
    RangeNode *callee = call->a;
    RangeFacts *facts = callee ? found(native->key,callee) : NULL;
    RangeNode *target = facts ? facts->resolvedDeclaration : NULL;
    if (!target || target->kind != RangeNodeFunction) return;
    if (callee->kind == RangeNodeMemberAccess && changesReceiver(native->typer,target,facts->specialization)) nativeMark(native,callee->a,keep);
    uint64_t shape;
    RangeNode **inputs = nativeInputs(native,target,call,&shape);
    for (size_t i = 0; i < call->itemCount; ++i) {
        RangeNode *value = call->items[i]->a;
        if (value && value->kind == RangeNodeBindingArgument && inputs[i] && inputs[i]->kind == RangeNodeParameter
            && changesBinding(native->typer,target,facts->specialization,inputs[i]))
            nativeMark(native,value->a,keep);
    }
}

static RangeNode *nativeCall(Native *native, RangeNode *call)
{
    RangeNode *result = nativeCallOf(native,call);
    nativeMarkCall(native,call,1);
    return result;
}

/* A derived value computed from its expression: a member's on the receiver
 * `context` holds, a construction as a member's default is built. */
static RangeNode *nativeDerivedValue(Native *native, RangeNode *at, RangeNode *derived, NativeContext context)
{
    RangeNode *value = declarationValue(context.key,derived), *type = found(context.key,derived)->type;
    if (value != derived) return nativeRegion(native,at,NULL,type,&context,NULL,value,native->slotCount);
    // `derived corner: Point(x: width)` constructs, as a member's default does.
    NativeContext caller = nativeUse(native,context);
    size_t serial = native->serial;
    native->serial = ++native->serials;
    RangeNode *built = nativeConstruct(native,derived,type,derived->items,derived->itemCount,0);
    native->serial = serial;
    nativeUse(native,caller);
    return built;
}


/* Compiled with --trace-derived, a kept result just computed, its value in
 * x0, writes "File.range:line:column: computed name" to standard error,
 * located at its declaration by the file's name, so a test sees when a result is computed without an
 * effect in the derived value. */
static void nativeTraceDerived(Native *native, RangeNode *derived)
{
    if (!native->tracing) return;
    char line[512];
    const char *file = strrchr(derived->path,'/');
    snprintf(line,sizeof(line),"%s:%d:%d: computed %s\n",file ? file + 1 : derived->path,derived->line,derived->column,derived->name);
    nativeEmit(native,armPush(0));
    nativeWriteText(native,2,rangeArenaIntern(native->report->arena,line,strlen(line)),strlen(line));
    nativeEmit(native,armPop(0));
}

/* A derived value where it is read: a member's on its receiver, whose
 * address is in x0 when `receiver` is its type, else the running method's;
 * a local's in the running body. Its value is left as an expression's: a
 * scalar in x0, or an aggregate's address.
 *
 * A member that keeps its result (see the typer) holds it in the receiver,
 * followed by a mark: 1 while the result is current. A read computes the
 * result only when the mark is 0, then keeps it and sets the mark; a write
 * to a state the member reads clears the mark where the write is compiled.
 * Compiled with --check-derived, every read computes the result, and a
 * kept one that differs from it traps. */
static RangeNode *nativeDerived(Native *native, RangeNode *at, RangeNode *derived, RangeNode *receiver)
{
    if (!derived->owner) {
        RangeNode *value = declarationValue(native->key,derived), *type = found(native->key,derived)->type;
        NativeSlot *slot = nativeSlotOf(native,derived);
        int32_t result = slot ? slot->offset : 0, mark = slot ? slot->mark : 0;
        size_t current = 0, temps = native->tempCount;
        // A local that keeps its result holds it and its mark in the frame.
        if (mark && !native->checking) {
            nativeLoad(native,10,mark);
            current = nativeEmit(native,armCbnz(10,0));
        }
        RangeNode *built = value == derived ? nativeConstruct(native,derived,type,derived->items,derived->itemCount,0) : nativeExpression(native,value);
        if (!mark || !built) return built;
        nativeTraceDerived(native,derived);
        int scalar = nativeKind(native,type,at) == NativeScalar;
        if (native->checking && compares(native->typer,type)) {
            long computed = native->resultTemp;
            nativeEmit(native,armPush(0));
            nativeLoad(native,10,mark);
            size_t stale = nativeEmit(native,armCbz(10,0));
            if (scalar) nativeLoad(native,1,result);
            else nativeFrameAddress(native,1,result);
            nativeEquals(native,type);
            nativeTrap(native,armCbz(0,0),at,"the result '%s' keeps is out of date: a write to what it reads did not mark it",derived->name);
            nativeBranchHere(native,stale,armCbz(10,0));
            nativeEmit(native,armPop(0));
            native->resultTemp = computed;
        }
        if (scalar) nativeStore(native,0,result);
        else {
            int moved = nativeTakeTemp(native);
            if (nativeSharesSlots(type)) {
                nativeEmit(native,armPush(0));
                nativeFrameAddress(native,0,result);
                nativeRelease(native,type);
                nativeEmit(native,armPop(0));
            }
            nativeFrameAddress(native,1,result);
            nativeCopyValue(native,1,0,type,!moved);
        }
        nativeReleaseTemps(native,temps);
        nativeConstant(native,10,1);
        nativeStore(native,10,mark);
        if (current) nativeBranchHere(native,current,armCbnz(10,0));
        if (scalar) nativeLoad(native,0,result);
        else nativeFrameAddress(native,0,result);
        native->resultTemp = -1;
        return type;
    }
    size_t depth = 0;
    for (NativeRegion *region = native->region; region; region = region->outer) ++depth;
    if (depth > 64) { nativeMissing(native,at,"'%s' is derived through too many values to compile",derived->name); return NULL; }
    NativeContext context = {.owner=derived->owner,.self=receiver,.selfSlot=0};
    if (receiver) {
        context.selfSlot = nativeReserve(native,8,8);
        nativeStore(native,0,context.selfSlot);
    } else if (native->owner == derived->owner && native->selfSlot) {
        context.self = native->self;
        context.selfSlot = native->selfSlot;
    } else { nativeMissing(native,at,"'%s' is read without an instance to compute it on",derived->name); return NULL; }
    context.key = keyOf(derived->owner,context.self);
    RangeNode *self = context.self;
    size_t index = self && self->resolvedDeclaration == derived->owner ? nativeMemberIndex(derived->owner,derived) : SIZE_MAX;
    if (index == SIZE_MAX || !self->memberOffsets || self->memberOffsets[index] == SIZE_MAX)
        return nativeDerivedValue(native,at,derived,context);
    RangeNode *type = self->memberTypes[index];
    size_t offset = self->memberOffsets[index], mark = offset + type->size, current = 0;
    int scalar = nativeKind(native,type,at) == NativeScalar;
    // A stored result from another implementation is stale even when
    // none of its inputs changed. Zero still means invalidated by a write.
    uint32_t valid = native->liveEntry ? armBcond(RangeEQ,0) : armCbnz(10,0);
    if (!native->checking) {
        if (native->liveEntry) rangeCallImport(&native->machine,"_rangeLiveGeneration");
        nativeLoad(native,9,context.selfSlot);
        nativeAddOffset(native,9,9,mark);
        nativeEmit(native,armLoadSized(1,0,10,9,0));
        if (native->liveEntry) nativeEmit(native,armCmp(10,0));
        current = nativeEmit(native,valid);
    }
    size_t temps = native->tempCount;
    if (!nativeDerivedValue(native,at,derived,context)) return NULL;
    nativeTraceDerived(native,derived);
    if (native->checking && compares(native->typer,type)) {
        // The result just computed against the one kept, when the mark says it is current.
        long result = native->resultTemp;
        nativeEmit(native,armPush(0));
        nativeLoad(native,9,context.selfSlot);
        nativeAddOffset(native,9,9,mark);
        nativeEmit(native,armLoadSized(1,0,10,9,0));
        size_t stale = nativeEmit(native,armCbz(10,0));
        nativeLoad(native,1,context.selfSlot);
        if (scalar) nativeLoadScalar(native,1,1,offset,type);
        else nativeAddOffset(native,1,1,offset);
        nativeEquals(native,type);
        nativeTrap(native,armCbz(0,0),at,"the result '%s' keeps is out of date: a write to what it reads did not mark it",derived->name);
        nativeBranchHere(native,stale,armCbz(10,0));
        nativeEmit(native,armPop(0));
        native->resultTemp = result;
    }
    if (scalar) {
        nativeLoad(native,1,context.selfSlot);
        nativeStoreScalar(native,0,1,offset,type);
    } else {
        // The result kept before ends; the new one moves in, or is copied.
        int moved = nativeTakeTemp(native);
        if (nativeSharesSlots(type)) {
            nativeEmit(native,armPush(0));
            nativeLoad(native,0,context.selfSlot);
            nativeAddOffset(native,0,0,offset);
            nativeRelease(native,type);
            nativeEmit(native,armPop(0));
        }
        nativeLoad(native,1,context.selfSlot);
        nativeAddOffset(native,1,1,offset);
        nativeCopyValue(native,1,0,type,!moved);
    }
    nativeReleaseTemps(native,temps);
    if (native->liveEntry) rangeCallImport(&native->machine,"_rangeLiveGeneration");
    nativeLoad(native,9,context.selfSlot);
    nativeAddOffset(native,9,9,mark);
    if (!native->liveEntry) nativeConstant(native,10,1);
    nativeEmit(native,armStoreSized(1,native->liveEntry ? 0 : 10,9,0));
    if (current) nativeBranchHere(native,current,valid);
    nativeLoad(native,0,context.selfSlot);
    if (scalar) nativeLoadScalar(native,0,0,offset,type);
    else nativeAddOffset(native,0,0,offset);
    native->resultTemp = -1;
    return type;
}

/* x0 holds the address of a value of `type` whose `member` is written: the
 * derived members of the value that keep a result read from it are out of date. */
static void nativeMarkMember(Native *native, RangeNode *type, RangeNode *member)
{
    if (!type || !type->memberFeeds || !member || !(member->found & RangeFlagFeeds)) return;
    RangeNode *declaration = type->resolvedDeclaration;
    size_t count = declaration->itemCount, index = nativeMemberIndex(declaration,member);
    for (size_t i = 0; index != SIZE_MAX && i < count; ++i) {
        if (!type->memberFeeds[i * count + index] || type->memberOffsets[i] == SIZE_MAX) continue;
        nativeAddOffset(native,9,0,type->memberOffsets[i] + type->memberTypes[i]->size);
        nativeEmit(native,armStoreSized(1,31,9,0));
    }
}

/* A binding member at x0 holds its owner's cell's address: the place it
 * reads and writes, a value of the type it binds, at its own size. */
static RangeNode *nativeThroughBinding(Native *native, RangeNode *receiver, RangeNode *binding)
{
    nativeEmit(native,armLdr(0,0,0));
    return memberTypeIn(native->typer,receiver,binding);
}

/* A computed value where its address is needed: a scalar kept in a frame slot. */
static RangeNode *nativeDerivedPlace(Native *native, RangeNode *at, RangeNode *type, int *frameSlot)
{
    if (!type || nativeKind(native,type,at) != NativeScalar) return type;
    int32_t temporary = nativeReserve(native,8,8);
    nativeStore(native,0,temporary);
    nativeFrameAddress(native,0,temporary);
    *frameSlot = 1;
    return type;
}

/* The address of what an expression reads, before any narrowing, in x0, and
 * its type. A scalar local's address is its frame slot (*frameSlot = 1: it
 * holds a full register). Other values that are not places are materialized
 * into a temporary. */
static RangeNode *nativePlainAddress(Native *native, RangeNode *expr, int *frameSlot)
{
    *frameSlot = 0;
    // Marking follows the path of the place written, and nothing computed along it.
    int marking = native->marking;
    native->marking = 0;
    // A form that runs as what typing lowered it to is no place: it is materialized below.
    RangeFacts *facts = found(native->key,expr);
    if (facts->found & RangeFlagTypeName) {
        // The type in Folder.home(): the function runs with no value, and reads none.
        nativeEmit(native,armMovz(0,0,0));
        native->resultTemp = -1;
        return facts->type;
    }
    RangeNodeKind kind = facts->lowered ? facts->lowered->kind : expr->kind;
    if (kind == RangeNodeName && facts->resolvedDeclaration && facts->resolvedDeclaration->kind == RangeNodeDerived)
        return nativeDerivedPlace(native,expr,nativeDerived(native,expr,facts->resolvedDeclaration,NULL),frameSlot);
    if (kind == RangeNodeName) {
        RangeNode *declaration = facts->resolvedDeclaration;
        if (declaration && native->function && declaration == native->function->receiver && native->owner) {
            // The receiver, whose address the method holds.
            nativeSelfAddress(native);
            return native->self;
        }
        NativeSlot *slot = nativeSlotOf(native,declaration);
        if (slot && slot->through) {
            // A binding parameter: the cell of the state it was passed.
            nativeLoad(native,0,slot->offset);
            return slot->type;
        }
        if (slot && !slot->offset) {
            // A known value, filled in where its address is needed.
            nativeKnownValue(native,slot->known,slot->type,expr);
            if (!slot->type->scalarBits) return slot->type;
            int32_t temporary = nativeReserve(native,8,8);
            nativeStore(native,0,temporary);
            nativeFrameAddress(native,0,temporary);
            *frameSlot = 1;
            return slot->type;
        }
        if (slot && slot->unpacked) {
            // An unpacked construct: its members copied into its frame slot, which is the address.
            nativeMaterialize(native,slot);
            return slot->type;
        }
        if (slot && slot->reg) {
            // A local in a register has no address: only a copy of its value is read here.
            nativeStore(native,slot->reg,slot->offset);
            nativeFrameAddress(native,0,slot->offset);
            *frameSlot = 1;
            return slot->type;
        }
        if (slot) {
            nativeFrameAddress(native,0,slot->offset);
            *frameSlot = slot->type && slot->type->scalarBits && !slot->packed;
            return slot->type;
        }
        size_t index = native->owner && native->owner->kind == RangeNodeConstruct ? nativeMemberIndex(native->owner,declaration) : SIZE_MAX;
        if (index != SIZE_MAX && bytesType(native->self) && declaration->kind == RangeNodeLet
            && facts->type == native->self) {
            nativeSelfAddress(native);
            return native->self;
        }
        if (index != SIZE_MAX && native->self->memberOffsets && native->self->memberOffsets[index] != SIZE_MAX) {
            nativeSelfAddress(native);
            if (marking) nativeMarkMember(native,native->self,declaration);
            nativeAddOffset(native,0,0,native->self->memberOffsets[index]);
            if (declaration->kind == RangeNodeBinding) return nativeThroughBinding(native,native->self,declaration);
            return native->self->memberTypes[index];
        }
        if (declaration && (declaration->flags & RangeFlagMany)) {
            nativeMissing(native,expr,"'%s' holds @many storage, not a value",expr->name);
            return NULL;
        }
        nativeMissing(native,expr,"native access to '%s' is not implemented",expr->name);
        return NULL;
    }
    RangeNode *member = facts->resolvedDeclaration;
    if (kind == RangeNodeMemberAccess && !(member && (member->kind == RangeNodeEnumCase || member->kind == RangeNodeEnum))) {
        int innerSlot = 0;
        native->marking = marking;
        RangeNode *receiver = nativeAddress(native,expr->a,&innerSlot);
        native->marking = 0;
        if (!receiver) return NULL;
        if (member && member->kind == RangeNodeDerived) return nativeDerivedPlace(native,expr,nativeDerived(native,expr,member,receiver),frameSlot);
        if (bytesType(receiver) && isBuiltin(member,BuiltinCount)) {
            // The byte count is the second word of the bytes.
            nativeEmit(native,armAddImm(0,0,8));
            return facts->type;
        }
        if (bytesType(receiver) && member && member->kind == RangeNodeLet && facts->type == receiver) return receiver;
        size_t index = nativeMemberIndex(receiver->resolvedDeclaration,member);
        if (index == SIZE_MAX || !receiver->memberOffsets || receiver->memberOffsets[index] == SIZE_MAX) {
            nativeMissing(native,expr,"native access to member '%s' is not implemented",expr->name);
            return NULL;
        }
        if (marking) nativeMarkMember(native,receiver,member);
        nativeAddOffset(native,0,0,receiver->memberOffsets[index]);
        if (member->kind == RangeNodeBinding) return nativeThroughBinding(native,receiver,member);
        return receiver->memberTypes[index];
    }
    RangeNode *type = nativeExpression(native,expr);
    if (!type || nativeKind(native,type,expr) != NativeScalar) return type;
    int32_t temporary = nativeReserve(native,8,8);
    nativeStore(native,0,temporary);
    nativeFrameAddress(native,0,temporary);
    *frameSlot = 1;
    return type;
}

/* The address of an expression in x0, and its type: a narrowed read's is its
 * payload's, the field of the present case it goes through, read with no
 * check. */
static RangeNode *nativeAddress(Native *native, RangeNode *expr, int *frameSlot)
{
    native->resultTemp = -1; /* a name is a place, whatever was made before it */
    RangeNode *optional = nativePlainAddress(native,expr,frameSlot);
    RangeNode *present = found(native->key,expr)->narrowed;
    if (!optional || !present) return optional;
    *frameSlot = 0;
    size_t field = nativeFirstField(optional->resolvedDeclaration,present);
    if (!optional->memberOffsets || optional->memberOffsets[field] == SIZE_MAX) {
        nativeMissing(native,expr,"native access to the narrowed payload is not implemented");
        return NULL;
    }
    nativeAddOffset(native,0,0,optional->memberOffsets[field]);
    if (optional->memberBoxed && optional->memberBoxed[field]) {
        // The field holds its block; the value starts after the block's header.
        nativeEmit(native,armLdr(0,0,0));
        nativeEmit(native,armAddImm(0,0,16));
    }
    return optional->memberTypes[field];
}

/* The place `place` names was just written: each value along its path marks
 * the results it keeps that read the member written in it. A path is names
 * and members, so finding its addresses again runs nothing. With `keep`,
 * x0 is left as it was. */
static void nativeMark(Native *native, RangeNode *place, int keep)
{
    int feeds = 0;
    RangeNode *step = place;
    for (; step && step->kind == RangeNodeMemberAccess; step = step->a) {
        RangeNode *member = found(native->key,step)->resolvedDeclaration;
        feeds |= member && (member->found & RangeFlagFeeds);
    }
    if (!step || step->kind != RangeNodeName) return;
    RangeNode *root = found(native->key,step)->resolvedDeclaration;
    // The local derived values that keep a result read from the local written.
    for (size_t i = 0; root && i < native->slotCount; ++i)
        for (size_t r = 0; native->slots[i].mark && r < native->slots[i].readCount; ++r)
            if (native->slots[i].reads[r] == root) { nativeStore(native,31,native->slots[i].mark); break; }
    feeds |= root && (root->found & RangeFlagFeeds);
    if (!feeds) return;
    long result = native->resultTemp;
    int frameSlot = 0;
    if (keep) nativeEmit(native,armPush(0));
    native->marking = 1;
    (void)nativeAddress(native,place,&frameSlot);
    native->marking = 0;
    if (keep) nativeEmit(native,armPop(0));
    native->resultTemp = result;
}

/* Load the value at an address produced by nativeAddress: scalars into x0. */
static RangeNode *nativeLoadPlace(Native *native, RangeNode *type, int frameSlot, RangeNode *at)
{
    int kind = nativeKind(native,type,at);
    if (kind == NativeScalar) {
        if (frameSlot) nativeEmit(native,armLdr(0,0,0));
        else nativeLoadScalar(native,0,0,0,type);
    }
    return kind == NativeNone ? NULL : type;
}

static RangeNode *nativeExpressionValue(Native *, RangeNode *);

/* The value in x0, of `actual`, promoted to `optional`, an optional or a
 * macro's values: the case holding it, in a temporary. */
static RangeNode *nativePromote(Native *native, RangeNode *at, RangeNode *optional, RangeNode *actual)
{
    RangeNode *present = wrappingCase(native->typer,optional,actual);
    if (!present || nativeKind(native,optional,at) != NativeAggregate) return NULL;
    RangeNode *wrapped = optionalWrapped(native->typer,optional,NULL);
    if (wrapped && wrapped != actual && macroUnion(wrapped) && wrappingCase(native->typer,wrapped,actual)
        && !nativePromote(native,at,wrapped,actual)) return NULL;
    int moved = nativeTakeTemp(native);
    nativeSave(native,0);
    int32_t destination = nativeReserve(native,optional->size,optional->alignment);
    nativeFrameAddress(native,0,destination);
    nativeZero(native,0,optional->size);
    nativeConstant(native,1,(uint64_t)present->integer);
    nativeEmit(native,armStoreSized((size_t)optional->variantTag,1,0,0));
    nativeRestore(native,0);
    nativeStoreField(native,at,optional,nativeFirstField(optional->resolvedDeclaration,present),destination,moved);
    nativeTrackTemp(native,destination,optional);
    nativeFrameAddress(native,0,destination);
    return optional;
}

/* A value known before run is emitted as it is, unless it holds blocks
 * and a place holds it already. Otherwise what typing lowered an expression
 * to, if anything, is compiled in its place, and a promoted value becomes
 * the present case holding it. Only a call, construction, switch
 * expression, slot read, known value holding blocks, or promotion produces
 * a temporary; any other expression reports none, whatever its operands
 * left behind. */
static RangeNode *nativeExpression(Native *native, RangeNode *expr)
{
    RangeFacts *facts = expr ? found(native->key,expr) : NULL;
    RangeNode *runs = facts && facts->lowered ? facts->lowered : expr, *known = facts ? facts->promoted ? facts->promoted : facts->type : NULL;
    RangeValue value;
    int builds = nativeKnown(native,expr,&value) ? nativeBuilds(native,&value,known,expr) : 0;
    if (builds == 1 || (builds == 2 && runs->kind != RangeNodeName && runs->kind != RangeNodeMemberAccess)) {
        nativeKnownValue(native,&value,known,expr);
        return known;
    }
    RangeNode *type = nativeExpressionValue(native,runs);
    RangeNode *resolved = runs ? found(native->key,runs)->resolvedDeclaration : NULL;
    int construction = runs && (runs->kind == RangeNodeCall || runs->kind == RangeNodeSwitch || runs->kind == RangeNodeBlock);
    if (!runs || (!construction && !(resolved && resolved->kind == RangeNodeEnumCase))) native->resultTemp = -1;
    return type && facts->promoted ? nativePromote(native,expr,facts->promoted,type) : type;
}

/* `a + b` on bytes (x0, x1 = their addresses): a new block holding a's bytes
 * then b's, [references = 1][count][bytes], in a temporary that owns it. */
static RangeNode *nativeJoin(Native *native, RangeNode *at, RangeNode *type)
{
    nativeEmit(native,armPush(0));            /* left: [sp + 16] */
    nativeEmit(native,armPush(1));            /* right: [sp] */
    nativeEmit(native,armLdr(2,0,8));
    nativeEmit(native,armLdr(3,1,8));
    nativeEmit(native,armAdds(0,2,3));
    nativeTrap(native,armBcond(RangeHS,0),at,"joined bytes exceed addressable memory");
    nativeEmit(native,armAddImm(0,0,16));
    rangeCallImport(&native->machine,"_malloc");
    nativeTrap(native,armCbz(0,0),at,"could not allocate storage for joined bytes");
    nativeEmit(native,armPush(0));            /* block: [sp]; right: [sp + 16]; left: [sp + 32] */
    nativeEmit(native,armMovz(9,1,0));
    nativeEmit(native,armStr(9,0,0));         /* one reference */
    nativeEmit(native,armLdr(1,31,32));
    nativeEmit(native,armLdr(2,1,8));
    nativeEmit(native,armLdr(3,31,16));
    nativeEmit(native,armLdr(3,3,8));
    nativeEmit(native,armAdd(9,2,3));
    nativeEmit(native,armStr(9,0,8));         /* the count */
    nativeEmit(native,armAddImm(0,0,16));
    nativeEmit(native,armLdr(1,1,0));
    rangeCallImport(&native->machine,"_memcpy");
    nativeEmit(native,armLdr(0,31,0));
    nativeEmit(native,armAddImm(0,0,16));
    nativeEmit(native,armLdr(1,31,32));
    nativeEmit(native,armLdr(2,1,8));
    nativeEmit(native,armAdd(0,0,2));
    nativeEmit(native,armLdr(1,31,16));
    nativeEmit(native,armLdr(2,1,8));
    nativeEmit(native,armLdr(1,1,0));
    rangeCallImport(&native->machine,"_memcpy");
    nativeEmit(native,armPop(0));             /* the block */
    nativeEmit(native,armAddImm(31,31,32));
    int32_t value = nativeReserve(native,type->size,type->alignment);
    nativeFrameAddress(native,1,value);
    nativeEmit(native,armAddImm(2,0,16));
    nativeEmit(native,armStr(2,1,0));
    nativeEmit(native,armLdr(2,0,8));
    nativeEmit(native,armStr(2,1,8));
    nativeEmit(native,armStr(0,1,16));
    nativeTrackTemp(native,value,type);
    nativeFrameAddress(native,0,value);
    return type;
}

/* x0 holds the address of the next piece of an interpolated string, bytes
 * as every piece is: the string so far, kept at `joined`, becomes the two
 * joined. */
static void nativeJoinPiece(Native *native, RangeNode *at, RangeNode *type, int32_t joined, size_t *pieces)
{
    if ((*pieces)++) {
        nativeEmit(native,armMov(1,0));
        nativeLoad(native,0,joined);
        nativeJoin(native,at,type);
    }
    nativeStore(native,0,joined);
}

/* `"\(count) items"` with a value known only at run: the string is built
 * piece by piece, each joined to those before it. A literal part and a
 * value known before run are text in the executable, runs of them one
 * piece; an integer or a float is written as print writes it, a case
 * without payloads as its name, a string as its bytes. */
static RangeNode *nativeInterpolation(Native *native, RangeNode *expr, RangeNode *type)
{
    int32_t joined = nativeReserve(native,8,8);
    size_t pieces = 0, length = 0, capacity = 64;
    int framed = 0; /* the only piece so far is a number's text, in this frame */
    char *known = malloc(capacity);
    if (!known) abort();
    EvalFrame root;
    Eval eval = nativeEval(native,&root);
    for (size_t i = 0; i <= expr->itemCount; ++i) {
        RangeNode *part = i < expr->itemCount ? expr->items[i] : NULL;
        const char *piece = part && (part->flags & RangeFlagLiteral) ? part->name : NULL;
        size_t size = piece ? (size_t)part->integer : 0;
        RangeValue written;
        if (part && !piece && nativeKnown(native,part->a,&written) && evalWrite(&eval,written,part->a,&piece,&size) != EvalNormal) piece = NULL;
        if (piece) {
            while (length + size > capacity) if (!(known = realloc(known,capacity *= 2))) abort();
            memcpy(known + length,piece,size);
            length += size;
            continue;
        }
        // The text known so far; after a lone number, an empty one, so the
        // result owns its bytes.
        if (length || (!part && (!pieces || framed))) {
            RangeValue text = {.kind=ValueText,.text=rangeArenaIntern(native->report->arena,known,length),.length=length};
            nativeKnownValue(native,&text,type,expr);
            nativeJoinPiece(native,expr,type,joined,&pieces);
            length = 0; framed = 0;
        }
        if (!part) break;
        RangeNode *value = nativeExpression(native,part->a);
        if (!value) { free(known); return NULL; }
        framed = 0;
        if (bytesType(value)) {
            // The first piece is its value now, whatever a later one writes.
            if (!pieces && i + 1 < expr->itemCount) nativeHold(native,value,part->a);
        } else if (value->scalarBits) {
            int32_t text = nativeReserve(native,type->size,type->alignment);
            if (isEnum(value)) {
                RangeNode *declaration = value->resolvedDeclaration;
                nativeEmit(native,armMov(9,0));
                nativeFrameAddress(native,0,text);
                for (size_t c = 0; c < declaration->itemCount; ++c) {
                    RangeNode *entry = declaration->items[c];
                    if (entry->kind != RangeNodeEnumCase) continue;
                    nativeConstant(native,10,(uint64_t)entry->integer);
                    nativeEmit(native,armCmp(9,10));
                    size_t skip = nativeEmit(native,armBcond(RangeNE,0));
                    NativeText name = {.at=nativeEmit(native,armAdr(1,0)),.bytes=entry->name,.length=strlen(entry->name)};
                    NATIVE_PUSH(native->texts,native->textCount,native->textCapacity,name);
                    nativeConstant(native,2,name.length);
                    nativeBranchHere(native,skip,armBcond(RangeNE,0));
                }
                nativeLiveBytes(native);
            } else {
                int32_t buffer = nativeReserve(native,value->scalarFloat ? 64 : 32,8);
                nativeFrameAddress(native,1,buffer);
                nativeCallHelper(native,NULL,value->scalarFloat ? (value->scalarBits == 64 ? NativeTextFloat64 : NativeTextFloat32)
                    : value->scalarSigned ? NativeTextSigned : NativeTextUnsigned);
                nativeEmit(native,armMov(2,1));
                nativeEmit(native,armMov(1,0));
                nativeFrameAddress(native,0,text);
                framed = !pieces;
            }
            nativeEmit(native,armStr(1,0,0));
            nativeEmit(native,armStr(2,0,8));
            nativeEmit(native,armStr(31,0,16));
        } else {
            char name[160]; describeType(name,sizeof(name),value);
            nativeMissing(native,part->a,"interpolating %s is not implemented",name);
            free(known);
            return NULL;
        }
        nativeJoinPiece(native,expr,type,joined,&pieces);
    }
    free(known);
    nativeLoad(native,0,joined);
    return type;
}

/* A leaf, compiled as written in either mode: a string literal,
 * but a string with interpolated values, which is built at run; the name of
 * a value generic, the constant of the specialization the body was typed
 * in, or of one it is typed within, its receiver's; or a case of a scalar
 * enum named without payload. Its value is what the evaluator finds. */
static uint32_t nativeWord(const Native *, size_t);

/* Counts the assignments to `declaration` in node. */
static size_t nativeAssignments(Native *native, RangeNode *node, RangeNode *declaration, int depth)
{
    if (!node || depth > 200) return node ? 2 : 0;
    RangeFacts *facts = found(native->key,node);
    size_t count = node->kind == RangeNodeAssign && node->a && node->a->kind == RangeNodeName
        && found(native->key,node->a)->resolvedDeclaration == declaration;
    count += nativeAssignments(native,node->a,declaration,depth + 1) + nativeAssignments(native,node->b,declaration,depth + 1)
           + nativeAssignments(native,node->c,declaration,depth + 1);
    for (size_t i = 0; i < node->itemCount; ++i) count += nativeAssignments(native,node->items[i],declaration,depth + 1);
    if (facts->lowered && facts->lowered != node) count += nativeAssignments(native,facts->lowered,declaration,depth + 1);
    return count;
}

typedef struct { long low, high; } IntegerBounds;
long guardedShift(const IntegerBounds *limit, long upper, long strict, long by);

/* A register counter changes only in the last statement. Give Range
 * the guard and the proposed shift, not the instruction encoding. */
static RangeNode *nativeProvenStep(Native *native, RangeNode *loop)
{
    RangeNode *test = loop->a, *body = loop->b;
    if (!test || !body || body->kind != RangeNodeBlock || !body->itemCount || found(native->key,test)->lowered
        || test->kind != RangeNodeBinary || !test->a || test->a->kind != RangeNodeName) return NULL;
    int upper = same(test->name,"<") || same(test->name,"<=");
    if (!upper && !same(test->name,">") && !same(test->name,">=")) return NULL;
    NativeSlot *slot = nativeRegisterSlot(native,test->a);
    RangeNode *step = body->items[body->itemCount - 1], *declaration = slot ? found(native->key,test->a)->resolvedDeclaration : NULL;
    if (!slot || slot->type->scalarBits != 64 || slot->type->scalarFloat || found(native->key,test->b)->type != slot->type
        || step->kind != RangeNodeAssign || !step->a || !step->b
        || step->a->kind != RangeNodeName || found(native->key,step->a)->resolvedDeclaration != declaration) return NULL;
    RangeNode *sum = step->b;
    RangeFacts *facts = found(native->key,sum);
    if (facts->lowered || facts->promoted || sum->kind != RangeNodeBinary || (!same(sum->name,"+") && !same(sum->name,"-"))
        || !sum->a || !sum->b
        || sum->a->kind != RangeNodeName || found(native->key,sum->a)->resolvedDeclaration != declaration
        || sum->b->kind != RangeNodeInteger || sum->b->integer <= 0 || facts->type != slot->type
        || nativeAssignments(native,body,declaration,0) != 1) return NULL;
    IntegerBounds limit = {INT64_MIN,INT64_MAX};
    if (test->b->kind == RangeNodeInteger) {
        // Translate unsigned order to signed order without changing distances.
        uint64_t bias = slot->type->scalarSigned ? 0 : UINT64_C(1) << 63;
        limit.low = limit.high = (long)((uint64_t)test->b->integer ^ bias);
    }
    long by = same(sum->name,"+") ? sum->b->integer : -sum->b->integer;
    return guardedShift(&limit,upper,test->name[1] == '\0',by) ? sum : NULL;
}

/* Whether `declaration` is only read in node: never assigned, passed with
 * $, or given a member access other than `count` and a call of `byte`. */
static int nativeOnlyRead(Native *native, RangeNode *node, RangeNode *declaration, RangeNode *parent, int depth)
{
    if (!node) return 1;
    if (depth > 200) return 0;
    RangeFacts *facts = found(native->key,node);
    if (node->kind == RangeNodeName && facts->resolvedDeclaration == declaration) {
        if (!parent) return 0;
        if (parent->kind == RangeNodeAssign && parent->a == node) return 0;
        if (parent->kind == RangeNodeBindingArgument) return 0;
        RangeNode *read = parent->kind == RangeNodeMemberAccess ? found(native->key,parent)->resolvedDeclaration : NULL;
        if (parent->kind == RangeNodeMemberAccess && !isBuiltin(read,BuiltinCount) && !isBuiltin(read,BuiltinByte)) return 0;
    }
    if (!nativeOnlyRead(native,node->a,declaration,node,depth + 1) || !nativeOnlyRead(native,node->b,declaration,node,depth + 1)
        || !nativeOnlyRead(native,node->c,declaration,node,depth + 1)) return 0;
    for (size_t i = 0; i < node->itemCount; ++i) if (!nativeOnlyRead(native,node->items[i],declaration,node,depth + 1)) return 0;
    if (facts->lowered && facts->lowered != node && !nativeOnlyRead(native,facts->lowered,declaration,node,depth + 1)) return 0;
    return 1;
}

/* `state i: 0 … while i < text.count { … text.byte(at: i) …; i: i + 1 }`:
 * with the step proved (nativeProvenStep), i starts at a literal that is not
 * negative and changes nowhere else in the function, so it never is; and
 * text, never changed in the loop, holds more than i bytes. The bytes'
 * declaration, the index's in *index; NULL when this does not hold. */
static RangeNode *nativeProvenIndex(Native *native, RangeNode *loop, RangeNode **index)
{
    RangeNode *test = loop->a, *count = test->b;
    // Overflow safety alone does not establish a valid byte index.
    if (!same(test->name,"<") || !same(native->provenStep->name,"+")
        || !count || count->kind != RangeNodeMemberAccess || !isBuiltin(found(native->key,count)->resolvedDeclaration,BuiltinCount) || !count->a || count->a->kind != RangeNodeName) return NULL;
    RangeFacts *facts = found(native->key,count);
    RangeNode *bytes = found(native->key,count->a)->resolvedDeclaration, *owner = found(native->key,count->a)->type;
    if (facts->lowered || !bytes || !owner || !bytesType(owner)) return NULL;
    if (bytes->kind != RangeNodeLet && bytes->kind != RangeNodeState && bytes->kind != RangeNodeParameter) return NULL;
    if ((bytes->flags & RangeFlagBinding) || (bytes->found & RangeFlagHeld)) return NULL; /* written through elsewhere */
    RangeNode *step = found(native->key,test->a)->resolvedDeclaration;
    if (!step || (step->kind != RangeNodeLet && step->kind != RangeNodeState)) return NULL;
    RangeNode *start = declarationValue(native->key,step);
    if (!start || start->kind != RangeNodeInteger || start->integer < 0) return NULL;
    RangeNode *function = native->region ? native->region->function : native->function;
    if (!function || nativeAssignments(native,function,step,0) != 1 || !nativeOnlyRead(native,loop->b,bytes,NULL,0)) return NULL;
    *index = step;
    return bytes;
}

/* Whether running `node` might write a local: a call, a closure, a
 * switch, a case test or an assignment in it, or in what typing lowered. */
static int nativeMayWrite(Native *native, RangeNode *node, int depth)
{
    if (!node) return 0;
    if (depth > 64) return 1;
    RangeFacts *facts = found(native->key,node);
    if (node->kind == RangeNodeCall || node->kind == RangeNodeClosure || node->kind == RangeNodeSwitch
        || node->kind == RangeNodeCaseTest || node->kind == RangeNodeAssign) return 1;
    if (facts->resolvedDeclaration && facts->resolvedDeclaration->kind == RangeNodeDerived) return 1;
    if (facts->lowered && facts->lowered != node && nativeMayWrite(native,facts->lowered,depth + 1)) return 1;
    if (nativeMayWrite(native,node->a,depth + 1) || nativeMayWrite(native,node->b,depth + 1) || nativeMayWrite(native,node->c,depth + 1)) return 1;
    for (size_t i = 0; i < node->itemCount; ++i) if (nativeMayWrite(native,node->items[i],depth + 1)) return 1;
    return 0;
}

/* Positions recorded for patching: code before them may be taken back. */
static size_t nativeRecorded(const Native *native)
{
    size_t n = native->callCount + native->trapCount + native->textCount + native->helperCallCount + native->stackResetCount
        + native->returnCount + native->machine.useCount + native->tempCount + native->slotCount;
    for (size_t i = 0; i < native->targetCount; ++i) n += native->targets[i].breakCount;
    for (NativeRegion *region = native->region; region; region = region->outer) n += region->returnCount;
    return n;
}

/* A scalar operand that is a constant or a register-held local, compiled
 * straight into rd: 2 for a constant, its bits in *constant, 1 for a
 * register, 0 and nothing emitted for anything else. Its code is compiled as
 * any expression's is, then kept only if all it does is move a constant
 * (movz, movk) or a register other than x0 into x0, which is then made rd. */
static int nativeOperand(Native *native, RangeNode *expr, int rd, uint64_t *constant)
{
    RangeFacts *facts = expr ? found(native->key,expr) : NULL;
    if (!facts || !facts->type || !facts->type->scalarBits || facts->promoted) return 0;
    // A literal, a local in a register, or a value known before run: nothing else is compiled to be taken back.
    RangeValue known;
    if (expr->kind == RangeNodeName || expr->kind == RangeNodeMemberAccess
            ? !(expr->kind == RangeNodeName && nativeRegisterSlot(native,expr)) && !nativeUnpackedField(native,expr,NULL,NULL)
              && (!facts->resolvedDeclaration || facts->resolvedDeclaration->kind == RangeNodeDerived || !nativeKnown(native,expr,&known))
            : !(expr->kind == RangeNodeInteger || expr->kind == RangeNodeFloat) && (expr->kind != RangeNodeString || !nativeKnown(native,expr,&known)))
        return 0;
    size_t start = native->machine.size, recorded = nativeRecorded(native);
    long resultTemp = native->resultTemp;
    int failed = native->failed;
    RangeNode *type = nativeExpression(native,expr);
    if (native->failed != failed) return 1; /* reported; nothing is written */
    int ok = type && type->scalarBits && nativeRecorded(native) == recorded && native->machine.size > start, kind = 2;
    uint64_t value = 0;
    for (size_t at = start; ok && at < native->machine.size; at += 4) {
        const uint8_t *b = native->machine.bytes + at;
        uint32_t w = (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
        uint32_t shift = (w >> 21 & 3) * 16, imm = w >> 5 & 0xFFFF, rm = w >> 16 & 31;
        if ((w & 31) != 0) ok = 0;
        else if ((w & 0xFF800000u) == 0xD2800000u) value = (uint64_t)imm << shift;                              /* movz */
        else if ((w & 0xFF800000u) == 0xF2800000u) value = (value & ~((uint64_t)0xFFFF << shift)) | (uint64_t)imm << shift; /* movk */
        else if ((w & 0xFFE0FFE0u) == 0xAA0003E0u && rm != 0) kind = 1;                                          /* mov x0, xm */
        else ok = 0;
    }
    if (kind == 1 && native->machine.size - start != 4) ok = 0;
    if (!ok) { native->machine.size = start; native->resultTemp = resultTemp; return 0; }
    for (size_t at = start; at < native->machine.size; at += 4) native->machine.bytes[at] = (uint8_t)((native->machine.bytes[at] & ~31u) | (unsigned)rd);
    native->resultTemp = resultTemp;
    *constant = value;
    return kind;
}

/* `Direction.names`, typed as the list of an enum's cases: a member read
 * that names a declaration of names, not a member. */
static int nativeNames(Native *native, RangeNode *expr)
{
    RangeNode *declaration = expr && expr->kind == RangeNodeMemberAccess ? found(native->key,expr)->resolvedDeclaration : NULL;
    return declaration && declaration->kind == RangeNodeEnum;
}

static int nativeLeaf(Native *native, RangeNode *expr, RangeValue *value)
{
    RangeFacts *facts = found(native->key,expr);
    RangeNode *declaration = facts->resolvedDeclaration, *type = facts->type;
    int leaf = (expr->kind == RangeNodeString && expr->itemCount == 1 && (expr->items[0]->flags & RangeFlagLiteral))
        || (expr->kind == RangeNodeName && declaration && declaration->kind == RangeNodeLet && genericSlot(native->key,declaration))
        || (declaration && declaration->kind == RangeNodeEnumCase && expr->kind != RangeNodeCall && type
            && !macroTimeType(native->typer,type) && layoutOf(native->typer,type,expr) && type->scalarBits);
    // `Direction.names` is known before run too: its list is built from its image.
    int names = nativeNames(native,expr);
    EvalFrame root;
    Eval eval = nativeEval(native,&root);
    return (leaf || names) && evalPlain(&eval,&root,expr,value) == EvalNormal && nativeBuilds(native,value,type,expr) == 1 + names;
}

static RangeNode *nativeSwitch(Native *, RangeNode *);
static RangeNode *nativeGiven(Native *, RangeNode *);
static RangeNode *nativeCaseTest(Native *, RangeNode *);

static RangeNode *nativeExpressionValue(Native *native, RangeNode *expr)
{
    if (!expr) return NULL;
    RangeFacts *facts = found(native->key,expr);
    RangeNode *type = facts->type;
    RangeValue value;
    if (nativeLeaf(native,expr,&value)) { nativeKnownValue(native,&value,type,expr); return type; }
    if (facts->resolvedDeclaration && facts->resolvedDeclaration->kind == RangeNodeEnumCase
        && (expr->kind == RangeNodeCase || expr->kind == RangeNodeMemberAccess))
        return nativeVariant(native,expr,type,facts->resolvedDeclaration,NULL,0,0);
    switch (expr->kind) {
    case RangeNodeInteger:
        // An operand's bits, as written: `-128` negates 128, which Int<bits: 8> holds only negated.
        if (nativeKind(native,type,expr) != NativeScalar) return NULL;
        nativeConstant(native,0,(uint64_t)expr->integer);
        return type;
    case RangeNodeFloat: {
        long long raw;
        if (nativeKind(native,type,expr) != NativeScalar || !floatLiteralBits(expr->name,type->scalarBits,&raw)) return NULL;
        nativeConstant(native,0,(uint64_t)raw);
        return type;
    }
    case RangeNodeString:
        // A literal is its UTF-8 bytes in __text, in the layout the bytes
        // primitive declares.
        if (nativeKind(native,type,expr) != NativeAggregate || !bytesType(type))
            nativeMissing(native,expr,"string literals need a construct that holds bytes");
        else if (expr->itemCount != 1 || !(expr->items[0]->flags & RangeFlagLiteral))
            return nativeInterpolation(native,expr,type);
        return NULL;
    case RangeNodeName: case RangeNodeMemberAccess: {
        if (nativeNames(native,expr)) {
            nativeMissing(native,expr,"'%s.names' is built before run, from its image, and native code could not build this one",facts->resolvedDeclaration->name);
            return NULL;
        }
        if (expr->kind == RangeNodeName && facts->resolvedDeclaration && genericSlot(native->key,facts->resolvedDeclaration)) {
            nativeMissing(native,expr,"value generic '%s' needs an integer or boolean literal natively",expr->name);
            return NULL;
        }
        NativeSlot *local = nativeRegisterSlot(native,expr);
        if (local) { nativeEmit(native,armMov(0,local->reg)); return local->type; }
        int field = nativeUnpackedField(native,expr,NULL,NULL);
        if (field) { nativeEmit(native,armMov(0,field)); return type; }
        int frameSlot = 0;
        RangeNode *placed = nativeAddress(native,expr,&frameSlot);
        return placed ? nativeLoadPlace(native,placed,frameSlot,expr) : NULL;
    }
    case RangeNodeUnary: {
        RangeNode *operand = nativeExpression(native,expr->a);
        if (!operand) return NULL;
        if (nativeKind(native,operand,expr) != NativeScalar) {
            char name[160]; describeType(name,sizeof(name),operand);
            nativeMissing(native,expr,"no C primitive implements builtin prefix '%s' on %s",expr->name,name);
            return NULL;
        }
        // The builtin `!` of the condition type: tags 0 and 1 swap.
        if (same(expr->name,"!")) { nativeEmit(native,armCmpImm(0,0)); nativeEmit(native,armCset(0,RangeEQ)); return type; }
        if (nativeKind(native,type,expr) != NativeScalar) return NULL;
        char name[160]; describeType(name,sizeof(name),type);
        if (type->scalarFloat) {
            int wide = type->scalarBits == 64;
            nativeEmit(native,armFmovToFloat(wide,0,0));
            nativeEmit(native,armFneg(wide,0,0));
            nativeEmit(native,armFmovFromFloat(wide,0,0));
        } else if (type->scalarBits == 64 && type->scalarSigned) {
            nativeEmit(native,armNegs(0,0));
            nativeTrap(native,armBcond(RangeVS,0),expr,"result of '-' does not fit %s",name);
        } else if (type->scalarBits == 64) {
            // Only zero negates to an unsigned value.
            nativeTrap(native,armCbnz(0,0),expr,"result of '-' does not fit %s",name);
        } else {
            nativeEmit(native,armNeg(0,0));
            nativeFits(native,type,expr,"-");
        }
        return type;
    }
    case RangeNodeBinary: {
        const char *op = expr->name;
        if (!native->asWritten && type && type->scalarFloat
            && (expr->a->kind == RangeNodeBinary || expr->b->kind == RangeNodeBinary)
            && nativeFloatGroup(native,expr,type)) return type;
        if (!native->asWritten && facts->comparison) {
            // Even a settled comparison can have effects or trap.
            RangeNode *inputs[] = {expr->a,expr->b};
            for (int i = 0; i < 2; ++i)
                if (inputs[i]->kind != RangeNodeFloat && !nativeRegisterSlot(native,inputs[i])
                    && !nativeExpression(native,inputs[i])) return NULL;
            nativeConstant(native,0,facts->comparison > 0);
            return type;
        }
        if (operatorForm(expr,facts->resolvedDeclaration,0) == OperatorShortCircuit) {
            nativeExpression(native,expr->a);
            uint32_t base = same(op,"&") ? armCbz(0,0) : armCbnz(0,0);
            size_t skip = nativeEmit(native,base);
            // The right operand's temporaries end on its own path: when it is
            // skipped they were never made, so nothing after the join ends them.
            size_t temps = native->tempCount;
            nativeExpression(native,expr->b);
            if (native->tempCount != temps) {
                nativeSave(native,0);
                nativeReleaseTemps(native,temps);
                nativeRestore(native,0);
            }
            nativeBranchHere(native,skip,base);
            return type;
        }
        // A left operand in a register is read where it is: its move to x0 is
        // taken back, and made again unless the operator reads the register.
        size_t leftAt = native->machine.size;
        uint64_t constant = 0;
        int leftReg = 0, left = nativeOperand(native,expr->a,0,&constant);
        RangeNode *operand = left ? found(native->key,expr->a)->type : nativeExpression(native,expr->a);
        if (left == 1) { leftReg = (int)(nativeWord(native,leftAt) >> 16 & 31); native->machine.size = leftAt; }
        size_t rightAt = native->machine.size;
        int right = nativeOperand(native,expr->b,1,&constant);
        int rightReg = right == 1 ? (int)(nativeWord(native,rightAt) >> 16 & 31) : 0;
        // Comparisons, and + and - of 64-bit integers, read registers and small constants directly.
        int direct = operand && leftReg && (right || !nativeMayWrite(native,expr->b,0)) && operand->scalarBits && !operand->scalarFloat
            && (nativeRelation(op,operand->scalarSigned) >= 0
                || (operatorForm(expr,facts->resolvedDeclaration,0) == OperatorEquality && !equalityFunction(operand))
                || (operand->scalarBits == 64 && (same(op,"+") || same(op,"-"))
                    && operatorForm(expr,facts->resolvedDeclaration,0) != OperatorEquality));
        // A right operand that cannot write a local leaves the left register as it was: it is read after.
        int late = direct && !right;
        if (late && nativeExpression(native,expr->b)) { right = 1; rightReg = 0; rightAt = native->machine.size; }
        else if (late) return NULL;
        if (leftReg && right != 2 && right != 1) { nativeEmit(native,armMov(0,leftReg)); leftReg = 0; }
        int remade = leftReg && !direct; /* the left operand's move follows the right one's */
        if (leftReg && !direct) { nativeEmit(native,armMov(0,leftReg)); leftReg = 0; }
        if (direct) {
            int immediate = right == 2 && constant < 4096;
            int rm = right == 1 ? rightReg : 1;
            if (right) native->machine.size = rightAt;
            if (!immediate && right == 2) { nativeConstant(native,1,constant); rm = 1; }
            int cond = same(op,"=") ? RangeEQ : same(op,"!=") ? RangeNE : nativeRelation(op,operand->scalarSigned);
            if (cond >= 0) {
                nativeEmit(native,immediate ? armCmpImm(leftReg,(uint32_t)constant) : armCmp(leftReg,rm));
                nativeEmit(native,armCset(0,cond));
                return type;
            }
            int add = same(op,"+");
            char name[160]; describeType(name,sizeof(name),operand);
            if (expr == native->provenStep && immediate) {
                // The loop proved it fits: no flags, no check.
                nativeEmit(native,add ? armAddImm(0,leftReg,(uint32_t)constant) : armSubImm(0,leftReg,(uint32_t)constant));
                return type;
            }
            nativeEmit(native,immediate ? (add ? 0xB1000000u : 0xF1000000u) | (uint32_t)constant << 10 | (uint32_t)leftReg << 5
                                        : add ? armAdds(0,leftReg,rm) : armSubs(0,leftReg,rm));
            nativeTrap(native,armBcond(operand->scalarSigned ? RangeVS : add ? RangeHS : RangeLO,0),expr,"result of '%s' does not fit %s",op,name);
            return type;
        }
        if (!right) {
            // The left operand is its value before the right one runs.
            if (operand && nativeWrites(native,expr->a,expr->b)) nativeHold(native,operand,expr);
            nativeSave(native,0);
            nativeExpression(native,expr->b);
            nativeEmit(native,armMov(1,0));
            nativeRestore(native,0);
        }
        if (!operand) return NULL;
        if (nativeKind(native,operand,expr) == NativeNone) return NULL;
        int form = operatorForm(expr,facts->resolvedDeclaration,bytesType(operand));
        if (form == OperatorEquality) {
            nativeEquals(native,operand);
            if (same(op,"!=")) { nativeEmit(native,armCmpImm(0,0)); nativeEmit(native,armCset(0,RangeEQ)); }
            return type;
        }
        if (form == OperatorJoin) return nativeJoin(native,expr,operand);
        if (nativeKind(native,operand,expr) != NativeScalar) {
            char name[160]; describeType(name,sizeof(name),operand);
            nativeMissing(native,expr,"no C primitive implements builtin operator '%s' on %s",op,name);
            return NULL;
        }
        // With no NaN, two floats are always ordered, so a float compares as signed.
        int cond = nativeRelation(op,operand->scalarSigned || operand->scalarFloat);
        int divisor = right == 2 && constant && !operand->scalarFloat
            && !(operand->scalarSigned && (constant == UINT64_MAX || constant == (uint64_t)-1 >> (64 - operand->scalarBits)));
        // x * 1, x / 1, x + 0 and x - 0 are x, which already fits its type.
        int identity = right == 2 && !operand->scalarFloat
            && (((same(op,"*") || same(op,"/")) && constant == 1) || ((same(op,"+") || same(op,"-")) && constant == 0));
        if (identity && !remade) native->machine.size = rightAt; /* the constant's move into x1 is not needed */
        else if (cond < 0) nativeArithmetic(native,expr,operand,divisor);
        else {
            if (operand->scalarFloat) { nativeFloatOperands(native,operand); nativeEmit(native,armFcmp(operand->scalarBits == 64,0,1)); }
            else nativeEmit(native,armCmp(0,1));
            nativeEmit(native,armCset(0,cond));
        }
        return type;
    }
    case RangeNodeCall:
        return nativeCall(native,expr);
    case RangeNodeSwitch:
        return nativeSwitch(native,expr);
    case RangeNodeBlock:
        return nativeGiven(native,expr);
    case RangeNodeCaseTest:
        return nativeCaseTest(native,expr);
    default:
        nativeMissing(native,expr,"native %s expressions are not implemented",rangeNodeKindName(expr->kind));
        return NULL;
    }
}

/* ---- statements ---- */

static void nativeStatement(Native *, RangeNode *);

static void nativeReleaseSlots(Native *, size_t);

static void nativeTraps(Native *native);

/* A conditional branch or an adr reaches 1 MB. Inside a longer function the
 * traps and texts waiting to be placed go between two statements, with a
 * branch over them. The last of them reaches over the code since the oldest
 * and over all that is placed with it, so both count, to half that reach. */
static void nativeIsland(Native *native)
{
    if (native->islandTraps < native->trapsPlaced || native->islandTexts < native->textsPlaced) {
        native->islandTraps = native->trapsPlaced;
        native->islandTexts = native->textsPlaced;
        native->islandBulk = 0;
    }
    /* A stub is seven instructions; its message follows the stubs. */
    for (; native->islandTraps < native->trapCount; ++native->islandTraps) native->islandBulk += 28 + strlen(native->traps[native->islandTraps].message);
    for (; native->islandTexts < native->textCount; ++native->islandTexts) native->islandBulk += native->texts[native->islandTexts].length;
    size_t oldest = native->machine.size;
    if (native->trapsPlaced < native->trapCount && native->traps[native->trapsPlaced].at < oldest) oldest = native->traps[native->trapsPlaced].at;
    if (native->textsPlaced < native->textCount && native->texts[native->textsPlaced].at < oldest) oldest = native->texts[native->textsPlaced].at;
    if (native->machine.size - oldest + native->islandBulk < (size_t)1 << 19) return;
    size_t over = nativeEmit(native,armB(0));
    nativeTraps(native);
    rangePatch(&native->machine,over,armB((int32_t)((native->machine.size - over) / 4)));
}

/* A block's locals end with it. */
static void nativeBlock(Native *native, RangeNode *block)
{
    size_t scope = native->slotCount;
    for (size_t i = 0; block && i < block->itemCount; ++i) {
        nativeIsland(native);
        nativeStatement(native,block->items[i]);
    }
    nativeReleaseSlots(native,scope);
    native->slotCount = scope;
}

static void nativeBranchHere(Native *native, size_t at, uint32_t base)
{
    int32_t words = (int32_t)((native->machine.size - at) / 4);
    if ((base & 0xFC000000u) != 0x14000000u && words >= 1 << 18) nativeMissing(native,native->function,"a conditional branch over more than 1 MB of code is not implemented");
    uint32_t patched = (base & 0xFC000000u) == 0x14000000u ? armB(words) : base | ((uint32_t)words & 0x7FFFFu) << 5;
    rangePatch(&native->machine,at,patched);
}

/* x0 holds a value of `type`: a scalar, or an aggregate's address. Store it
 * into the place at the address in x1. */
static void nativeStorePlace(Native *native, RangeNode *type, int frameSlot, int retain)
{
    if (type->scalarBits) {
        if (frameSlot) nativeEmit(native,armStr(0,1,0));
        else nativeStoreScalar(native,0,1,0,type);
    } else nativeCopyValue(native,1,0,type,retain);
}

/* write(fd, text) for bytes placed in __text. */
static void nativeWriteText(Native *native, int fd, const char *bytes, size_t length)
{
    if (!length) return;
    nativeEmit(native,armMovz(0,(uint16_t)fd,0));
    NativeText text = {.at=nativeEmit(native,armAdr(1,0)),.bytes=bytes,.length=length};
    NATIVE_PUSH(native->texts,native->textCount,native->textCapacity,text);
    nativeConstant(native,2,length);
    rangeCallImport(&native->machine,"_write");
}

/* Write the text known so far, if any. */
static void nativeFlushText(Native *native, int fd, const char *text, size_t *length)
{
    if (*length) nativeWriteText(native,fd,rangeArenaIntern(native->report->arena,text,*length),*length);
    *length = 0;
}

/* Write a message to fd, after `prefix` and before a newline: literal
 * parts as bytes, interpolated integers in decimal, floats as floatText
 * writes them, enum values without
 * payloads (booleans among them) as their case names, strings as their
 * bytes. What is known before run, the literal parts and the values known
 * with them, is written as the evaluator writes it, each run of it at once.
 * Every value is worked out before the first byte is written: in
 * `print(message: "a \(said(n: 1))")`, what said prints comes before the a. */
static void nativeWriteMessage(Native *native, int fd, const char *prefix, RangeNode *message)
{
    int literal = message->kind == RangeNodeString;
    size_t parts = literal ? message->itemCount : 1, length = 0, capacity = 64;
    char *known = malloc(capacity);
    if (!known) abort();
    EvalFrame root;
    Eval eval = nativeEval(native,&root);
    // The prefix, the parts, then the newline: a text, or a value kept in the frame.
    struct { const char *piece; size_t size; RangeNode *type; int32_t kept; } *pieces = calloc(parts + 2,sizeof(*pieces));
    if (!pieces) abort();
    for (size_t i = 0; i < parts + 2; ++i) {
        RangeNode *part = literal && i && i <= parts ? message->items[i - 1] : NULL, *value = part ? part->a : message;
        const char *piece = !i ? prefix : i > parts ? "\n" : part && (part->flags & RangeFlagLiteral) ? part->name : NULL;
        size_t size = piece ? (part ? (size_t)part->integer : strlen(piece)) : 0;
        RangeValue written;
        if (!piece && nativeKnown(native,value,&written) && evalWrite(&eval,written,value,&piece,&size) != EvalNormal) piece = NULL;
        pieces[i].piece = piece;
        pieces[i].size = size;
        if (piece || !(pieces[i].type = nativeExpression(native,value))) continue;
        // Its value now, whatever a later part writes.
        if (i < parts && !pieces[i].type->scalarBits) nativeHold(native,pieces[i].type,value);
        nativeStore(native,0,pieces[i].kept = nativeReserve(native,8,8));
    }
    for (size_t i = 0; i < parts + 2; ++i) {
        const char *piece = pieces[i].piece;
        size_t size = pieces[i].size;
        if (piece && native->asWritten) { nativeWriteText(native,fd,piece,size); continue; }
        if (piece) {
            while (length + size > capacity) if (!(known = realloc(known,capacity *= 2))) abort();
            memcpy(known + length,piece,size);
            length += size;
            continue;
        }
        nativeFlushText(native,fd,known,&length);
        RangeNode *type = pieces[i].type;
        if (!type) continue;
        nativeLoad(native,0,pieces[i].kept);
        if (isEnum(type) && type->scalarBits) {
            // A case without payloads is written as its name.
            RangeNode *declaration = type->resolvedDeclaration;
            nativeEmit(native,armMov(9,0));
            NativeJump *done = NULL;
            size_t doneCount = 0, doneCapacity = 0;
            for (size_t c = 0; c < declaration->itemCount; ++c) {
                RangeNode *entry = declaration->items[c];
                if (entry->kind != RangeNodeEnumCase) continue;
                nativeConstant(native,10,(uint64_t)entry->integer);
                nativeEmit(native,armCmp(9,10));
                size_t skip = nativeEmit(native,armBcond(RangeNE,0));
                nativeWriteText(native,fd,entry->name,strlen(entry->name));
                NativeJump jump = {.at=nativeEmit(native,armB(0)),.base=armB(0)};
                NATIVE_PUSH(done,doneCount,doneCapacity,jump);
                nativeBranchHere(native,skip,armBcond(RangeNE,0));
            }
            for (size_t c = 0; c < doneCount; ++c) nativeBranchHere(native,done[c].at,done[c].base);
            free(done);
        } else if (type->scalarBits) {
            nativeEmit(native,armMovz(1,(uint16_t)fd,0));
            nativeCallHelper(native,NULL,type->scalarFloat ? (type->scalarBits == 64 ? NativeWriteFloat64 : NativeWriteFloat32)
                : type->scalarSigned ? NativeWriteSigned : NativeWriteUnsigned);
        } else if (bytesType(type)) {
            nativeEmit(native,armLdr(2,0,8));
            nativeEmit(native,armLdr(1,0,0));
            nativeEmit(native,armMovz(0,(uint16_t)fd,0));
            rangeCallImport(&native->machine,"_write");
        } else {
            char name[160]; describeType(name,sizeof(name),type);
            nativeMissing(native,literal ? message->items[i - 1]->a : message,"writing %s is not implemented",name);
        }
    }
    nativeFlushText(native,fd,known,&length);
    free(pieces);
    free(known);
}

static void nativeStatementBody(Native *, RangeNode *);
static RangeNode *nativeSwitch(Native *, RangeNode *);

/* Temporaries a statement creates end with it, unless moved into place. */
static void nativeStatement(Native *native, RangeNode *node)
{
    size_t temps = native->tempCount;
    nativeStatementBody(native,node);
    nativeReleaseTemps(native,temps);
}

/* Enter a loop; leaving it lands its breaks here. Inside a switch
 * expression's arm the stack may hold operands; the loop keeps sp then. */
static void nativeEnter(Native *native, int loop, size_t top)
{
    NativeTarget target = {.loop=loop,.top=top,.slots=native->slotCount,.temps=native->tempCount,.valueDepth=native->valueDepth};
    if (native->valueDepth) {
        target.stack = nativeReserve(native,8,8);
        nativeEmit(native,armAddImm(10,31,0)); /* mov x10, sp */
        nativeStore(native,10,target.stack);
    }
    if (target.stack) target.top = native->machine.size;
    NATIVE_PUSH(native->targets,native->targetCount,native->targetCapacity,target);
}

/* `break` or `continue` inside a switch expression's arm leaves operands the
 * enclosing expression pushed: sp returns to its value at the loop, the
 * frame's base outside any switch expression, patched once the frame is known. */
static void nativeResetStack(Native *native, NativeTarget *target)
{
    if (target->stack) {
        nativeLoad(native,10,target->stack);
        nativeEmit(native,armAddImm(31,10,0)); /* mov sp, x10 */
        return;
    }
    size_t at = nativeEmit(native,armAddImm(31,29,0));
    nativeEmit(native,armSubImm(31,31,0));
    NATIVE_PUSH(native->stackResets,native->stackResetCount,native->stackResetCapacity,at);
}

static void nativeLeave(Native *native)
{
    NativeTarget *target = &native->targets[--native->targetCount];
    for (size_t i = 0; i < target->breakCount; ++i) nativeBranchHere(native,target->breaks[i].at,target->breaks[i].base);
    free(target->breaks);
}

/* End the live temporaries from `from` on a path that leaves their statements
 * early; the statements still end them on their ordinary paths. */
static void nativeEndTemps(Native *native, size_t from)
{
    for (size_t i = native->tempCount; i-- > from;) {
        if (native->temps[i].consumed) continue;
        nativeFrameAddress(native,0,native->temps[i].offset);
        nativeRelease(native,native->temps[i].type);
    }
}

/* A condition's temporaries end before its branch; x0 keeps the result. */
static void nativeCondition(Native *native, RangeNode *condition)
{
    size_t temps = native->tempCount;
    nativeExpression(native,condition);
    if (native->tempCount == temps) return;
    nativeSave(native,0);
    nativeReleaseTemps(native,temps);
    nativeRestore(native,0);
}

/* The arm of a dispatching switch that a value of `entry`, a case of its
 * subject, certainly takes, and the binding its payload fills (NULL for
 * none); SIZE_MAX when an earlier arm might take it on a condition, or the
 * arm needs more than one scalar payload. */
static size_t nativeDispatchArm(NativeDispatch *dispatch, RangeNode *entry, RangeNode **binding)
{
    *binding = NULL;
    for (size_t i = 0; i < dispatch->node->itemCount; ++i) {
        RangeNode *arm = dispatch->node->items[i];
        if (arm->flags & RangeFlagLiteral) return i;
        if (arm->itemCount != 1) return SIZE_MAX;
        RangeNode *row = arm->items[0], *pattern;
        patternRow(row,&pattern,1);
        if (row->b) return SIZE_MAX;
        if (!pattern || pattern->integer == RangePatternAny) return i;
        if (pattern->integer != RangePatternCase) return SIZE_MAX;
        if (found(dispatch->key,pattern)->resolvedDeclaration != entry) continue;
        if (!(pattern->flags & RangeFlagApplication)) return i;
        for (size_t j = 0; j < pattern->itemCount; ++j) {
            RangeNode *inner = pattern->items[j]->a;
            if (!inner || inner->integer == RangePatternAny) continue;
            if (inner->integer != RangePatternBind || j != 0 || entry->itemCount != 1) return SIZE_MAX;
            *binding = inner->a;
        }
        return i;
    }
    return SIZE_MAX;
}

/* Whether `value`, returned by the dispatching body, is of a case known
 * here: a scalar promoted to the case holding it (payload 1), or a case with
 * no payload. Its arm in *arm. */
static int nativeDispatchCase(Native *native, NativeDispatch *dispatch, RangeNode *value, size_t *arm, int *payload)
{
    RangeFacts *facts = found(native->key,value);
    RangeValue known;
    RangeNode *entry = NULL, *binding = NULL;
    if (facts->promoted == dispatch->type && facts->type && facts->type->scalarBits && !nativeKnown(native,value,&known)) {
        entry = wrappingCase(native->typer,dispatch->type,facts->type);
        if (!entry || entry->itemCount != 1) return 0;
        *payload = 1;
    } else if (!facts->promoted && !facts->lowered && facts->type == dispatch->type && facts->resolvedDeclaration
               && facts->resolvedDeclaration->kind == RangeNodeEnumCase && facts->resolvedDeclaration->itemCount == 0
               && (value->kind == RangeNodeCase || value->kind == RangeNodeMemberAccess)) {
        entry = facts->resolvedDeclaration;
        *payload = 0;
    } else return 0;
    *arm = nativeDispatchArm(dispatch,entry,&binding);
    if (*arm == SIZE_MAX) return 0;
    return 1;
}

/* A condition, then a branch to patch, taken when it is `when`. A condition
 * whose code ends by setting x0 from the flags, as a builtin comparison's
 * does, branches on the flags instead; nothing branches to that last
 * instruction or past it, so it can be taken back. */
static NativeJump nativeBranchOn(Native *native, RangeNode *condition, int when)
{
    nativeCondition(native,condition);
    RangeFacts *facts = condition ? found(native->key,condition) : NULL;
    RangeNode *runs = facts && facts->lowered ? facts->lowered : condition;
    size_t at = native->machine.size;
    uint32_t last = 0;
    if (at >= 4) {
        const uint8_t *b = native->machine.bytes + at - 4;
        last = (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
    }
    int flags = runs && !facts->promoted && (last & 0xFFFF0FFFu) == 0x9A9F07E0u
        && ((runs->kind == RangeNodeBinary && operatorForm(runs,found(native->key,runs)->resolvedDeclaration,0) != OperatorShortCircuit)
            || (runs->kind == RangeNodeUnary && same(runs->name,"!")));
    uint32_t base = when ? armCbnz(0,0) : armCbz(0,0);
    if (flags) {
        int cond = (int)(last >> 12 & 15) ^ 1; /* cset x0, cond is csinc x0, xzr, xzr, !cond */
        native->machine.size -= 4;
        base = armBcond(when ? cond : cond ^ 1,0);
    }
    return (NativeJump){.at=nativeEmit(native,base),.base=base};
}

/* Branches taken when `condition` is `when`, added to jumps. `a & b` and
 * `a | b` branch on each operand in turn, and `!a` on a with `when`
 * flipped, so no truth value is made for them; a form known before run, or
 * one typing lowered, is a condition like any other. */
typedef struct { NativeJump *items; size_t count, capacity; } NativeJumps;

static void nativeBranchesOn(Native *native, RangeNode *condition, int when, NativeJumps *jumps)
{
    RangeFacts *facts = condition ? found(native->key,condition) : NULL;
    RangeValue known;
    int plain = !facts || facts->lowered || facts->promoted || native->asWritten || nativeKnown(native,condition,&known);
    if (!plain && condition->kind == RangeNodeUnary && same(condition->name,"!")) {
        nativeBranchesOn(native,condition->a,!when,jumps);
        return;
    }
    if (!plain && condition->kind == RangeNodeBinary && operatorForm(condition,facts->resolvedDeclaration,0) == OperatorShortCircuit) {
        int all = same(condition->name,"&"); /* & needs both; | needs either */
        if (all != when) {
            // `a & b` false, `a | b` true: either operand decides it.
            nativeBranchesOn(native,condition->a,when,jumps);
            nativeBranchesOn(native,condition->b,when,jumps);
        } else {
            // `a & b` true, `a | b` false: a decides it the other way, else b decides.
            NativeJumps skip = {0};
            nativeBranchesOn(native,condition->a,!when,&skip);
            nativeBranchesOn(native,condition->b,when,jumps);
            for (size_t i = 0; i < skip.count; ++i) nativeBranchHere(native,skip.items[i].at,skip.items[i].base);
            free(skip.items);
        }
        return;
    }
    NativeJump jump = nativeBranchOn(native,condition,when);
    NATIVE_PUSH(jumps->items,jumps->count,jumps->capacity,jump);
}

/* ---- kept local derived values ----
 * A local derived value keeps its result under the rule a member does: its
 * expression calls a function, and every write to what it reads is seen
 * where the local is declared. So it reads only lets, states and other
 * derived values of the running body, and parameters that are values; not
 * the receiver's members, a binding, a closure parameter, a state held by
 * a binding member, or a value holding a binding. */
typedef struct { Native *native; RangeNode *within, **reads; size_t count, capacity; int calls, refused, depth; } NativeReads;

static int nativeWithin(const RangeNode *within, const RangeNode *node)
{
    if (!within || !node) return 0;
    if (within == node) return 1;
    if (nativeWithin(within->a,node) || nativeWithin(within->b,node) || nativeWithin(within->c,node)) return 1;
    for (size_t i = 0; i < within->itemCount; ++i) if (nativeWithin(within->items[i],node)) return 1;
    return 0;
}

static void nativeLocalReads(NativeReads *reads, RangeNode *node)
{
    if (!node || reads->refused) return;
    Native *native = reads->native;
    RangeFacts *facts = found(native->key,node);
    RangeNode *declaration = facts->resolvedDeclaration;
    if (node->kind == RangeNodeCall && node->a) {
        RangeNode *callee = found(native->key,node->a)->resolvedDeclaration;
        if (callee && callee->kind == RangeNodeFunction && !reads->depth) reads->calls = 1;
    }
    if (node->kind == RangeNodeName && declaration && !nativeWithin(reads->within,declaration)) switch (declaration->kind) {
    case RangeNodeLet: case RangeNodeState: {
        NativeSlot *slot = nativeSlotOf(native,declaration);
        if (!slot || slot->through || (declaration->found & RangeFlagHeld) || holdsState(native->typer,slot->type)) { reads->refused = 1; return; }
        NATIVE_PUSH(reads->reads,reads->count,reads->capacity,declaration);
        break;
    }
    case RangeNodeParameter: {
        NativeSlot *slot = nativeSlotOf(native,declaration);
        if (!slot || slot->through || (declaration->flags & (RangeFlagBinding | RangeFlagFunction)) || holdsState(native->typer,slot->type)) reads->refused = 1;
        break;
    }
    case RangeNodeDerived: {
        // What a local derived value reads, the one reading it reads.
        RangeNode *value = declarationValue(native->key,declaration), *within = reads->within;
        if (declaration->owner || reads->depth > 64) { reads->refused = 1; return; }
        ++reads->depth;
        reads->within = declaration;
        if (value != declaration) nativeLocalReads(reads,value);
        else for (size_t i = 0; i < declaration->itemCount; ++i) nativeLocalReads(reads,declaration->items[i]);
        reads->within = within;
        --reads->depth;
        break;
    }
    case RangeNodeFunction:
        if (declaration->typeName) reads->refused = 1; /* a sibling method reads the receiver */
        break;
    case RangeNodeConstruct: case RangeNodeEnum: case RangeNodeEnumCase: case RangeNodeTypeParameter: break;
    default: reads->refused = 1; break;
    }
    nativeLocalReads(reads,node->a); nativeLocalReads(reads,node->b); nativeLocalReads(reads,node->c);
    nativeLocalReads(reads,facts->lowered);
    for (size_t i = 0; i < node->itemCount; ++i) nativeLocalReads(reads,node->items[i]);
}

/* `derived total: sum(xs: xs)` in a block: when it keeps its result, a slot
 * for the result and one for its mark, which starts at 0. */
static void nativeKeepLocal(Native *native, RangeNode *derived)
{
    RangeNode *type = found(native->key,derived)->type, *value = declarationValue(native->key,derived);
    if (derived->owner || !type || type->kind != RangeNodeSpecialization || macroTimeType(native->typer,type)
        || holdsState(native->typer,type) || !layoutOf(native->typer,type,derived)) return;
    NativeReads reads = {.native=native,.within=derived};
    if (value != derived) nativeLocalReads(&reads,value);
    else for (size_t i = 0; i < derived->itemCount; ++i) nativeLocalReads(&reads,derived->items[i]);
    if (reads.refused || !reads.calls) { free(reads.reads); return; }
    NativeSlot slot = {.declaration=derived,.type=type,.readCount=reads.count};
    slot.reads = rangeArenaAllocate(native->report->arena,(reads.count ? reads.count : 1) * sizeof(*slot.reads));
    for (size_t i = 0; i < reads.count; ++i) slot.reads[i] = reads.reads[i];
    free(reads.reads);
    slot.offset = type->scalarBits ? nativeReserve(native,8,8) : nativeReserve(native,type->size ? type->size : 1,type->alignment);
    slot.mark = nativeReserve(native,8,8);
    nativeStore(native,31,slot.mark);
    if (!type->scalarBits) {
        // No result is kept yet: ending the slot releases nothing.
        nativeFrameAddress(native,0,slot.offset);
        nativeZero(native,0,type->size);
    }
    NATIVE_PUSH(native->slots,native->slotCount,native->slotCapacity,slot);
}

/* The call typing wrote for `let last: read(at: 9)` stands where `let` does.
 * What stops in it when it runs is said where every call's is, at its `(`. */
static void nativePlaceCall(const RangeNode *node, RangeNode *call)
{
    if (!call || call->kind != RangeNodeCall || !node->source || node->emittedBy || node->rhsEnd <= node->rhsStart) return;
    const char *from = node->source + node->rhsStart, *line = from;
    while (line > node->source && line[-1] != '\n') --line;
    const char *word = node->kind == RangeNodeLet ? "let " : "state ", *let = line + node->column - 1;
    if (let >= from || strncmp(let,word,strlen(word))) return;
    size_t to = strcspn(from,"({\n");
    if (from[to] != '\n') call->column = node->column + (int)(from + to - let);
}

static void nativeStatementBody(Native *native, RangeNode *node)
{
    if (!node) return;
    switch (node->kind) {
    case RangeNodeBlock: nativeBlock(native,node); break;
    case RangeNodeLet: case RangeNodeState: {
        // A filled let the call replaced holds the argument already; its value is not computed.
        // Inlined in itself, a function has the slot of the call around it too, which is another's.
        NativeSlot *replaced = filledLet(native->function,node) ? nativeSlotOf(native,node) : NULL;
        if (replaced && (!native->region || (size_t)(replaced - native->slots) >= native->region->slots)) break;
        RangeNode *type = found(native->key,node)->type;
        int kind = nativeKind(native,type,node);
        if (kind == NativeNone) break;
        // A let known before run names its value, or, holding blocks, is
        // built where it is declared and read in place. A bare name that
        // resolved to a value is a copy; to a type, a requirement.
        EvalFrame root;
        Eval eval = nativeEval(native,&root);
        RangeValue known;
        int builds = node->kind == RangeNodeLet && !native->asWritten && evalDeclared(&eval,&root,node,&known) == EvalNormal
            ? nativeBuilds(native,&known,type,node) : 0;
        if (builds == 1 && nativeKnownSlot(native,node,type,&known)) break;
        RangeNode *value = declarationValue(native->key,node);
        int construction = value == node;
        nativePlaceCall(node,found(native->key,node)->lowered);
        if (kind == NativeScalar) {
            if (construction) nativeConstruct(native,node,type,node->items,node->itemCount,0);
            else if (value) nativeExpression(native,value);
            else { nativeMissing(native,node,"'%s' has no initial value",node->name); break; } /* the type checker rejects it */
            int reg = nativeLocalRegister(native,node,type);
            int32_t offset = nativeNewSlot(native,node,type,kind);
            if (reg) { native->slots[native->slotCount - 1].reg = reg; nativeEmit(native,armMov(reg,0)); }
            else nativeStore(native,0,offset);
            // A state is read and written at its own size, as a binding to it does.
            if (node->kind == RangeNodeState) native->slots[native->slotCount - 1].packed = 1;
            break;
        }
        if (construction) {
            // Arguments are evaluated before the name exists, so construct in place.
            int32_t offset = nativeReserve(native,type->size ? type->size : 1,type->alignment);
            nativeConstruct(native,node,type,node->items,node->itemCount,offset);
            NativeSlot slot = {.declaration=node,.offset=offset,.type=type};
            NATIVE_PUSH(native->slots,native->slotCount,native->slotCapacity,slot);
            nativeUnpack(native,node);
        } else {
            int32_t offset = nativeNewSlot(native,node,type,kind);
            if (!value) nativeMissing(native,node,"'%s' has no initial value",node->name); /* the type checker rejects it */
            else if (nativeExpression(native,value)) {
                int moved = nativeTakeTemp(native);
                nativeFrameAddress(native,1,offset);
                nativeCopyValue(native,1,0,type,!moved);
                if (builds != 2) nativeUnpack(native,node);
            }
        }
        if (builds == 2) nativeKnownStorage(native,node,&known);
        break;
    }
    case RangeNodeAssign: {
        // An inlined call assigned to an unpacked local hands its members over in registers.
        size_t whole = nativeUnpackedName(native,node->a);
        RangeFacts *valueFacts = node->b ? found(native->key,node->b) : NULL;
        RangeNode *wantCall = native->wantCall; size_t wantSlot = native->wantSlot;
        native->gotUnpacked = 0;
        if (whole && valueFacts && !valueFacts->promoted) {
            native->wantCall = valueFacts->lowered ? valueFacts->lowered : node->b;
            native->wantSlot = whole;
        }
        RangeNode *type = nativeExpression(native,node->b);
        native->wantCall = wantCall; native->wantSlot = wantSlot;
        if (type && native->gotUnpacked) { native->gotUnpacked = 0; nativeMark(native,node->a,0); break; }
        if (!type) break;
        int moved = nativeTakeTemp(native);
        NativeSlot *local = nativeRegisterSlot(native,node->a);
        if (local) { nativeEmit(native,armMov(local->reg,0)); nativeMark(native,node->a,0); break; }
        int field = nativeUnpackedField(native,node->a,NULL,NULL);
        if (field) { nativeEmit(native,armMov(field,0)); nativeMark(native,node->a,0); break; }
        if (node->a->kind == RangeNodeName && !found(native->key,node->a)->lowered) {
            NativeSlot *whole = nativeSlotOf(native,found(native->key,node->a)->resolvedDeclaration);
            if (whole && whole->unpacked && whole->type == type) {
                // The new value's members, from its address, into the registers.
                nativeUnpackLoad(native,whole,0);
                nativeMark(native,node->a,0);
                break;
            }
        }
        nativeSave(native,0);
        int frameSlot = 0;
        RangeNode *placed = nativeAddress(native,node->a,&frameSlot);
        if (!placed || nativeKind(native,placed,node) == NativeNone) { nativeRestore(native,1); break; }
        if (!placed->scalarBits && nativeSharesSlots(placed)) {
            // Retain the new value first, then release the one it replaces.
            nativeEmit(native,armPush(0));          /* place: [sp]; the value, held */
            if (!moved) { nativePeek(native,1,1); nativeRetain(native,1,0,placed); }
            nativeEmit(native,armLdr(0,31,0));
            nativeRelease(native,placed);
            nativeEmit(native,armPop(1));
            nativeRestore(native,0);
            nativeCopy(native,1,0,placed->size);
            nativeMark(native,node->a,0);
            break;
        }
        nativeEmit(native,armMov(1,0));
        nativeRestore(native,0);
        nativeStorePlace(native,placed,frameSlot,!moved);
        nativeMark(native,node->a,0);
        break;
    }
    case RangeNodeWhile: {
        // Without a condition, or with one known to hold, the loop ends only
        // at break; with one known not to, it never runs.
        RangeValue known;
        int tested = node->a && !nativeKnown(native,node->a,&known);
        if (node->a && !tested && !evalTruth(known)) break;
        size_t top = native->machine.size, exit = 0;
        nativeEnter(native,1,top);
        (void)exit;
        NativeJumps exits = {0};
        if (tested) nativeBranchesOn(native,node->a,0,&exits);
        RangeNode *proven = native->provenStep, *provenIndex = native->provenIndex, *provenBytes = native->provenBytes;
        if (tested && !native->asWritten) native->provenStep = nativeProvenStep(native,node);
        if (tested && !native->asWritten && native->provenStep) native->provenBytes = nativeProvenIndex(native,node,&native->provenIndex);
        nativeStatement(native,node->b);
        native->provenStep = proven; native->provenIndex = provenIndex; native->provenBytes = provenBytes;
        nativeEmit(native,armB(-(int32_t)((native->machine.size - top) / 4)));
        for (size_t i = 0; i < exits.count; ++i) nativeBranchHere(native,exits.items[i].at,exits.items[i].base);
        free(exits.items);
        nativeLeave(native);
        break;
    }
    case RangeNodeFor:
        nativeStatement(native,node->a); /* the loop it is written as */
        break;
    case RangeNodeBreak: case RangeNodeContinue: {
        // Values that began inside the target end here, then control leaves it.
        int loop = node->kind == RangeNodeContinue;
        size_t index = native->targetCount;
        while (index > 0 && loop && !native->targets[index - 1].loop) --index;
        if (!index) { nativeMissing(native,node,"'%s' has no enclosing target",loop ? "continue" : "break"); break; }
        NativeTarget *target = &native->targets[index - 1];
        nativeEndTemps(native,target->temps);
        nativeReleaseSlots(native,target->slots);
        target = &native->targets[index - 1];
        if (native->valueDepth > target->valueDepth) nativeResetStack(native,target);
        if (loop) nativeEmit(native,armB(-(int32_t)((native->machine.size - target->top) / 4)));
        else {
            NativeJump jump = {.at=nativeEmit(native,armB(0)),.base=armB(0)};
            NATIVE_PUSH(target->breaks,target->breakCount,target->breakCapacity,jump);
        }
        break;
    }
    case RangeNodeReturn: {
        if (native->region) {
            // An inlined body's return: its value into the region's result,
            // the values the body began end, and control leaves the body.
            NativeRegion *region = native->region;
            size_t arm = SIZE_MAX;
            int payload = 0;
            if (region->dispatch && node->a && nativeDispatchCase(native,region->dispatch,node->a,&arm,&payload)) {
                // The case is known: its payload into the dispatch register, then straight to its arm.
                if (payload) {
                    RangeFacts *facts = found(native->key,node->a);
                    if (!nativeExpressionValue(native,facts->lowered ? facts->lowered : node->a)) break;
                    native->resultTemp = -1;
                    nativeEmit(native,armMov(region->dispatch->reg,0));
                }
                nativeEndTemps(native,region->temps);
                nativeReleaseSlots(native,region->slots);
                if (native->valueDepth > region->valueDepth) {
                    region->stackUsed = 1;
                    nativeLoad(native,10,region->stack);
                    nativeEmit(native,armAddImm(31,10,0)); /* mov sp, x10 */
                }
                NativeDispatchJump jump = {.arm=arm,.at=nativeEmit(native,armB(0))};
                NATIVE_PUSH(region->dispatch->jumps,region->dispatch->count,region->dispatch->capacity,jump);
                break;
            }
            if (region->resultUnpacked && node->a) {
                // Each member into its register: a construction's arguments one by one, any other value from its address.
                RangeNode *made = nativeConstruction(native,node->a), *type = region->resultType, *declaration = type->resolvedDeclaration;
                RangeNode *values[16] = {0};
                int direct = made && found(native->key,made)->type == type;
                for (size_t f = 0; direct && f < declaration->itemCount && f < 16; ++f) {
                    if (!region->resultFields[f]) continue;
                    values[f] = constructionArgument(native->key,declaration->items[f],made->items,made->itemCount);
                    RangeNode *given = values[f] ? found(native->key,values[f])->type : NULL;
                    if (!given || given != type->memberTypes[f] || found(native->key,values[f])->promoted) direct = 0;
                }
                if (direct) {
                    for (size_t f = 0; f < declaration->itemCount && f < 16; ++f)
                        if (region->resultFields[f] && nativeExpression(native,values[f])) nativeEmit(native,armMov(region->resultFields[f],0));
                } else if (nativeExpression(native,node->a)) {
                    for (size_t f = 0; f < declaration->itemCount && f < 16; ++f)
                        if (region->resultFields[f]) nativeLoadScalar(native,region->resultFields[f],0,type->memberOffsets[f],type->memberTypes[f]);
                }
                nativeEndTemps(native,region->temps);
                nativeReleaseSlots(native,region->slots);
                if (native->valueDepth > region->valueDepth) {
                    region->stackUsed = 1;
                    nativeLoad(native,10,region->stack);
                    nativeEmit(native,armAddImm(31,10,0)); /* mov sp, x10 */
                }
                NativeJump jump = {.at=nativeEmit(native,armB(0)),.base=armB(0)};
                NATIVE_PUSH(region->returns,region->returnCount,region->returnCapacity,jump);
                break;
            }
            if (region->resultKind == NativeAggregate && region->resultAddress && nativeConstruction(native,node->a)
                && found(native->key,node->a)->type == region->resultType) {
                // Built straight in the result.
                RangeNode *made = nativeConstruct(native,node->a,region->resultType,node->a->items,node->a->itemCount,region->result);
                if (made) nativeFrameAddress(native,region->resultReg,region->result);
                nativeEndTemps(native,region->temps);
                nativeReleaseSlots(native,region->slots);
                if (native->valueDepth > region->valueDepth) {
                    region->stackUsed = 1;
                    nativeLoad(native,10,region->stack);
                    nativeEmit(native,armAddImm(31,10,0)); /* mov sp, x10 */
                }
                NativeJump jump = {.at=nativeEmit(native,armB(0)),.base=armB(0)};
                NATIVE_PUSH(region->returns,region->returnCount,region->returnCapacity,jump);
                break;
            }
            RangeNode *type = node->a ? nativeExpression(native,node->a) : NULL;
            if (type && region->resultKind == NativeScalar && region->resultReg) nativeEmit(native,armMov(region->resultReg,0));
            else if (type && region->resultKind == NativeScalar) nativeStore(native,0,region->result);
            else if (type && region->resultKind == NativeAggregate) {
                int moved = nativeTakeTemp(native);
                if (region->resultAddress && moved) nativeEmit(native,armMov(region->resultReg,0));
                else {
                    nativeFrameAddress(native,1,region->result);
                    nativeCopyValue(native,1,0,region->resultType,!moved);
                    if (region->resultAddress) nativeFrameAddress(native,region->resultReg,region->result);
                }
            }
            nativeEndTemps(native,region->temps);
            nativeReleaseSlots(native,region->slots);
            if (native->valueDepth > region->valueDepth) {
                region->stackUsed = 1;
                nativeLoad(native,10,region->stack);
                nativeEmit(native,armAddImm(31,10,0)); /* mov sp, x10 */
            }
            NativeJump jump = {.at=nativeEmit(native,armB(0)),.base=armB(0)};
            NATIVE_PUSH(region->returns,region->returnCount,region->returnCapacity,jump);
            break;
        }
        // The result moves or is retained into place; then every value in scope ends.
        if (node->a) {
            RangeNode *type = nativeExpression(native,node->a);
            if (type && !type->scalarBits && native->resultSlot) {
                int moved = nativeTakeTemp(native);
                nativeLoad(native,1,native->resultSlot);
                nativeCopyValue(native,1,0,type,!moved);
            }
        }
        // Ending the temporaries leaves them listed: other paths through the
        // enclosing statement, such as a switch expression's other arms, still end them.
        nativeSave(native,0);
        nativeEndTemps(native,0);
        nativeReleaseSlots(native,0);
        nativeRestore(native,0);
        size_t at = nativeEmit(native,armB(0));
        NATIVE_PUSH(native->returns,native->returnCount,native->returnCapacity,at);
        break;
    }
    case RangeNodeExpressionStatement: {
        // A value known before run has no effect: nothing runs.
        RangeValue known;
        if (!nativeKnown(native,node->a,&known)) nativeExpression(native,node->a);
        break;
    }
    case RangeNodeSwitch:
        (void)nativeSwitch(native,node);
        break;
    case RangeNodeDerived:
        nativeKeepLocal(native,node); /* computed where it is read, unless it keeps its result */
        break;
    case RangeNodeFunction: case RangeNodeConstruct:
        nativeMissing(native,node,"nested %s declarations are not implemented natively",rangeNodeKindName(node->kind));
        break;
    default:
        nativeMissing(native,node,"native %s statements are not implemented",rangeNodeKindName(node->kind));
        break;
    }
}

/* ---- switch ----
 * Each subject is evaluated once and kept in a frame slot: a scalar's value,
 * or an aggregate's address. An arm tries its rows in order. A row tests
 * tags and values first, subject by subject, then copies its bindings into
 * the arm's slots (a copy holds its own references), then runs the row's
 * condition; a failed condition ends the bindings. The first match runs its
 * arm, and arms do not fall through. */

typedef struct { int32_t slot; size_t offset; int value; } NativePlace; /* value: the slot holds the scalar itself */
typedef struct { RangeNode *binding; NativePlace place; RangeNode *type; } NativeBind;
typedef struct {
    NativeJump *fails; size_t failCount, failCapacity;
    NativeBind *binds; size_t bindCount, bindCapacity;
} NativeMatch;

/* x0 = the scalar at a place, or the aggregate's address. */
static void nativePlaceLoad(Native *native, NativePlace place, RangeNode *type)
{
    nativeLoad(native,0,place.slot);
    if (place.value) return;
    nativeAddOffset(native,0,0,place.offset);
    if (type->scalarBits) nativeLoadScalar(native,0,0,0,type);
}

static void nativeFail(NativeMatch *match, size_t at, uint32_t base)
{
    NativeJump jump = {.at=at,.base=base};
    NATIVE_PUSH(match->fails,match->failCount,match->failCapacity,jump);
}

static void nativeMatch(Native *native, NativeMatch *match, RangeNode *pattern, NativePlace place, RangeNode *type)
{
    if (!pattern || !type) return;
    switch (pattern->integer) {
    case RangePatternAny: return;
    case RangePatternBind: {
        NativeBind bind = {.binding=pattern->a,.place=place,.type=type};
        NATIVE_PUSH(match->binds,match->bindCount,match->bindCapacity,bind);
        return;
    }
    case RangePatternCase: {
        RangeNode *entry = found(native->key,pattern)->resolvedDeclaration;
        nativePlaceLoad(native,place,type);
        if (type->scalarBits) {
            nativeConstant(native,1,(uint64_t)entry->integer);
            nativeEmit(native,armCmp(0,1));
            nativeFail(match,nativeEmit(native,armBcond(RangeNE,0)),armBcond(RangeNE,0));
            return;
        }
        nativeFail(match,nativeUnlessCase(native,0,type,entry),armBcond(RangeNE,0));
        if (!(pattern->flags & RangeFlagApplication)) return;
        size_t first = nativeFirstField(type->resolvedDeclaration,entry);
        for (size_t j = 0; j < entry->itemCount && j < pattern->itemCount; ++j) {
            RangeNode *inner = pattern->items[j]->a;
            size_t k = first + j;
            if (!inner || inner->integer == RangePatternAny) continue;
            NativePlace field = {.slot=place.slot,.offset=place.offset + type->memberOffsets[k]};
            if (type->memberBoxed[k]) {
                // The field's value is the slot of its block.
                field = (NativePlace){.slot=nativeReserve(native,8,8)};
                nativePlaceLoad(native,place,type);
                nativeAddOffset(native,0,0,type->memberOffsets[k]);
                nativeEmit(native,armLdr(0,0,0));
                nativeEmit(native,armAddImm(0,0,16));
                nativeStore(native,0,field.slot);
            }
            nativeMatch(native,match,inner,field,type->memberTypes[k]);
        }
        return;
    }
    default:
        nativeMissing(native,pattern,"this pattern form is not implemented natively");
    }
}

/* Copies a match's bindings into the slots of the names they bind. A slot
 * that a case test fills may hold an earlier value of the arm (zero when
 * none): that value ends first. */
static void nativeBindMatch(Native *native, NativeMatch *match, int replace)
{
    for (size_t b = 0; b < match->bindCount; ++b) {
        NativeBind *bind = &match->binds[b];
        RangeNode *shared = found(native->key,bind->binding)->resolvedDeclaration, *target = shared ? shared : bind->binding;
        NativeSlot *slot = nativeSlotOf(native,target);
        if (!slot) continue;
        int32_t offset = slot->offset;
        if (replace && !bind->type->scalarBits && nativeSharesSlots(bind->type)) {
            nativeFrameAddress(native,0,offset);
            nativeRelease(native,bind->type);
        }
        nativePlaceLoad(native,bind->place,bind->type);
        if (slot->reg) nativeEmit(native,armMov(slot->reg,0));
        else if (bind->type->scalarBits) nativeStore(native,0,offset);
        else { nativeFrameAddress(native,1,offset); nativeCopyValue(native,1,0,bind->type,1); }
        if (target != bind->binding) {
            NativeSlot alias = {.declaration=bind->binding,.offset=offset,.type=bind->type,.alias=1,.reg=slot->reg};
            NATIVE_PUSH(native->slots,native->slotCount,native->slotCapacity,alias);
        }
    }
}

/* `phase = .failed(let reason)`: x0 = 1 when the subject holds the case and
 * its payload matches, its bindings copied into their slots; else 0. The
 * subject's temporaries end here. */
static RangeNode *nativeCaseTest(Native *native, RangeNode *test)
{
    size_t temps = native->tempCount;
    RangeNode *type = nativeExpression(native,test->a);
    if (!type) return NULL;
    int kind = nativeKind(native,type,test->a);
    if (kind == NativeNone) return NULL;
    NativePlace place = {.slot=nativeReserve(native,8,8),.value=kind == NativeScalar};
    nativeStore(native,0,place.slot);
    NativeMatch match = {0};
    nativeMatch(native,&match,test->b,place,type);
    nativeBindMatch(native,&match,1);
    nativeConstant(native,0,1);
    size_t done = nativeEmit(native,armB(0));
    for (size_t f = 0; f < match.failCount; ++f) nativeBranchHere(native,match.fails[f].at,match.fails[f].base);
    nativeConstant(native,0,0);
    nativeBranchHere(native,done,armB(0));
    free(match.fails); free(match.binds);
    if (native->tempCount != temps) {
        nativeEmit(native,armPush(0));
        nativeReleaseTemps(native,temps);
        nativeEmit(native,armPop(0));
    }
    native->resultTemp = -1;
    return found(native->key,test)->type;
}

/* The arm a switch runs when the choice is known before run, its bindings
 * known with it; the arm count when no arm runs; SIZE_MAX when the choice
 * is left to run. */
static size_t nativeKnownArm(Native *native, RangeNode *node, EvalFrame *arm)
{
    EvalFrame root;
    Eval eval = nativeEval(native,&root);
    size_t chosen;
    if (native->asWritten || evalChoose(&eval,&root,node,arm,&chosen) != EvalNormal) return SIZE_MAX;
    if (chosen == node->itemCount) return (node->flags & RangeFlagValue) ? SIZE_MAX : chosen;
    RangeNode *entry = node->items[chosen];
    for (size_t j = 0; entry->c && j < entry->c->itemCount; ++j) {
        RangeNode *binding = entry->c->items[j], *type = found(native->key,binding)->type;
        RangeValue *value = evalNamed(arm,binding);
        if (!value || nativeBuilds(native,value,type,binding) != 1) return SIZE_MAX;
    }
    return chosen;
}

/* A switch statement, or a switch expression (RangeFlagValue): each arm that
 * yields leaves the value in one frame slot, a scalar or the aggregate itself
 * holding its own references, which the expression then is, as a temporary.
 * Only the chosen arm is evaluated; when the choice is known before run,
 * only that arm is compiled, with nothing tested. Returns the expression's
 * type. */
/* ---- calls on a macro's values ----
 * `view.content(within: environment)` on a @view value is lowered to a
 * switch with one arm per type applying the macro, each calling that type's
 * own function with the same arguments (typeFaceRead). Where every arm is
 * such a call and all return what the call gives, it is compiled as one
 * call: the receiver's address and the arguments are passed once, to a
 * subroutine per set of functions that reads the case the value holds and
 * calls its function on the value in place. A receiver an argument's call
 * could write is held first, as any call's is. */

/* The call an arm of such a switch makes, or NULL when it is another arm. */
static RangeNode *nativeFaceArmCall(RangeNode *entry)
{
    if (entry->itemCount != 1 || !entry->c || entry->c->itemCount != 1) return NULL;
    RangeNode *pattern = entry->items[0];
    if (pattern->kind != RangeNodePattern || pattern->integer != RangePatternCase || pattern->b
        || (pattern->flags & (RangeFlagApplication | RangeFlagImplicit)) != (RangeFlagApplication | RangeFlagImplicit)) return NULL;
    RangeNode *call = entry->a;
    if (!call && entry->b && entry->b->itemCount == 1 && entry->b->items[0]->kind == RangeNodeExpressionStatement) call = entry->b->items[0]->a;
    if (!call || call->kind != RangeNodeCall || !call->a || call->a->kind != RangeNodeMemberAccess) return NULL;
    RangeNode *receiver = call->a->a, *held = entry->c->items[0];
    if (!receiver || receiver->kind != RangeNodeName || !held->name || !same(held->name,"face value") || !same(receiver->name,held->name)) return NULL;
    return call;
}

/* The arms of `node` as the functions one call reaches, or 0 when it is not
 * compiled as one call. `output` is what each of them returns. */
static size_t nativeFaceArms(Native *native, RangeNode *node, RangeNode *valueType, NativeFaceArm **arms, RangeNode **output)
{
    int value = (node->flags & RangeFlagValue) != 0;
    if (node->c || !node->a || !node->itemCount) return 0;
    for (size_t i = 0; i < node->itemCount; ++i) if (!nativeFaceArmCall(node->items[i])) return 0;
    NativeFaceArm *found_ = rangeArenaAllocate(native->report->arena,node->itemCount * sizeof(*found_));
    for (size_t i = 0; i < node->itemCount; ++i) {
        RangeNode *entry = node->items[i], *call = nativeFaceArmCall(entry);
        RangeFacts *facts = found(native->key,call->a), *whole = found(native->key,call);
        RangeNode *target = facts->resolvedDeclaration, *key = facts->specialization;
        if (callForm(target) != CallFunction || nativeInlined(target) || (target->flags & (RangeFlagBuiltin | RangeFlagExtern))
            || target == native->liveEntry || whole->lowered || whole->promoted || call->itemCount + 1 > 8) return 0;
        uint64_t shape;
        RangeNode **inputs = nativeInputs(native,target,call,&shape);
        for (size_t j = 0; j < call->itemCount; ++j) if (inputs[j] && (inputs[j]->flags & RangeFlagBinding)) return 0;
        RangeNode *result = found(key,target)->type, *self = found(native->key,entry->c->items[0])->type;
        if (i ? result != *output : (value && result != valueType)) return 0;
        if (!self || nativeKind(native,self,call) != NativeAggregate) return 0;
        *output = result;
        found_[i] = (NativeFaceArm){.entry=found(native->key,entry->items[0])->resolvedDeclaration,.function=target,.key=key,.self=self,.shape=shape};
        if (!found_[i].entry) return 0;
    }
    *arms = found_;
    return node->itemCount;
}

/* The subroutine for these arms over the values `type`: one for each set. */
static void nativeCallFace(Native *native, RangeNode *type, NativeFaceArm *arms, size_t count)
{
    size_t index = native->helperCount;
    for (size_t i = 0; i < native->helperCount && index == native->helperCount; ++i) {
        NativeHelper *helper = &native->helpers[i];
        if (helper->block != NativeFaceCall || helper->type != type || helper->armCount != count) continue;
        size_t same_ = 0;
        while (same_ < count && helper->arms[same_].entry == arms[same_].entry && helper->arms[same_].function == arms[same_].function
               && helper->arms[same_].key == arms[same_].key && helper->arms[same_].self == arms[same_].self
               && helper->arms[same_].shape == arms[same_].shape) ++same_;
        if (same_ == count) index = i;
    }
    if (index == native->helperCount) {
        NativeHelper helper = {.type=type,.block=NativeFaceCall,.arms=arms,.armCount=count};
        NATIVE_PUSH(native->helpers,native->helperCount,native->helperCapacity,helper);
    }
    NativeHelperCall call = {.at=nativeEmit(native,armBl(0)),.helper=index};
    NATIVE_PUSH(native->helperCalls,native->helperCallCount,native->helperCallCapacity,call);
}

/* The call itself, the receiver's address in x0 and of `type`. Returns 0
 * when the values do not hold each type's value in place, and nothing was
 * emitted; else 1, with `*failed` set when an argument was reported. */
static int nativeFaceCall(Native *native, RangeNode *node, RangeNode *type, NativeFaceArm *arms, size_t count, RangeNode *output, int *failed)
{
    RangeNode *declaration = type->resolvedDeclaration, *call = nativeFaceArmCall(node->items[0]);
    if (!type->variantTag || !type->memberOffsets || nativeKind(native,type,node) != NativeAggregate) return 0;
    for (size_t i = 0; i < count; ++i) {
        size_t field = nativeFirstField(declaration,arms[i].entry);
        if (arms[i].entry->itemCount != 1 || type->memberOffsets[field] == SIZE_MAX || type->memberTypes[field] != arms[i].self) return 0;
        arms[i].at = type->memberOffsets[field];
        arms[i].boxed = type->memberBoxed && type->memberBoxed[field];
    }
    *failed = 1;
    if (nativeLaterWrites(native,node->a,call,0)) nativeHold(native,type,node->a);
    nativeSave(native,0);
    for (size_t i = 0; i < call->itemCount; ++i) {
        // An argument is its value where it is written, as in any call.
        RangeNode *value = call->items[i]->a, *given = nativeExpression(native,value);
        if (!given) return 1;
        if (nativeLaterWrites(native,value,call,i + 1)) nativeHold(native,given,value);
        nativeSave(native,0);
    }
    int outputKind = output ? nativeKind(native,output,call) : NativeNone;
    int32_t result = 0;
    if (outputKind == NativeAggregate) result = nativeReserve(native,output->size ? output->size : 1,output->alignment);
    for (size_t i = call->itemCount + 1; i-- > 0;) nativeRestore(native,(int)i);
    if (result) nativeFrameAddress(native,8,result);
    nativeCallFace(native,type,arms,count);
    native->resultTemp = -1;
    if (result) { nativeTrackTemp(native,result,output); nativeFrameAddress(native,0,result); }
    *failed = 0;
    return 1;
}

static RangeNode *nativeSwitch(Native *native, RangeNode *node)
{
    int value = (node->flags & RangeFlagValue) != 0;
    RangeNode *valueType = value ? found(native->key,node)->type : NULL;
    int valueKind = value ? nativeKind(native,valueType,node) : NativeNone;
    if (value && valueKind == NativeNone) return NULL;
    EvalFrame arm;
    size_t known = nativeKnownArm(native,node,&arm);
    // Each subject is evaluated once, in order, into its own slot.
    size_t width = node->c ? node->c->itemCount : 1;
    // A switch over conditions has no subjects; the arrays keep one entry.
    NativePlace places[width ? width : 1];
    RangeNode *types[width ? width : 1];
    // One subject that is a call: its returns may branch straight into the arms.
    NativeDispatch dispatch = {0};
    size_t dispatchBase = native->slotCount;
    // A call on a macro's values: one call, where its arms allow it.
    NativeFaceArm *faceArms = NULL;
    RangeNode *faceOutput = NULL;
    size_t faceCount = known == SIZE_MAX ? nativeFaceArms(native,node,valueType,&faceArms,&faceOutput) : 0;
    if (known == SIZE_MAX && !faceCount && !value && width == 1 && !node->c && node->a) {
        RangeFacts *facts = found(native->key,node->a);
        RangeNode *runs = facts->lowered ? facts->lowered : node->a, *type = facts->type;
        if (runs->kind == RangeNodeCall && !facts->promoted && type && type->variantTag && !nativeSharesSlots(type)) {
            for (int r = NativeLastSaved; r >= NativeFirstSaved + native->held && !dispatch.reg; --r)
                if (!nativeLocalIn(native,r)) dispatch.reg = r;
            if (dispatch.reg) {
                dispatch = (NativeDispatch){.node=node,.call=runs,.type=type,.key=native->key,.reg=dispatch.reg};
                NativeSlot held = {.reg=dispatch.reg};
                NATIVE_PUSH(native->slots,native->slotCount,native->slotCapacity,held);
                native->registers |= 1u << dispatch.reg;
                native->pendingDispatch = &dispatch;
            }
        }
    }
    for (size_t k = 0; known == SIZE_MAX && k < width; ++k) {
        RangeNode *subject = node->c ? node->c->items[k] : node->a;
        types[k] = nativeExpression(native,subject);
        native->pendingDispatch = NULL;
        if (!types[k]) { free(dispatch.jumps); native->slotCount = dispatchBase; return NULL; }
        int kind = nativeKind(native,types[k],subject);
        if (kind == NativeNone) return NULL;
        if (faceCount) {
            int failed = 0;
            if (nativeFaceCall(native,node,types[k],faceArms,faceCount,faceOutput,&failed)) return failed ? NULL : valueType;
        }
        places[k] = (NativePlace){.slot=nativeReserve(native,8,8),.value=kind == NativeScalar};
        nativeStore(native,0,places[k].slot);
    }
    int32_t result = valueKind == NativeAggregate ? nativeReserve(native,valueType->size ? valueType->size : 1,valueType->alignment)
                   : valueKind == NativeScalar ? nativeReserve(native,8,8) : 0;
    native->valueDepth += value;
    NativeJump *ends = NULL;
    size_t endCount = 0, endCapacity = 0;
    for (size_t i = 0; i < node->itemCount; ++i) {
        RangeNode *entry = node->items[i];
        size_t scope = native->slotCount;
        if (known != SIZE_MAX && i != known) continue;
        for (size_t j = 0; entry->c && j < entry->c->itemCount; ++j) {
            RangeNode *binding = entry->c->items[j], *bindingType = found(native->key,binding)->type;
            int bindingKind = nativeKind(native,bindingType,binding);
            if (bindingKind == NativeNone) continue;
            if (known != SIZE_MAX) { nativeKnownSlot(native,binding,bindingType,evalNamed(&arm,binding)); continue; }
            int reg = bindingKind == NativeScalar ? nativeLocalRegister(native,binding,bindingType) : 0;
            int32_t offset = nativeNewSlot(native,binding,bindingType,bindingKind);
            native->slots[native->slotCount - 1].reg = reg;
            // A condition's case tests fill the slot, and a failed one leaves
            // it empty: it starts empty, so ending it is always safe.
            if (bindingKind == NativeAggregate && nativeSharesSlots(bindingType)) {
                nativeFrameAddress(native,0,offset);
                nativeZero(native,0,bindingType->size);
            }
        }
        size_t bound = native->slotCount;
        NativeJump *bodies = NULL;
        size_t bodyCount = 0, bodyCapacity = 0;
        int fallible = known == SIZE_MAX && !(entry->flags & RangeFlagLiteral);
        for (size_t j = 0; fallible && j < entry->itemCount; ++j) {
            RangeNode *pattern = entry->items[j], *patterns[width ? width : 1];
            NativeMatch match = {0};
            patternRow(pattern,patterns,width);
            for (size_t k = 0; k < width; ++k) nativeMatch(native,&match,patterns[k],places[k],types[k]);
            nativeBindMatch(native,&match,0);
            if (pattern->b) {
                NativeJumps taken = {0};
                nativeBranchesOn(native,pattern->b,1,&taken);
                for (size_t t = 0; t < taken.count; ++t) NATIVE_PUSH(bodies,bodyCount,bodyCapacity,taken.items[t]);
                free(taken.items);
                nativeReleaseSlots(native,scope); /* the condition failed: its bindings end */
                nativeFail(&match,nativeEmit(native,armB(0)),armB(0));
            } else {
                NativeJump body = {.at=nativeEmit(native,armB(0)),.base=armB(0)};
                NATIVE_PUSH(bodies,bodyCount,bodyCapacity,body);
            }
            native->slotCount = bound;
            for (size_t f = 0; f < match.failCount; ++f) nativeBranchHere(native,match.fails[f].at,match.fails[f].base);
            free(match.fails); free(match.binds);
        }
        size_t next = fallible ? nativeEmit(native,armB(0)) : 0;
        // Returns that dispatched to this arm enter here, filling its binding.
        int entered = 0;
        for (size_t d = 0; d < dispatch.count; ++d)
            if (dispatch.jumps[d].arm == i) { nativeBranchHere(native,dispatch.jumps[d].at,armB(0)); entered = 1; }
        if (entered) {
            RangeNode *binding = NULL;
            RangeNode *row = entry->itemCount == 1 ? entry->items[0] : NULL, *pattern = NULL;
            patternRow(row,&pattern,1);
            if (pattern && pattern->integer == RangePatternCase) {
                (void)nativeDispatchArm(&dispatch,found(native->key,pattern)->resolvedDeclaration,&binding);
                NativeSlot *slot = binding ? nativeSlotOf(native,binding) : NULL;
                if (slot && slot->reg) nativeEmit(native,armMov(slot->reg,dispatch.reg));
                else if (slot) nativeStore(native,dispatch.reg,slot->offset);
            }
        }
        for (size_t b = 0; b < bodyCount; ++b) nativeBranchHere(native,bodies[b].at,bodies[b].base);
        free(bodies);
        if (entry->a) {
            // The arm's value moves, or is retained, into the result; the
            // arm's temporaries end before it joins the others.
            size_t temps = native->tempCount;
            if (nativeExpression(native,entry->a)) {
                if (valueKind == NativeScalar) nativeStore(native,0,result);
                else {
                    int moved = nativeTakeTemp(native);
                    nativeFrameAddress(native,1,result);
                    nativeCopyValue(native,1,0,valueType,!moved);
                }
            }
            nativeReleaseTemps(native,temps);
        } else nativeBlock(native,entry->b);
        nativeReleaseSlots(native,scope);
        native->slotCount = scope;
        if (known != SIZE_MAX) break;
        NativeJump end = {.at=nativeEmit(native,armB(0)),.base=armB(0)};
        NATIVE_PUSH(ends,endCount,endCapacity,end);
        if (fallible) nativeBranchHere(native,next,armB(0));
    }
    for (size_t i = 0; i < endCount; ++i) nativeBranchHere(native,ends[i].at,ends[i].base);
    free(ends);
    free(dispatch.jumps);
    if (dispatch.reg) native->slotCount = dispatchBase;
    native->valueDepth -= value;
    if (valueKind == NativeScalar) {
        nativeLoad(native,0,result);
        native->resultTemp = -1;
    } else if (valueKind == NativeAggregate) {
        nativeTrackTemp(native,result,valueType);
        nativeFrameAddress(native,0,result);
    }
    return valueType;
}

/* A block that gives a value, its a, once its lines have run: what typing
 * lowers a list of values to. The value is a temporary, moved or retained
 * out of the block before its locals end. */
static RangeNode *nativeGiven(Native *native, RangeNode *block)
{
    RangeNode *type = found(native->key,block)->type;
    if (nativeKind(native,type,block) != NativeAggregate) return NULL;
    int32_t result = nativeReserve(native,type->size ? type->size : 1,type->alignment);
    size_t scope = native->slotCount, temps = native->tempCount;
    ++native->valueDepth;
    for (size_t i = 0; i < block->itemCount; ++i) {
        nativeIsland(native);
        nativeStatement(native,block->items[i]);
    }
    if (nativeExpression(native,block->a)) {
        int moved = nativeTakeTemp(native);
        nativeFrameAddress(native,1,result);
        nativeCopyValue(native,1,0,type,!moved);
    }
    nativeReleaseTemps(native,temps);
    nativeReleaseSlots(native,scope);
    native->slotCount = scope;
    --native->valueDepth;
    nativeTrackTemp(native,result,type);
    nativeFrameAddress(native,0,result);
    return type;
}

/* One function instance or the entry block: frame, receiver, parameters,
 * body, epilogue. A body that ends without returning returns zero. */
static void nativeFunction(Native *native, NativeInstance *instance)
{
    RangeNode *function = instance->function;
    instance->offset = native->machine.size;
    instance->compiled = 1;
    native->function = function;
    native->key = instance->key;
    native->targetCount = 0;
    native->self = instance->self;
    native->owner = instance->self ? instance->self->resolvedDeclaration : NULL;
    native->slotCount = 0; native->returnCount = 0; native->frame = 0;
    native->valueDepth = 0; native->stackResetCount = 0;
    native->held = 0; native->registers = 0;
    native->tempCount = 0; native->resultTemp = -1;
    native->selfSlot = 0; native->resultSlot = 0; native->selfUnpacked = 0; native->building = 0;
    native->region = NULL; native->closureCount = 0; native->hiddenCount = 0;
    native->serial = ++native->serials; native->foldCount = 0; /* what is known is found afresh */
    if (native->folds) memset(native->folds,0,native->foldCapacity * sizeof(*native->folds));
    nativeEmit(native,armPushFrame());
    nativeEmit(native,armAddImm(29,31,0)); /* mov x29, sp */
    size_t frameHigh = nativeEmit(native,armSubImmHigh(31,31,0));
    size_t frameLow = nativeEmit(native,armSubImm(31,31,0));
    // The registers that hold values are saved at the bottom of the frame, once
    // the body shows how many it uses; the rest of these stay no-ops.
    size_t saves = native->machine.size;
    for (int r = NativeFirstSaved; r < NativeLastSaved; r += 2) nativeEmit(native,armNop());
    RangeNode *body = function->kind == RangeNodeMain ? function->a : function->a;
    native->output = found(native->key,function)->type;
    int outputKind = native->output ? nativeKind(native,native->output,function) : NativeScalar;
    if (outputKind == NativeAggregate) { native->resultSlot = nativeReserve(native,8,8); nativeStore(native,8,native->resultSlot); }
    int base = 0;
    if (native->owner) {
        native->selfSlot = nativeReserve(native,8,8);
        nativeStore(native,0,native->selfSlot);
        nativeMirrorSlot(native,native->selfSlot,0);
        base = 1;
    }
    if (function->kind == RangeNodeFunction) {
        RangeNode **inputs;
        size_t count = nativeShapeInputs(native,function,instance->shape,&inputs);
        if (count + (size_t)base > 8) nativeMissing(native,function,"functions with more than 8 parameters are not implemented");
        for (size_t i = 0; i < count && i + (size_t)base < 8; ++i) {
            RangeNode *parameter = inputs[i], *type = found(native->key,parameter)->type;
            int kind = nativeKind(native,type,parameter);
            if (kind == NativeNone) continue;
            int reg = (int)i + base;
            if (parameter->flags & RangeFlagBinding) {
                // The register holds the address of the state the caller passed with $.
                nativeBindingSlot(native,parameter,type,reg);
                continue;
            }
            int local = kind == NativeScalar ? nativeLocalRegister(native,parameter,type) : 0;
            int32_t offset = nativeNewSlot(native,parameter,type,kind);
            // x0-x7 still hold the later parameters: copy through x14 and x15.
            if (local) { native->slots[native->slotCount - 1].reg = local; nativeEmit(native,armMov(local,reg)); }
            else if (kind == NativeScalar) nativeStore(native,reg,offset);
            else { nativeEmit(native,armAddImm(14,reg,0)); nativeFrameAddress(native,15,offset); nativeCopyValue(native,15,14,type,1); }
        }
    }
    nativeBlock(native,body);
    nativeReleaseSlots(native,0); /* parameters */
    nativeEmit(native,armMovz(0,0,0));
    for (size_t i = 0; i < native->returnCount; ++i) nativeBranchHere(native,native->returns[i],armB(0));
    int pairs = 0;
    for (int r = NativeFirstSaved; r < NativeLastSaved; r += 2) pairs += (native->registers >> r & 3u) != 0;
    size_t bytes = ((size_t)native->frame + 15) / 16 * 16 + (size_t)pairs * 16;
    if (pairs) {
        // Saved at the frame's bottom, sp = x29 - bytes, in the prologue's no-ops.
        nativeEmit(native,armAddImm(31,29,0));
        if (bytes >> 12) nativeEmit(native,armSubImmHigh(31,31,(uint32_t)(bytes >> 12)));
        nativeEmit(native,armSubImm(31,31,(uint32_t)(bytes & 0xFFF)));
        int at = 0;
        for (int r = NativeFirstSaved; r < NativeLastSaved; r += 2) {
            if (!(native->registers >> r & 3u)) continue;
            nativeEmit(native,armLdp(r,r + 1,31,16 * at));
            rangePatch(&native->machine,saves + 4 * (size_t)at,armStp(r,r + 1,31,16 * at));
            ++at;
        }
    }
    nativeEmit(native,armAddImm(31,29,0)); /* mov sp, x29 */
    nativeEmit(native,armPopFrame());
    nativeEmit(native,armRet());
    if (bytes >> 24) nativeMissing(native,function,"frames beyond 16 MB are not implemented");
    rangePatch(&native->machine,frameHigh,bytes >> 12 ? armSubImmHigh(31,31,(uint32_t)(bytes >> 12)) : armAddImm(31,31,0));
    rangePatch(&native->machine,frameLow,armSubImm(31,31,(uint32_t)(bytes & 0xFFF)));
    for (size_t i = 0; i < native->stackResetCount; ++i) {
        size_t at = native->stackResets[i];
        rangePatch(&native->machine,at,bytes >> 12 ? armSubImmHigh(31,29,(uint32_t)(bytes >> 12)) : armAddImm(31,29,0));
        rangePatch(&native->machine,at + 4,armSubImm(31,31,(uint32_t)(bytes & 0xFFF)));
    }
}

/* A branch whose target is an unconditional branch goes to that one's
 * target instead, once every branch is in place; the branch it skipped stays,
 * unreached or reached some other way. Trap branches, not yet patched, point
 * at themselves and are left alone. */
static uint32_t nativeWord(const Native *native, size_t at)
{
    const uint8_t *b = native->machine.bytes + at;
    return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

static void nativeThreadBranches(Native *native)
{
    size_t size = native->machine.size, island = 0;
    for (size_t at = 0; at + 4 <= size; at += 4) {
        // Trap messages and texts sit after each function: they are not code.
        while (island < native->dataCount && native->data[island].to <= at) ++island;
        if (island < native->dataCount && at >= native->data[island].from) { at = native->data[island].to - 4; continue; }
        uint32_t w = nativeWord(native,at);
        int wide = (w & 0xFC000000u) == 0x14000000u;                                  /* b */
        int narrow = (w & 0xFF000010u) == 0x54000000u || (w & 0x7E000000u) == 0x34000000u; /* b.cond, cbz, cbnz */
        if (!wide && !narrow) continue;
        int64_t offset = wide ? (int64_t)((int32_t)(w << 6) >> 6) : (int64_t)((int32_t)(w << 8) >> 13);
        int64_t target = (int64_t)at + offset * 4, start = target;
        for (int hops = 0; hops < 8 && target >= 0 && target + 4 <= (int64_t)size; ++hops) {
            uint32_t next = nativeWord(native,(size_t)target);
            if ((next & 0xFC000000u) != 0x14000000u) break;
            int64_t further = target + (int64_t)((int32_t)(next << 6) >> 6) * 4;
            if (further == target) break;
            target = further;
        }
        if (target == start) continue;
        int64_t words = (target - (int64_t)at) / 4;
        if (wide && words >= -(1 << 25) && words < (1 << 25)) rangePatch(&native->machine,at,(w & 0xFC000000u) | ((uint32_t)words & 0x3FFFFFFu));
        else if (narrow && words >= -(1 << 18) && words < (1 << 18)) rangePatch(&native->machine,at,(w & 0xFF00001Fu) | ((uint32_t)words & 0x7FFFFu) << 5);
    }
}

/* Trap stubs: write the message to stderr, then exit with status 134, as an
 * abort would, without the delay of a crash report. Text and known values
 * follow; a branch or adr reaches them within 1 MB. */
static void nativeTraps(Native *native)
{
    size_t *messages = calloc(native->trapCount ? native->trapCount : 1,sizeof(*messages)), far = 0;
    if (!messages) abort();
    size_t firstTrap = native->trapsPlaced, firstText = native->textsPlaced;
    for (size_t i = firstTrap; i < native->trapCount; ++i) {
        NativeTrap *trap = &native->traps[i];
        int32_t words = (int32_t)((native->machine.size - trap->at) / 4);
        if (native->machine.size - trap->at > far) far = native->machine.size - trap->at;
        if (words >= 1 << 18) nativeMissing(native,native->function,"a trap more than 1 MB after its test is not implemented");
        rangePatch(&native->machine,trap->at,trap->branch | ((uint32_t)words & 0x7FFFFu) << 5);
        messages[i] = nativeEmit(native,armAdr(1,0));
        if (trap->element) {
            nativeConstant(native,4,strlen(trap->message));
            nativeCallHelper(native,NULL,NativeNoElement);
            continue;
        }
        nativeEmit(native,armMovz(0,2,0));
        nativeConstant(native,2,strlen(trap->message));
        rangeCallImport(&native->machine,"_write");
        nativeEmit(native,armMovz(0,134,0));
        rangeCallImport(&native->machine,"_exit");
    }
    size_t data = native->machine.size;
    for (size_t i = firstTrap; i < native->trapCount; ++i) {
        size_t text = rangeEmitBytes(&native->machine,native->traps[i].message,strlen(native->traps[i].message));
        if (text - messages[i] >= (size_t)1 << 20) nativeMissing(native,native->function,"a trap message more than 1 MB after its trap is not implemented");
        rangePatch(&native->machine,messages[i],armAdr(1,(int32_t)(text - messages[i])));
    }
    for (size_t i = firstText; i < native->textCount; ++i) {
        size_t text = rangeEmitBytes(&native->machine,native->texts[i].bytes,native->texts[i].length);
        rangePatch(&native->machine,native->texts[i].at,armAdr(1,(int32_t)(text - native->texts[i].at)));
        if (text - native->texts[i].at > far) far = text - native->texts[i].at;
    }
    rangeAlign(&native->machine,4); /* code may follow */
    if (native->machine.size > data) {
        NATIVE_PUSH(native->data,native->dataCount,native->dataCapacity,((NativeData){data,native->machine.size}));
    }
    native->trapsPlaced = native->trapCount;
    native->textsPlaced = native->textCount;
    native->islandTraps = native->trapCount;
    native->islandTexts = native->textCount;
    native->islandBulk = 0;
    if (far >= (size_t)1 << 20) nativeMissing(native,native->function,"a function whose code reaches a trap or its data more than 1 MB away is not implemented");
    free(messages);
}

/* A specialization over graph constructs or macro types (Array<Macro> and
 * Array<@member> in the grammar) holds compile-time graph values that C
 * provides; it has no runtime instance. */
static int nativeGraphValues(Native *native, const RangeNode *type)
{
    return macroTimeType(native->typer,type);
}

/* A construct's methods are compiled for its own specialization, as they
 * were typed there. A generic construct's, as a generic function's, are
 * compiled per specialization when called, under its key, so Array<Point>'s
 * `=`, and Point's `=` with it, exist only if such arrays are compared. */
static void nativeMethods(Native *native, RangeNode *construct)
{
    RangeNode *self = ownSpecialization(native->typer,construct);
    if (!self || nativeGraphValues(native,self)) return;
    for (size_t j = 0; j < construct->itemCount; ++j) {
        RangeNode *function = construct->items[j];
        // A type's function '=' is compiled only when the type is compared.
        if (function->kind == RangeNodeFunction && !(function->flags & (RangeFlagBuiltin | RangeFlagExtern))
            && !same(function->name,"=") && !genericTemplate(function) && !nativeInlined(function))
            nativeInstance(native,function,NULL,self,0);
    }
}

/* A live host lends its state to a replacement for one call. Compare the
 * actual storage graph, not just sizeof(root): a changed array element,
 * union tag, boxed field or cached derived value can leave that unchanged.
 * Number nodes in traversal order so recursive types terminate and unrelated
 * declarations don't enter the contract. */
typedef struct {
    FILE *out;
    RangeNode **types;
    size_t count, capacity;
} LiveLayout;

static void liveType(Native *native, LiveLayout *layout, RangeNode *type)
{
    for (size_t i = 0; i < layout->count; ++i)
        if (layout->types[i] == type) { fprintf(layout->out,"@%zu;",i); return; }
    if (!type || !layoutOf(native->typer,type,native->liveEntry)) {
        nativeMissing(native,native->liveEntry,"live state has no concrete layout");
        return;
    }
    NATIVE_PUSH(layout->types,layout->count,layout->capacity,type);
    RangeNode *decl = type->resolvedDeclaration;
    FILE *out = layout->out;
    char name[512];
    describeType(name,sizeof(name),type);
    fprintf(out,"%zu:%s:%zu,%zu,%d,%d,%d,%d,%d{",strlen(name),name,type->size,type->alignment,
            type->scalarBits,type->scalarSigned,type->scalarFloat,type->variantTag,bytesType(type));
    for (size_t i = 0, k = 0; i < decl->itemCount; ++i) {
        RangeNode *item = decl->items[i];
        if (type->variantTag) {
            if (item->kind != RangeNodeEnumCase) continue;
            fprintf(out,"case:%s:%lld;",item->name,(long long)item->integer);
            for (size_t j = 0; j < item->itemCount; ++j, ++k) {
                const char *field = item->items[j]->name;
                fprintf(out,"%s:%zu:%d;",field ? field : "",type->memberOffsets[k],type->memberBoxed[k]);
                liveType(native,layout,type->memberTypes[k]);
            }
        } else if (type->memberOffsets && type->memberOffsets[i] != SIZE_MAX) {
            int many = !!(item->flags & RangeFlagMany);
            fprintf(out,"%d:%s:%zu:%d;",item->kind,item->name,type->memberOffsets[i],many);
            RangeNode *member = many ? manyElement(native->typer,type,item)
                : item->kind == RangeNodeBinding ? memberTypeIn(native->typer,type,item) : type->memberTypes[i];
            if (many && member) fprintf(out,"partitioned:%d;",nativePartitioned(member));
            liveType(native,layout,member);
        }
    }
    fputc('}',out);
}

static size_t liveContract(Native *native)
{
    char *bytes = NULL;
    size_t size = 0;
    LiveLayout layout = {.out=open_memstream(&bytes,&size)};
    if (!layout.out) abort();
    RangeNode *entry = native->liveEntry;
    fprintf(layout.out,"1:%s:",entry->name);
    liveType(native,&layout,entry->items[0]->type);
    // The host owns the compiled GPU library, not the replacement.
    if (native->typer->metal) fwrite(native->typer->metal,1,native->typer->metalLength,layout.out);
    if (fclose(layout.out)) abort();
    size_t offset = rangeEmitBytes(&native->machine,bytes,size + 1);
    rangeAlign(&native->machine,4);
    free(layout.types);
    free(bytes);
    return offset;
}

/* Compile the entry block and every function and specialization instance its
 * emitted code calls; write the executable when nothing is missing. With
 * `asWritten`, or without an entry block, every function and every method of
 * every concrete specialization is compiled, reached or not, GPU functions
 * aside; with
 * `asWritten`, every expression is compiled as written: nothing is filled in
 * before run. Returns 1 when an executable was written. */
int emitNative(SourceReport *report, Typer *typer, const char *path, int asWritten, int checking, int tracing, int object, const char *live)
{
    Native native = {.report=report,.typer=typer,.asWritten=asWritten,.checking=checking,.tracing=tracing};
    RangeNode *entry = NULL;
    size_t entries = 0;
    for (size_t u = 0; u < report->count; ++u) for (size_t i = 0; i < report->units[u]->itemCount; ++i)
        if (report->units[u]->items[i]->kind == RangeNodeMain && appliesBuiltin(report->units[u]->items[i],BuiltinMain)) { entry = report->units[u]->items[i]; ++entries; }
    if (entries > 1) { sourceDiagnostic(report,entry,0,"entry","@main is applied to %zu blocks; a program has one",entries); return 0; }
    // Opt-in for development objects only. Emit only the reachable graph
    // of the host startup and the live entry, not every library method.
    if (live) {
        for (size_t u = 0; u < report->count; ++u) for (size_t i = 0; i < report->units[u]->itemCount; ++i) {
            RangeNode *item = report->units[u]->items[i];
            if (item->kind != RangeNodeFunction || item->typeName || !same(item->name,live)) continue;
            if (native.liveEntry || genericTemplate(item) || item->itemCount != 1 ||
                !(item->items[0]->flags & RangeFlagBinding) || item->type || !item->a) {
                sourceDiagnostic(report,item,0,"entry","live entry must be one void function with a single binding");
                return 0;
            }
            native.liveEntry = item;
        }
        if (!native.liveEntry) { sourceDiagnostic(report,NULL,0,"entry","missing live entry '%s'",live); return 0; }
    }
    if (entry) nativeInstance(&native,entry,NULL,NULL,0);
    if (live) nativeInstance(&native,native.liveEntry,NULL,NULL,0);
    // Compiled as written, or without an entry block, every function is
    // compiled, reached or not; otherwise only what the entry block reaches.
    if (!live && (asWritten || !entry || object)) {
        for (size_t u = 0; u < report->count; ++u) for (size_t i = 0; i < report->units[u]->itemCount; ++i) {
            RangeNode *item = report->units[u]->items[i];
            // GPU code is compiled for the CPU only where the CPU calls it: a
            // stage's entry may use what has a value only on the GPU.
            if (item->kind == RangeNodeFunction && !(item->flags & (RangeFlagBuiltin | RangeFlagExtern)) && !genericTemplate(item)
                && !nativeInlined(item) && !appliesBuiltin(item,BuiltinGpu) && !appliesBuiltin(item,BuiltinVertex) && !appliesBuiltin(item,BuiltinFragment))
                nativeInstance(&native,item,NULL,NULL,0);
        }
        // Generic functions: one compiled function per specialization. A
        // generic method's is compiled for its receiver's specialization; one a
        // macro calls with its graph values runs only at macro time.
        for (size_t i = 0; i < typer->instances->itemCount; ++i) {
            RangeNode *key = typer->instances->items[i], *context = key->outer;
            if (nativeGraphValues(&native,key) || (context && nativeGraphValues(&native,context))
                || nativeInlined(key->resolvedDeclaration) || abstractType(key)) continue;
            nativeInstance(&native,key->resolvedDeclaration,key,context,0);
        }
        for (size_t u = 0; u < report->count; ++u) for (size_t i = 0; i < report->units[u]->itemCount; ++i)
            if (report->units[u]->items[i]->kind == RangeNodeConstruct || report->units[u]->items[i]->kind == RangeNodeEnum)
                nativeMethods(&native,report->units[u]->items[i]);
    }
    // Compiling may reach new instances and subroutines, each where emitted
    // code calls it, and a subroutine may reach further ones of both; the
    // entry block stays first.
    for (int progress = 1; progress;) {
        progress = 0;
        for (size_t i = 0; i < native.instanceCount; ++i)
            if (!native.instances[i].compiled) { nativeFunction(&native,&native.instances[i]); nativeTraps(&native); progress = 1; }
        for (size_t i = 0; i < native.helperCount; ++i)
            if (!native.helpers[i].compiled) { nativeHelperBody(&native,i); nativeTraps(&native); progress = 1; }
    }
    for (size_t i = 0; i < native.helperCallCount; ++i) {
        NativeHelper *helper = &native.helpers[native.helperCalls[i].helper];
        rangePatch(&native.machine,native.helperCalls[i].at,armBl((int32_t)(((int64_t)helper->offset - (int64_t)native.helperCalls[i].at) / 4)));
    }
    for (size_t i = 0; i < native.callCount; ++i) {
        NativeInstance *instance = nativeInstance(&native,native.calls[i].function,native.calls[i].key,native.calls[i].self,native.calls[i].shape);
        if (!instance->compiled) continue; /* reported where it was compiled */
        rangePatch(&native.machine,native.calls[i].at,armBl((int32_t)(((int64_t)instance->offset - (int64_t)native.calls[i].at) / 4)));
    }
    nativeThreadBranches(&native);
    nativeTraps(&native);
    drainLaws(typer); /* the specializations and instances code generation met */
    int written = 0;
    if (!native.failed && object) {
        // An object: the entry block is C's main, and every top-level
        // function compiled as written is named for other code to call. A
        // name two functions share names neither.
        RangeExport *exports = calloc(native.instanceCount + 1,sizeof(*exports));
        if (!exports) abort();
        size_t exportCount = 0;
        if (native.liveEntry)
            exports[exportCount++] = (RangeExport){.symbol="_rangeLiveLayout",.offset=liveContract(&native)};
        for (size_t i = 0; i < native.instanceCount; ++i) {
            NativeInstance *instance = &native.instances[i];
            if (live && instance->function != native.liveEntry && instance->function != entry) continue;
            if (!instance->compiled || instance->key || instance->self || instance->shape) continue;
            const char *name = instance->function == entry ? "main"
                : instance->function->kind == RangeNodeFunction && !instance->function->typeName ? instance->function->name : NULL;
            if (!name || !(name[0] == '_' || (name[0] >= 'a' && name[0] <= 'z') || (name[0] >= 'A' && name[0] <= 'Z'))) continue;
            int shared = 0;
            for (size_t j = 0; j < native.instanceCount && !shared; ++j) {
                NativeInstance *other = &native.instances[j];
                shared = j != i && other->compiled && !other->key && !other->self && !other->shape && other->function != entry
                    && instance->function != entry && other->function->kind == RangeNodeFunction && !other->function->typeName
                    && same(other->function->name,name);
            }
            if (shared) continue;
            size_t length = strlen(name);
            char *symbol = rangeArenaAllocate(report->arena,length + 2);
            symbol[0] = '_';
            memcpy(symbol + 1,name,length + 1);
            exports[exportCount++] = (RangeExport){.symbol=symbol,.offset=instance->offset};
        }
        char error[512];
        if (!native.failed) {
            if (rangeWriteObject(&native.machine,exports,exportCount,path,error,sizeof(error))) written = 1;
            else sourceDiagnostic(report,NULL,0,"output","%s",error);
        }
        free(exports);
    } else if (!native.failed && entry) {
        char error[512];
        if (rangeWriteExecutable(&native.machine,0,path,error,sizeof(error))) written = 1;
        else sourceDiagnostic(report,NULL,0,"output","%s",error);
    }
    rangeMachineFree(&native.machine);
    free(native.slots); free(native.returns); free(native.calls); free(native.traps); free(native.instances); free(native.texts);
    free(native.temps); free(native.helpers); free(native.helperCalls); free(native.targets); free(native.stackResets);
    free(native.closures); free(native.hidden); free(native.folds); free(native.data);
    return written;
}
