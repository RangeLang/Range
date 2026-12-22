/* What the compiler's layers share: the contexts each one runs in, and the
 * functions one layer calls in another. Everything else is static in its
 * layer: resolution.c, macros.c, typing.c, evaluator.c, codegen.c, and the
 * driver in compiler.c. */
#ifndef RANGE_COMPILER_COMPILER_H
#define RANGE_COMPILER_COMPILER_H

#include "model.h"
#include <setjmp.h>
#include <stddef.h>
#include <stdint.h>
#include "graph.h"
#include <stdio.h>

/* A source as Range reads it (materialize.c): the arena its nodes go to, the
 * first thing said to be wrong with it, and the text when a macro built it. */
typedef struct {
    RangeArena *arena;
    const char *path;
    const char *source;
    char error[512];
    int failed;
    RangeNode *giver;   /* the macro application that gave the nodes made now, or NULL */
} RangeReader;

typedef struct Typer Typer;

/* Resolution context, in which macro applications also run. */
typedef struct {
    RangeArena *arena;
    RangeNode **units;
    size_t count;
    char *error;
    size_t errorSize;
    jmp_buf failure;
    RangeNode *emitted; /* declarations emitted by the running application */
    int landed;         /* Range ran the macros that write a #graph, and the units hold what they gave */
    RangeNode *unit;    /* unit holding the running application's target */
    struct SourceReport *report; /* where warning(message:) reports, when compiling */
    Typer *typer; /* alive from before the first application to the end of type checking */
    size_t checked; /* applications run */
} Resolver;

/* Compilation reports independent source gaps before attempting dependent work.
 * These references come from the parsed graph, never a required-type name list. */
typedef struct SourceDiagnostic {
    RangeNode *at;
    const char *category;
    const char *message;
    size_t uses;
    int warning;
    struct SourceDiagnostic *next;
} SourceDiagnostic;

typedef struct SourceReport {
    RangeArena *arena;
    RangeNode **units;
    size_t count;
    SourceDiagnostic *first, *last;
    size_t errors, warnings;
    int quiet; /* leave out the compiler's notes on its own C implementation */
    int muted; /* a question is being asked whose answer is typed again, and reports then */
    int written; /* only what the sources write is asked, before names mean anything in what macros gave */
    int listing; /* --resolved: write the declaration each name resolves to */
    int imports; /* the driver answered for what is imported: a folder may declare nothing of its name */
} SourceReport;

typedef struct SourceScope {
    RangeNode *owner;
    struct SourceScope *parent;
    int meta; /* inside a macro body: code that runs at macro time */
} SourceScope;

/* A law run on a literal depends only on the specialization and the
 * literal's value, so its outcome is kept under exactly those inputs. */
typedef struct {
    RangeNode *type;
    RangeNodeKind kind;
    long long integer;
    const char *text;
    const char **failures;
    size_t failureCount;
} LawResult;

struct Typer {
    SourceReport *report;
    Resolver *vm;                /* applies macros, and runs laws per specialization */
    RangeNode *specializations;  /* interned specializations of constructs, enums, and macro types */
    RangeNode *integer, *boolean; /* constructs the integer and boolean literal rules select */
    RangeNode *booleanType;
    LawResult *laws; size_t lawCount, lawCapacity;
    int loops; /* enclosing loops in this function: the targets of break and continue */
    RangeNode *function; /* the function being typed */
    RangeNode *entryBlock, *entrySlot; /* the block @main runs while it is typed, and the slot it wrote */
    RangeNode *output;   /* what its `return` gives: the function's result, or the entry block's status */
    RangeNode *key;      /* whose findings typing writes: the specialization being typed, or NULL */
    /* Values compared with `=`, and the key they were typed under: checked once every type is known. */
    struct { RangeNode *type, *at, *key; } *equalities; size_t equalityCount, equalityCapacity, equalityChecked;
    RangeNode *instances; /* interned specializations of generic functions, in the order typing met them */
    RangeNode *faces;     /* faces of type parameters, each owned by the type parameter it stands for */
    RangeNode *unions;    /* the enums values of macro types are, each owned by its macro */
    RangeNode *typing[64]; size_t typingCount; /* declarations whose type is being derived from their value */
    RangeNode *functionTypes;   /* interned RangeNodeFunctionType nodes */
    RangeNode *closureSite;     /* the argument being typed for a function-typed parameter */
    /* A closure whose result its returns decide (1), or a function's body
     * typed first to find what its returns give (2). */
    int inferring; RangeNode *inferred;
    /* What the returns of the functions being decided gave, innermost last:
     * the return, its type, and its form (see decideResult); a `.case` is
     * typed once the result is known, where it was written: in its scope,
     * with the narrowings there, path, entry, and type in turn. */
    struct OutcomePath *path; /* conditions known on the way to this statement */
    struct { RangeNode *at, *type; int form; SourceScope *scope; RangeNode **narrowings; size_t narrowingCount; struct OutcomePath *path; } *returns;
    size_t returnCount, returnCapacity;
    int pending; /* a call read the result of the function whose returns are deciding it */
    /* The functions whose returns are deciding their results, outermost
     * first, each under its key: a call of one from another is a cycle. */
    struct { RangeNode *function, *key; } *deciding; size_t decidingCount, decidingCapacity;
    /* The outermost of them the function being decided read, through a
     * call: decidingCount or more when it read none. */
    size_t reads;
    /* Functions decided while one they call, through any others, was still
     * deciding: what their returns gave without it is provisional, and they
     * are typed again once that one is decided. reads is the outermost one. */
    struct { RangeNode *function, *key; size_t reads; } *provisional; size_t provisionalCount, provisionalCapacity;
    int closures; /* closure bodies being typed in the function being typed */
    RangeNode *deriving; /* the derived member whose expression is being typed: it may bind its receiver's state */
    RangeNode *within;   /* the function or derived member whose body is checked, once every body is typed */
    /* Values narrowed to their optional's payload where they are read now;
     * the function being typed sees those from narrowedFloor on. */
    struct { RangeNode *path, *entry, *type; } *narrowed;
    size_t narrowedCount, narrowedCapacity, narrowedFloor;
    RangeNode *deferred; /* the type of a value known only at macro time */
    RangeNode *kept;     /* what a true result of the closure typed last narrows its one parameter to, or NULL */
    RangeNode *macro;    /* the macro whose body is being typed */
    struct Question *question; /* what is being asked of functions that call each other */
    int early;           /* asked while macros run, 1: a body not typed yet says yes, 2: one did, and no answer is kept */
    int keeping;         /* every body is typed: layouts hold the results derived members keep */
    int arguments;       /* typing an application's arguments: macro-time code outside any macro body */
    /* Laws to run: typing never runs Range code, so a specialization or a
     * literal it meets waits here until typing returns to the top level. */
    struct { RangeNode *type, *value, *at; } *queued; size_t queuedCount, queuedCapacity;
    /* Written code as it was read: each leaf declaration and its hash. */
    struct { RangeNode *node; uint64_t hash; } *written; size_t writtenCount, writtenCapacity;
    /* The Metal Shading Language text of the program's GPU code, once
     * written after typing (gpu.c); NULL when it had errors. */
    char *metal; size_t metalLength; int metalWritten;
};

typedef enum {
    ValueNone, ValueLiteral, ValueScalar, ValueText, ValueCase, ValueInstance, ValueSlots,
    ValueDeclaration, ValueClosure
} RangeValueKind;

struct EvalFrame;

/* A known value. A literal has no type yet: a member kind's `.value` is the
 * literal its declaration writes, and it takes the type of its use, node
 * being the literal. A scalar is a value of a scalar type (see
 * scalarDeclaration), integer its bits. Text is a value of a bytes type (see bytesDeclaration), or a
 * name C holds; node is the string literal it was written as, or the
 * declaration whose name it is, which a splice writes as a reference to it.
 * A case is a value of an enum: node the case, values its payload; Bool's
 * values are the condition type's cases. An instance has one value per item
 * of its construct, set for the stored members; slots are a @many member's
 * elements. A declaration is a graph node, a value of its grammar kind or of
 * a macro type. A closure is its literal and the frame it was written in. */
typedef struct RangeValue {
    RangeValueKind kind;
    RangeNode *type;
    RangeNode *node;
    long long integer;
    const char *text; size_t length;
    struct RangeValue *values; size_t count;
    struct EvalFrame *frame;
} RangeValue;

/* The values a running body names, found by the declaration typing resolved
 * each name to: its parameters, locals, and bindings. A body reads what
 * typing found under the key it was typed in. A closure's frame continues in
 * the one it was written in, which is alive while it runs: a closure runs
 * only while the call it is passed to runs. */
typedef struct EvalBinding { RangeNode *declaration; RangeValue value; struct EvalBinding *next; } EvalBinding;
typedef struct EvalFrame {
    struct EvalFrame *parent;
    EvalBinding *bindings;
    RangeValue *self;    /* the receiver of the running method, changed in place */
    RangeNode *function; /* the running function: its receiver and its value generics */
    RangeNode *output;   /* what its `return` gives */
    RangeNode *key;      /* the specialization its body was typed in, or NULL */
} EvalFrame;

/* How evaluation goes on: normally, or leaving through return (the value in
 * returned), break, continue, or a failure (the message at, or none); or,
 * folding, on a value that is not known before run. */
enum { EvalNormal, EvalReturn, EvalBreak, EvalContinue, EvalFailed, EvalUnknown };

struct Native;

typedef struct {
    Resolver *vm;
    Typer *typer;
    RangeMacroApplication *application; /* the running application: its target and output */
    unsigned steps, depth;
    RangeValue returned;
    const char *message; RangeNode *at;
    int trapped; /* the message is a trap native code would hit at run */
    /* Emitted copies by original, so a node quoted code reaches twice (a
     * for-in's binding is in its pattern and its scope) stays one node. */
    RangeNode **emittedFrom, **emittedTo; size_t emittedCapacity, emittedCount;
    /* Folding: native code asks what a body it compiles knows before run.
     * Root is that body's frame, whose names native code holds. */
    struct Native *outside;
    EvalFrame *root;
} Eval;

/* What a call runs, in both walkers, by the declaration typing resolved its
 * callee to: a case with its payload, a construction, the closure a
 * parameter holds, or a function. */
enum { CallCase, CallConstruct, CallClosure, CallFunction, CallOther };

/* How an operator runs, in both walkers, by the function typing chose and
 * whether its left operand is bytes: `&` and `|` decide on their left
 * operand when they can, `=` and `!=` compare by the operands' type's `=`,
 * `+` on bytes joins them, and any other is the operand's scalar primitive,
 * or Bool's `!`, or a call. */
enum { OperatorShortCircuit, OperatorEquality, OperatorJoin, OperatorScalar };

/* resolution.c */
int same(const char *a, const char *b);
RangeNode *importedFunction(SourceReport *report, const char *path, const char *name);
_Noreturn void fail(Resolver *vm, RangeNode *at, const char *format, ...);
RangeNode *grammarDeclaration(Resolver *vm, RangeNode *node);
void resolveApplication(Resolver *vm, RangeNode *target, RangeNode *attribute);
void resolveGraphTarget(Resolver *vm, RangeNode *target);
void singleApplication(Resolver *vm, RangeNode *declaration, RangeNode *attribute);
void validateGraphShape(Resolver *vm, RangeNode *node, const char *source);
int literalMatch(Resolver *vm, RangeNode *at, const char *pattern, const char *input);
int literalDefaultMarked(const RangeNode *declaration);
int appliesMacro(const RangeNode *declaration, const RangeNode *macro);
int scalarDeclaration(const RangeNode *declaration);
int floatDeclaration(const RangeNode *declaration);
int bytesDeclaration(const RangeNode *declaration);
void linkGrammarNodes(Resolver *vm, RangeNode *node);
void resolveLiteralDefaults(Resolver *vm, RangeNode *node);
int matchLiteralRule(RangeArena *arena, RangeNode **units, size_t count, const char *name, const char *input, int *matched, char *error, size_t errorSize);
int enclosing(RangeNode *within, RangeNode *node, RangeNode **chain, size_t *count, size_t capacity);
void resolveSignatureTypes(Resolver *vm, RangeNode *node, RangeNode *owner);
int resolveGraphApplications(RangeArena *arena, RangeNode **units, size_t count, char *error, size_t errorSize);
void shapeDeclarations(RangeArena *arena, RangeNode **units, size_t count, int landed);
RangeNode *shapeFor(RangeNode *declaration, RangeNode *arguments);
void settleShapes(RangeNode **units, size_t count);
int spliceChain(const RangeNode *node);
void spliceDeclarationType(RangeNode *copy, const RangeNode *original);
const char *calledName(const RangeNode *input);
int sameInputLabel(const RangeNode *a, const RangeNode *b);
RangeNode *labelledInput(const RangeNode *function, const char *label);
int argumentFits(const RangeNode *argument, const RangeNode *function, size_t index);
RangeNode *functionLine(const RangeNode *function, const char *name);
int filledLet(const RangeNode *function, const RangeNode *line);
size_t filledIndex(const RangeNode *function, const RangeNode *let);
int lineBefore(const RangeNode *a, const RangeNode *b);
void callInputs(const RangeNode *function, const RangeNode *call, RangeNode **inputs);
RangeNode *insertionFunction(const RangeNode *declaration, size_t *count);
void listMeaning(SourceReport *report, const RangeNode *at, const char *name, const RangeNode *declaration);
void listMembers(SourceReport *report, const RangeNode *node);
void sourceDiagnostic(SourceReport *report, RangeNode *at, int warning, const char *category, const char *format, ...);
RangeNode *methodReceiver(SourceReport *report, RangeNode *function);
RangeNode *sourceLookup(SourceReport *report, SourceScope *scope, const char *name, int kind);
RangeNode *nameLookup(SourceReport *report, SourceScope *scope, const RangeNode *name);
RangeNode *nestedDeclaration(RangeNode *owner, const char *name, size_t length);
RangeNode *dottedLookup(SourceReport *report, SourceScope *scope, const char *name, int kind);
RangeNode *typePath(SourceReport *report, SourceScope *scope, RangeNode *expr);
const char *typePathText(SourceReport *report, RangeNode *expr);
int requiredPath(SourceReport *report, SourceScope *scope, RangeNode *node);
RangeNode *bindingNamed(const RangeNode *bindings, const char *name);
void diagnoseSourceNode(SourceReport *report, SourceScope *scope, RangeNode *node, int metadata);
void writeSourceDiagnostics(SourceReport *report, FILE *output);
void diagnoseDuplicates(SourceReport *report);

/* builtins.c */
typedef enum {
    BuiltinNone,
    BuiltinPrint, BuiltinDiagnostic, BuiltinWarning, BuiltinArgumentCount, BuiltinArgument, BuiltinMetalSource,
    BuiltinVolatileLoad, BuiltinVolatileStore,
    BuiltinResize, BuiltinRead, BuiltinWrite, BuiltinByte, BuiltinCount, BuiltinByteStorage, BuiltinByteRegion,
    /* On an integer scalar, in this order: its bits combined, flipped and moved. */
    BuiltinAnd, BuiltinOr, BuiltinXor, BuiltinInverted,
    BuiltinShiftedLeft, BuiltinShiftedRight, BuiltinRotatedLeft, BuiltinRotatedRight,
    BuiltinLiteral, BuiltinMany, BuiltinFilled, BuiltinOptional, BuiltinIteration, BuiltinInsertion, BuiltinInterval, BuiltinMain,
    BuiltinDefault, BuiltinEnvironment, BuiltinSpecializes, BuiltinNarrows, BuiltinPure,
    BuiltinGpu, BuiltinVertex, BuiltinFragment, BuiltinVertexIndex, BuiltinInstanceIndex, BuiltinBuffer,
    BuiltinPosition, BuiltinFlat, BuiltinMetal,
    BuiltinCount_
} RangeBuiltin;
enum {
    BuiltinEffect = 1,   /* a function that writes its message: print, warning, diagnostic */
    BuiltinMutates = 2,  /* a function that changes its receiver */
    BuiltinInert = 4,    /* a macro that marks its target: applying it runs nothing */
    BuiltinGpuMark = 8,  /* a macro gpu.c reads: applying it computes its arguments */
    BuiltinValidation = 16 /* a marker whose Range body checks the finished declaration */
};
int builtinMember(const RangeNode *member);
int builtinMacro(const RangeNode *node);
int isBuiltin(const RangeNode *node, RangeBuiltin which);
RangeBuiltin builtinOf(const RangeNode *node);
int builtinTrait(const RangeNode *node, int trait);
RangeNode *builtinApplication(const RangeNode *node, RangeBuiltin which);
const char *builtinName(RangeBuiltin which);
int appliesBuiltin(const RangeNode *node, RangeBuiltin which);
size_t filledMember(const RangeNode *declaration);
void diagnoseBuiltinMacro(SourceReport *report, RangeNode *macro);
void diagnoseBuiltinFunctions(SourceReport *report, RangeNode *owner);

/* macros.c */
int compilerAttribute(RangeNode *target, RangeNode *attribute);
RangeNode *runMacroApplication(Resolver *vm, RangeNode *attribute);
void mergeEmitted(Resolver *vm, RangeNode *emitted);
Typer *diagnoseMacroApplications(SourceReport *report, int landed);
void queueLaws(Typer *typer, RangeNode *specialization, RangeNode *value, RangeNode *at);
void drainLaws(Typer *typer);

/* typing.c */
RangeFacts *found(RangeNode *key, RangeNode *node);
void patternRow(RangeNode *row, RangeNode **vector, size_t width);
void describeType(char *out, size_t size, const RangeNode *type);
int bareSpecialization(const RangeNode *specialization);
int uninhabited(const RangeNode *type);
int lawInputs(const RangeNode *value, RangeNodeKind *kind, long long *integer, const char **text);
RangeNode **genericSlot(RangeNode *specialization, RangeNode *generic);
RangeNode *specialize(Typer *typer, SourceScope *scope, RangeNode *declaration, RangeNode *arguments, RangeNode *context, RangeNode *at);
RangeNode *ownSpecialization(Typer *typer, RangeNode *declaration);
int unitType(Typer *typer, const RangeNode *type);
int deferredType(const Typer *typer, const RangeNode *type);
int macroTimeType(Typer *typer, const RangeNode *type);
RangeNode *resolveTypeReference(Typer *typer, SourceScope *scope, const char *name, RangeNode *generics, int flags, RangeNode *context, RangeNode *at);
RangeNode *keyOf(const RangeNode *declaration, RangeNode *type);
RangeNode *memberTypeIn(Typer *typer, RangeNode *type, RangeNode *member);
RangeNode *findMember(RangeNode *declaration, const char *name);
RangeNode *memberType(Typer *typer, RangeNode *declaration, RangeNode *member, RangeNode *receiver);
int isEnum(const RangeNode *type);
RangeNode *enumCase(const RangeNode *declaration, const char *name);
int literalWord(const RangeNode *node);
RangeNode *literalRule(const RangeNode *declaration);
int scalarSigned(Typer *typer, const RangeNode *specialization);
int floatLiteralBits(const char *spelling, int bits, long long *raw);
double floatValue(long long raw, int bits);
double floatArithmetic(char op, double left, double right, int bits);
int bytesType(const RangeNode *type);
RangeNode *operatorMeant(Typer *typer, SourceScope *scope, RangeNode *left, const char *symbol, size_t arity,
                         RangeNode *written, RangeNode *right, RangeNode *context, RangeNode *at);
RangeNode *calledFunction(Typer *typer, SourceReport *report, SourceScope *scope, RangeNode *owner, RangeNode *receiver,
                          RangeNode *self, const char *name, RangeNode *call, RangeNode *at);
int operatorName(const char *name);
int shortCircuit(const RangeNode *function);
RangeNode *optionalWrapped(Typer *typer, RangeNode *type, RangeNode **present);
int macroUnion(const RangeNode *type);
RangeNode *wrappingCase(Typer *typer, RangeNode *type, RangeNode *actual);
int constructionInput(const RangeNode *member);
RangeNode *declarationValue(RangeNode *key, RangeNode *node);
int genericTemplate(const RangeNode *function);
int faceDeclaration(const RangeNode *declaration);
int abstractType(const RangeNode *type);
RangeNode *closureResult(Typer *typer, RangeNode *key, RangeNode *closure);
RangeNode *iterationFunction(const RangeNode *declaration, size_t *count);
RangeNode *scalarGeneric(const RangeNode *specialization, const char *name);
int layoutOf(Typer *typer, RangeNode *specialization, RangeNode *at);
int changesReceiver(Typer *typer, RangeNode *function, RangeNode *key);
int holdsState(Typer *typer, RangeNode *type);
int changesBinding(Typer *typer, RangeNode *function, RangeNode *key, RangeNode *parameter);
int mayWrite(Typer *typer, RangeNode *key, RangeNode *owner, RangeNode *place, RangeNode *node);
int compares(Typer *typer, RangeNode *type);
RangeNode *equalityFunction(const RangeNode *type);
void noteWritten(Typer *typer, RangeNode *node);
void diagnoseWritten(Typer *typer);
Typer *newTyper(SourceReport *report, Resolver *vm);
void typerLanguage(Typer *typer);
RangeNode *typeOnDemand(Typer *typer, RangeNode *function, RangeNode *receiver);
void typeValueOnDemand(Typer *typer, RangeNode *member);
int typeMacroOnDemand(Typer *typer, RangeMacroApplication *app);
int typeApplicationOnDemand(Typer *typer, RangeMacroApplication *app);
void checkNarrows(Typer *typer, RangeMacroApplication *app);
void typeCheck(Typer *typer);

/* gpu.c */
void gpuSource(Typer *typer);

/* evaluator.c */
RangeValue *evalNamed(EvalFrame *frame, const RangeNode *declaration);
int evalTruth(RangeValue value);
int evalWrite(Eval *eval, RangeValue value, RangeNode *at, const char **text, size_t *length);
RangeNode *manyElement(Typer *typer, RangeNode *type, RangeNode *member);
RangeNode *constructionArgument(RangeNode *key, RangeNode *member, RangeNode **arguments, size_t count);
RangeNode *constructionSingle(RangeNode *own, RangeNode *declaration, RangeNode **arguments, size_t count, int *defaulted);
int callForm(const RangeNode *target);
int operatorForm(const RangeNode *expr, const RangeNode *function, int bytes);
int evalChoose(Eval *eval, EvalFrame *frame, RangeNode *node, EvalFrame *arm, size_t *chosen);
int evalPlain(Eval *eval, EvalFrame *frame, RangeNode *expr, RangeValue *out);
int evalExpression(Eval *eval, EvalFrame *frame, RangeNode *expr, RangeValue *out);
int evalDeclared(Eval *eval, EvalFrame *frame, RangeNode *node, RangeValue *value);
int evalApplication(Resolver *vm, RangeMacroApplication *app, int shape);

/* codegen.c */
size_t nativeMemberIndex(RangeNode *declaration, RangeNode *member);
void nativeRemember(struct Native *native, RangeNode *node, int status, const RangeValue *value);
int nativeKnownName(struct Native *native, RangeNode *declaration, RangeValue *out);
int emitNative(SourceReport *report, Typer *typer, const char *path, int asWritten, int checking, int tracing, int object, const char *live);

/* The folder of the language's own sources (compiler.c). */
const char *compilerLanguage(void);
const char *compilerProgram(void);
/* Text a macro built, read by Range as a file is (compiler.c). */
RangeNode *compilerParseText(RangeArena *arena, const char *path, const char *text, size_t length,
                             char *error, size_t errorSize);

#endif
