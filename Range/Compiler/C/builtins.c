/* The builtins: every macro, function and member a program marks @builtin,
 * whose mechanism C provides. Each is one row here: its name, where it is
 * declared, how many slots it takes, what the passes need to know of it, and
 * what C tells the reader it does. The passes ask for a row by its id, so a
 * builtin's name is written in this file alone, apart from the names the
 * reading and the shape pass know before any declaration is found. */
#include "compiler.h"
#include <string.h>

/* Where a builtin is declared. */
enum { OnTop = 1, OnMacro, OnSlots, OnBytes, OnBytesMember, OnInteger };

typedef struct {
    const char *name;
    int place;
    size_t slots;    /* what a function takes */
    int traits;
    const char *says;
    const char *also;
} Builtin;

#define GPU_SAYS "@%s is read by Range where it checks GPU code and writes it in the Metal Shading Language"
#define SLOTS_SAYS "builtin function '%s' is implemented in C on @many storage"
#define BITS_SAYS "builtin function '%s' is one operation on the scalar's bits in C; it never traps on its result"
#define MOVE_SAYS "builtin function '%s' moves the scalar's bits in C, trapping on a negative count"
#define START_SAYS "builtin function '%s' reads what the program was started with from libSystem in C; it has no value at macro time"

static const Builtin BUILTINS[BuiltinCount_] = {
    [BuiltinPrint] = {"print",OnTop,1,BuiltinEffect,
        "builtin function 'print' writes through libSystem write in C, formatting interpolated integers in C; at macro time "
        "it writes to the compiler's output",NULL},
    [BuiltinDiagnostic] = {"diagnostic",OnTop,1,BuiltinEffect,
        "builtin function 'diagnostic' writes its located message to standard error and exits with status 134 in C; at macro "
        "time it fails the application",NULL},
    [BuiltinWarning] = {"warning",OnTop,1,BuiltinEffect,
        "builtin function 'warning' reports a compile-time warning at the application through C's diagnostics; in a program "
        "it writes its located message, marked a warning, to standard error in C and continues",NULL},
    [BuiltinArgumentCount] = {"argumentCount",OnTop,0,0,START_SAYS,NULL},
    [BuiltinArgument] = {"argument",OnTop,1,0,START_SAYS,NULL},
    [BuiltinVolatileLoad] = {"volatileLoad",OnTop,1,0,
        "builtin function '%s' emits one native integer load in C; it never runs at macro time",NULL},
    [BuiltinVolatileStore] = {"volatileStore",OnTop,2,0,
        "builtin function '%s' emits one native integer store in C; it never runs at macro time",NULL},
    [BuiltinMetalSource] = {"metalSource",OnTop,0,0,
        "builtin function 'metalSource' is the Metal Shading Language text Range writes for the program's GPU code, held in the "
        "executable",NULL},

    // On a construct's one @many member.
    [BuiltinResize] = {"resize",OnSlots,1,BuiltinMutates,SLOTS_SAYS,NULL},
    [BuiltinRead] = {"read",OnSlots,1,0,SLOTS_SAYS,NULL},
    [BuiltinWrite] = {"write",OnSlots,2,BuiltinMutates,SLOTS_SAYS,NULL},

    // On a construct that holds UTF-8 bytes.
    [BuiltinByte] = {"byte",OnBytes,1,0,"builtin function 'byte' reads one byte in C, checking the index",NULL},
    [BuiltinCount] = {"count",OnBytesMember,0,0,"builtin member 'count' is the byte count C holds, read in C",NULL},
    [BuiltinByteStorage] = {"byteStorage",OnTop,2,0,"builtin function 'byteStorage' shares counted @many byte storage in C",NULL},
    [BuiltinByteRegion] = {"byteRegion",OnTop,3,0,"builtin function 'byteRegion' shares a checked range of bytes in C",NULL},
    // On an integer scalar.
    [BuiltinAnd] = {"and",OnInteger,1,0,BITS_SAYS,NULL},
    [BuiltinOr] = {"or",OnInteger,1,0,BITS_SAYS,NULL},
    [BuiltinXor] = {"xor",OnInteger,1,0,BITS_SAYS,NULL},
    [BuiltinInverted] = {"inverted",OnInteger,0,0,BITS_SAYS,NULL},
    [BuiltinShiftedLeft] = {"shiftedLeft",OnInteger,1,0,MOVE_SAYS,NULL},
    [BuiltinShiftedRight] = {"shiftedRight",OnInteger,1,0,MOVE_SAYS,NULL},
    [BuiltinRotatedLeft] = {"rotatedLeft",OnInteger,1,0,MOVE_SAYS,NULL},
    [BuiltinRotatedRight] = {"rotatedRight",OnInteger,1,0,MOVE_SAYS,NULL},
    [BuiltinPure] = {"pure",OnMacro,0,BuiltinInert,
        "C trusts the language's @pure primitive declarations when checking derived values",NULL},

    [BuiltinLiteral] = {"literal",OnMacro,0,0,NULL,NULL},
    [BuiltinMany] = {"many",OnMacro,0,BuiltinInert,
        "@many storage is a C heap block of copy-on-write slots, allocated through libSystem and freed when its last "
        "reference ends",NULL},
    [BuiltinFilled] = {"filled",OnMacro,0,BuiltinInert,
        "read(at:) and write(at:, value:) stop, in C, at a position not below the state applying @filled",NULL},
    [BuiltinOptional] = {"optional",OnMacro,0,BuiltinInert,
        "'?' sugar resolves to the enum applying @optional, and 'for … in' unwraps its payload case, in C",
        "a value of T where T? is expected becomes the payload case holding it, in C"},
    [BuiltinIteration] = {"iteration",OnMacro,0,BuiltinInert,
        "'for … in' calls the function applying @iteration at positions 0, 1, 2, … until it returns absence; C writes the loop",
        "the @iteration law (one per type, one Int parameter, an optional result) is checked in C"},
    [BuiltinInsertion] = {"insertion",OnMacro,0,BuiltinInert,
        "Range builds reflection lists through @insertion; C invokes the selected method in the macro evaluator",
        "the @insertion law (at most one per type, one parameter of the element its @iteration function yields) is checked in C"},
    [BuiltinInterval] = {"interval",OnMacro,0,BuiltinInert,
        "'a..<b' resolves to the construct applying @interval, constructed with lower: a, upper: b, in C",NULL},
    [BuiltinMain] = {"main",OnMacro,0,BuiltinInert,
        "the block applying @main is the program's entry: C runs it at start and exits with the Int it returns, 0 when it "
        "returns nothing",NULL},
    [BuiltinDefault] = {"default",OnMacro,0,BuiltinInert,
        "C reads a literal as the construct applying @default when nothing gives it a type, and as the expected type when "
        "that type applies a literal macro whose rule matches it",NULL},
    [BuiltinEnvironment] = {"environment",OnMacro,0,BuiltinValidation,
        "C marks a construct applying @environment as it parses it, marks each member of its type a provider, "
        "and runs the Range validation after macro emission",NULL},
    [BuiltinSpecializes] = {"specializes",OnMacro,0,BuiltinInert,
        "C copies a construct that a macro applying @specializes shapes, once for each set of integers written for its value "
        "generics, before anything resolves; each copy runs its macros as its own declaration",NULL},
    [BuiltinNarrows] = {"narrows",OnMacro,0,0,
        "@narrows is checked and applied in C: at each call, C fills the type parameter it names with what a true result of "
        "the closure written there narrows the closure's parameter to, and a call of the parameter in a condition narrows "
        "its argument to that type",NULL},

    [BuiltinGpu] = {"gpu",OnMacro,0,BuiltinGpuMark,GPU_SAYS,NULL},
    [BuiltinVertex] = {"vertex",OnMacro,0,BuiltinGpuMark,GPU_SAYS,NULL},
    [BuiltinFragment] = {"fragment",OnMacro,0,BuiltinGpuMark,GPU_SAYS,NULL},
    [BuiltinVertexIndex] = {"vertexIndex",OnMacro,0,BuiltinGpuMark,GPU_SAYS,NULL},
    [BuiltinInstanceIndex] = {"instanceIndex",OnMacro,0,BuiltinGpuMark,GPU_SAYS,NULL},
    [BuiltinBuffer] = {"buffer",OnMacro,0,BuiltinGpuMark,GPU_SAYS,NULL},
    [BuiltinPosition] = {"position",OnMacro,0,BuiltinGpuMark,GPU_SAYS,NULL},
    [BuiltinFlat] = {"flat",OnMacro,0,BuiltinGpuMark,GPU_SAYS,NULL},
    [BuiltinMetal] = {"metal",OnMacro,0,BuiltinGpuMark,GPU_SAYS,NULL},
};

/* Whether a declaration is written with @builtin. */
static int markedBuiltin(const RangeNode *node)
{
    for (size_t i = 0; node->c && i < node->c->itemCount; ++i)
        if (same(node->c->items[i]->name,"builtin")) return 1;
    return 0;
}

int builtinMember(const RangeNode *member)
{
    return rangeNodeDeclaresValue(member->kind) && markedBuiltin(member);
}

int builtinMacro(const RangeNode *node)
{
    return node && node->kind == RangeNodeMacro && markedBuiltin(node);
}

/* Whether a declaration is this builtin: marked @builtin, with its name,
 * declared where it is and taking what it takes. */
int isBuiltin(const RangeNode *node, RangeBuiltin which)
{
    const Builtin *row = &BUILTINS[which];
    if (!node || !same(node->name,row->name)) return 0;
    if (row->place == OnMacro) return builtinMacro(node);
    if (row->place == OnBytesMember) return builtinMember(node);
    return node->kind == RangeNodeFunction && (node->flags & RangeFlagBuiltin) && node->itemCount == row->slots
        && (row->place == OnTop) == (!node->owner && !node->typeName);
}

/* The name a builtin is declared with. */
const char *builtinName(RangeBuiltin which)
{
    return BUILTINS[which].name;
}

/* The builtin a declaration is, or BuiltinNone. */
RangeBuiltin builtinOf(const RangeNode *node)
{
    for (int i = BuiltinNone + 1; node && node->name && i < BuiltinCount_; ++i)
        if (isBuiltin(node,(RangeBuiltin)i)) return (RangeBuiltin)i;
    return BuiltinNone;
}

int builtinTrait(const RangeNode *node, int trait)
{
    return (BUILTINS[builtinOf(node)].traits & trait) != 0;
}

/* The application of a builtin macro on a declaration, or NULL. */
RangeNode *builtinApplication(const RangeNode *node, RangeBuiltin which)
{
    for (size_t i = 0; node && node->c && i < node->c->itemCount; ++i)
        if (isBuiltin(node->c->items[i]->resolvedDeclaration,which)) return node->c->items[i];
    return NULL;
}

int appliesBuiltin(const RangeNode *node, RangeBuiltin which)
{
    return builtinApplication(node,which) != NULL;
}

/* The member that says how many @many slots are filled, by the role
 * @filled and not by a name; SIZE_MAX when none does. */
size_t filledMember(const RangeNode *declaration)
{
    for (size_t i = 0; i < declaration->itemCount; ++i)
        if (rangeNodeDeclaresValue(declaration->items[i]->kind) && appliesBuiltin(declaration->items[i],BuiltinFilled)) return i;
    return SIZE_MAX;
}

/* ---- what C tells the reader ---- */

static void says(SourceReport *report, RangeNode *at, const char *text)
{
    if (text) sourceDiagnostic(report,at,1,"C-implementation",text,at->name);
}

void diagnoseBuiltinMacro(SourceReport *report, RangeNode *macro)
{
    RangeBuiltin which = builtinOf(macro);
    if (which == BuiltinNone) {
        if (builtinMacro(macro))
            sourceDiagnostic(report,macro,0,"not-implemented","no C primitive is implemented for builtin macro '%s'",macro->name);
        return;
    }
    says(report,macro,BUILTINS[which].says);
    says(report,macro,BUILTINS[which].also);
}

/* Builtin operators are C primitives selected by the operator and by the
 * owner's layout. */
enum { LayoutInteger = 1, LayoutFloat = 2, LayoutBytes = 4, LayoutTag = 8, LayoutAny = 16 };

static const struct {
    const char *symbols;
    size_t slots;    /* 1 for the right operand, 0 as a prefix */
    int layout;
    const char *says;
} OPERATORS[] = {
    {"=",1,LayoutAny,"builtin function '%s' is C's structural comparison: every stored member, or the tag then the payload; it is "
                     "emitted only for the types a program compares"},
    {"+ - *",1,LayoutInteger,"builtin function '%s' is integer arithmetic on the scalar in C, trapping when the result does not fit"},
    {"/ %",1,LayoutInteger,"builtin function '%s' is integer arithmetic on the scalar in C, trapping when the result does not fit "
                           "and on division by zero"},
    {"< > <= >=",1,LayoutInteger,"builtin function '%s' compares the scalar in C, signed or not as the specialization declares"},
    {"-",0,LayoutInteger,"builtin prefix '%s' negates the scalar in C, trapping when the result does not fit"},
    // A float has no remainder primitive: `%` is not one of its operators.
    {"+ - *",1,LayoutFloat,"builtin function '%s' is float arithmetic on the scalar in C, trapping when the result is not a number"},
    {"/",1,LayoutFloat,"builtin function '%s' is float arithmetic on the scalar in C, trapping when the result is not a number and "
                       "on division by zero"},
    {"< > <= >=",1,LayoutFloat,"builtin function '%s' compares the float in C"},
    {"-",0,LayoutFloat,"builtin prefix '%s' negates the float in C"},
    {"+",1,LayoutBytes,"builtin function '%s' joins two values' bytes into a new block in C"},
    // The condition type, which the type checker confirms.
    {"!",0,LayoutTag,"builtin prefix '%s' swaps the condition type's tags 0 and 1 in C"},
    {"& |",1,LayoutTag,"builtin function '%s' is C control flow: the right operand is evaluated only when the left one does not "
                       "decide the result"},
};

/* Whether a list of symbols with a space between them holds this one. */
static int listed(const char *symbols, const char *symbol)
{
    size_t length = strlen(symbol);
    for (const char *at = symbols; *at; at += strcspn(at," "), at += *at == ' ')
        if (strcspn(at," ") == length && !strncmp(at,symbol,length)) return 1;
    return 0;
}

static int operatorLayout(const RangeNode *owner)
{
    if (floatDeclaration(owner)) return LayoutFloat;
    if (scalarDeclaration(owner)) return LayoutInteger;
    if (owner->kind == RangeNodeConstruct) return bytesDeclaration(owner) ? LayoutBytes : 0;
    if (owner->kind != RangeNodeEnum) return 0;
    for (size_t i = 0; i < owner->itemCount; ++i)
        if (owner->items[i]->kind == RangeNodeEnumCase && owner->items[i]->itemCount) return 0;
    return LayoutTag; /* an enum without payloads */
}

static void diagnoseBuiltinOperator(SourceReport *report, RangeNode *owner, RangeNode *item)
{
    int layout = operatorLayout(owner) | LayoutAny;
    for (size_t i = 0; i < sizeof(OPERATORS)/sizeof(*OPERATORS); ++i)
        if ((OPERATORS[i].layout & layout) && OPERATORS[i].slots == item->itemCount && listed(OPERATORS[i].symbols,item->name)) {
            says(report,item,OPERATORS[i].says);
            return;
        }
    sourceDiagnostic(report,item,0,"not-implemented","no C primitive is implemented for builtin function '%s' of %s",item->name,owner->name);
}

/* A builtin member of a grammar declaration that C reads through its field
 * adapter for that kind of node, such as Let's value. */
static int reflectionBuiltin(SourceReport *report, const RangeNode *owner, const RangeNode *member)
{
    RangeNode *shapes = report->arena->graphTypes;
    for (size_t i = 0; shapes && i < shapes->itemCount; ++i)
        if (shapes->items[i]->resolvedDeclaration == owner) return rangeGraphFieldFlags(shapes->items[i],member->name) >= 0;
    return 0;
}

static void diagnoseBuiltinMember(SourceReport *report, RangeNode *owner, RangeNode *item)
{
    if (reflectionBuiltin(report,owner,item))
        sourceDiagnostic(report,item,1,"C-implementation","builtin member '%s' of %s is C's reflection of the declaration: "
                         "a macro reading it gets what C provides, whose type is known only at macro time",item->name,owner->name);
    else if (isBuiltin(item,BuiltinCount) && owner->kind == RangeNodeConstruct && bytesDeclaration(owner))
        says(report,item,BUILTINS[BuiltinCount].says);
    else sourceDiagnostic(report,item,0,"not-implemented","no C primitive is implemented for builtin member '%s'",item->name);
}

/* resize, read and write act on their construct's @many member, so that
 * construct needs exactly one. */
static void diagnoseBuiltinFunction(SourceReport *report, RangeNode *owner, RangeNode *item)
{
    if (operatorName(item->name)) { diagnoseBuiltinOperator(report,owner,item); return; }
    RangeBuiltin which = builtinOf(item);
    const Builtin *row = &BUILTINS[which];
    if (appliesBuiltin(item,BuiltinMetal)) {
        sourceDiagnostic(report,item,1,"C-implementation","builtin function '%s' is Metal's own: it has a value only in GPU code, "
                         "and C refuses a call of it elsewhere",item->name);
        return;
    }
    if (row->place == OnSlots && owner->kind == RangeNodeConstruct) {
        size_t slots = 0;
        for (size_t i = 0; i < owner->itemCount; ++i)
            if (rangeNodeDeclaresValue(owner->items[i]->kind) && appliesBuiltin(owner->items[i],BuiltinMany)) ++slots;
        if (slots != 1) {
            sourceDiagnostic(report,item,0,"builtin","builtin function '%s' requires exactly one @many member in %s; found %zu",
                item->name,owner->name,slots);
            return;
        }
    } else if (row->place != OnTop && !(row->place == OnBytes && owner->kind == RangeNodeConstruct && bytesDeclaration(owner))
               && !(row->place == OnInteger && operatorLayout(owner) == LayoutInteger)) {
        sourceDiagnostic(report,item,0,"not-implemented","no C primitive is implemented for builtin function '%s'",item->name);
        return;
    }
    says(report,item,row->says);
}

void diagnoseBuiltinFunctions(SourceReport *report, RangeNode *owner)
{
    if (floatDeclaration(owner))
        sourceDiagnostic(report,owner,1,"C-implementation","%s is a float scalar in C, as wide as its generic 'bits' says in each specialization",owner->name);
    else if (scalarDeclaration(owner))
        sourceDiagnostic(report,owner,1,"C-implementation","%s is a scalar in C, as wide as its generic 'bits' and signed as its "
                         "generic 'signed' say in each specialization",owner->name);
    if (owner->kind == RangeNodeConstruct && bytesDeclaration(owner))
        sourceDiagnostic(report,owner,1,"C-implementation","%s holds UTF-8 bytes in C: an address, a byte count, and the block "
                         "that owns them",owner->name);
    size_t filled = 0, many = 0;
    for (size_t i = 0; i < owner->itemCount; ++i) {
        RangeNode *item = owner->items[i];
        if (rangeNodeDeclaresValue(item->kind)) many += appliesBuiltin(item,BuiltinMany);
        if (rangeNodeDeclaresValue(item->kind) && appliesBuiltin(item,BuiltinFilled) && ++filled == 2)
            sourceDiagnostic(report,item,0,"builtin","%s says twice how many slots are filled: one state applies @filled",owner->name);
    }
    if (filled && !many)
        sourceDiagnostic(report,owner->items[filledMember(owner)],0,"builtin","@filled says how many slots of a @many member are filled, and %s has none",owner->name);
    for (size_t i = 0; i < owner->itemCount; ++i) {
        RangeNode *item = owner->items[i];
        if (report->written && item->emittedBy) continue;
        if (item->kind == RangeNodeConstruct || item->kind == RangeNodeEnum) diagnoseBuiltinFunctions(report,item);
        if (builtinMember(item)) diagnoseBuiltinMember(report,owner,item);
        if (item->kind == RangeNodeFunction && (item->flags & RangeFlagBuiltin)) diagnoseBuiltinFunction(report,owner,item);
    }
}
