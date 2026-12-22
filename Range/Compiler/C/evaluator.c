/* Known values: the evaluator macro bodies run in, which native code also
 * folds with. */
#define _XOPEN_SOURCE 700
#include "compiler.h"
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- known values ------------------------------------------------------------
 * Macros are ordinary Range code, run here on the values they know: a macro
 * body as the type checker typed it, and every function, closure,
 * construction, and operator it reaches, each the declaration or the C
 * primitive typing chose, as native code runs it. A value keeps the type it
 * was made with, so what typing left to macro time (a value of a macro type,
 * a member kind's value) is chosen from the value it holds when it runs.
 * What only a macro has, its application's target fields, #graph
 * emission, and the applications a use of a declaration needs first, is
 * reached through those nodes alone; outside an application they are not
 * known. Evaluation stops with a message, which the application reports, or
 * with none when typing reported the problem already.
 *
 * Native code runs the same evaluator on the body it compiles, folding: the
 * root frame is that body's, whose names native code holds, and a value is
 * known before run only when everything it reaches is. What is known only at
 * run, an effect, a trap, a limit, or typing that has not run leaves it
 * unknown, and native code compiles it as written. */

static int evalStatement(Eval *, EvalFrame *, RangeNode *);
static int evalInvoke(Eval *, RangeNode *, RangeNode *, RangeValue *, RangeValue *, RangeNode *, RangeNode *, RangeValue *);
static int evalConstruct(Eval *, EvalFrame *, RangeNode *, RangeNode **, size_t, RangeNode *, RangeValue *);

static int evalFail(Eval *eval, RangeNode *at, const char *format, ...)
{
    char text[512]; va_list args; va_start(args,format);
    vsnprintf(text,sizeof(text),format,args); va_end(args);
    eval->message = rangeArenaIntern(eval->vm->arena,text,strlen(text));
    eval->at = at;
    eval->trapped = 0;
    return EvalFailed;
}

/* A trap: what native code would stop on at run, which is known. */
static int evalTrap(Eval *eval, RangeNode *at, const char *format, ...)
{
    char text[512]; va_list args; va_start(args,format);
    vsnprintf(text,sizeof(text),format,args); va_end(args);
    evalFail(eval,at,"%s",text);
    eval->trapped = 1;
    return EvalFailed;
}

/* A problem typing reported already: evaluation stops without another report. */
static int evalStop(Eval *eval)
{
    eval->message = NULL;
    return EvalFailed;
}

/* A limit a macro reports; folding, the value is left to run. */
static int evalLimit(Eval *eval, RangeNode *at, const char *message)
{
    return eval->outside ? EvalUnknown : evalFail(eval,at,"%s",message);
}

static int evalStep(Eval *eval, RangeNode *at)
{
    return ++eval->steps > 100000 ? evalLimit(eval,at,"compile-time evaluation step limit exceeded") : EvalNormal;
}

static int evalDeeper(Eval *eval, RangeNode *at)
{
    return ++eval->depth > 64 ? evalLimit(eval,at,"compile-time call depth exceeded") : EvalNormal;
}

/* Whether a frame is the body native code compiles, or one inside it. */
static int evalRooted(const Eval *eval, const EvalFrame *frame)
{
    for (; eval->outside && frame; frame = frame->parent) if (frame == eval->root) return 1;
    return 0;
}

RangeValue *evalNamed(EvalFrame *frame, const RangeNode *declaration)
{
    for (; frame && declaration; frame = frame->parent)
        for (EvalBinding *binding = frame->bindings; binding; binding = binding->next)
            if (binding->declaration == declaration) return &binding->value;
    return NULL;
}

static void evalBind(Eval *eval, EvalFrame *frame, RangeNode *declaration, RangeValue value)
{
    for (EvalBinding *binding = frame->bindings; binding; binding = binding->next)
        if (binding->declaration == declaration) { binding->value = value; return; }
    EvalBinding *binding = rangeArenaAllocate(eval->vm->arena,sizeof(*binding));
    *binding = (EvalBinding){.declaration=declaration,.value=value,.next=frame->bindings};
    frame->bindings = binding;
}

/* The index of a member of the receiver's construct, or SIZE_MAX. */
static size_t evalMember(const RangeValue *self, RangeNode *member)
{
    if (!self || self->kind != ValueInstance || !member) return SIZE_MAX;
    size_t index = nativeMemberIndex(self->type->resolvedDeclaration,member);
    return index < self->count ? index : SIZE_MAX;
}

/* A value's members or slots change only through its own place: their array
 * is copied first, so the copies of the value made before never change. */
static void evalOwn(Eval *eval, RangeValue *value)
{
    RangeValue *values = rangeArenaAllocate(eval->vm->arena,(value->count ? value->count : 1) * sizeof(*values));
    if (value->count) memcpy(values,value->values,value->count * sizeof(*values));
    value->values = values;
}

static RangeValue *evalValues(Eval *eval, size_t count)
{
    RangeValue *values = rangeArenaAllocate(eval->vm->arena,(count ? count : 1) * sizeof(*values));
    memset(values,0,(count ? count : 1) * sizeof(*values));
    return values;
}

/* A Bool: the condition type's case whose tag is the truth. Without the
 * condition type, a number of no type stands for it. */
static RangeValue evalBool(Eval *eval, int truth)
{
    RangeNode *condition = eval->typer->boolean;
    for (size_t i = 0; condition && condition->kind == RangeNodeEnum && i < condition->itemCount; ++i)
        if (condition->items[i]->kind == RangeNodeEnumCase && condition->items[i]->integer == truth)
            return (RangeValue){.kind=ValueCase,.type=eval->typer->booleanType,.node=condition->items[i]};
    return (RangeValue){.kind=ValueScalar,.integer=truth};
}

int evalTruth(RangeValue value)
{
    return value.kind == ValueCase ? value.node->integer != 0 : value.integer != 0;
}

/* A scalar type (see scalarDeclaration) is that many bits wide, signed or
 * not, as its specialization's generics bits and signed hold. */
static int scalarShape(Typer *typer, RangeNode *type, int *bits, int *isSigned)
{
    if (!type || type->kind != RangeNodeSpecialization || !scalarDeclaration(type->resolvedDeclaration)) return 0;
    RangeNode *width = scalarGeneric(type,"bits");
    if (!width || width->kind != RangeNodeInteger || width->integer <= 0 || width->integer > 64) return 0;
    *bits = (int)width->integer;
    *isSigned = scalarSigned(typer,type) > 0;
    return 1;
}

static __int128 scalarValue(RangeValue value, int isSigned)
{
    return isSigned ? (__int128)value.integer : (__int128)(unsigned long long)value.integer;
}

static int scalarFits(__int128 value, int bits, int isSigned)
{
    __int128 low = isSigned ? -((__int128)1 << (bits - 1)) : 0;
    __int128 high = isSigned ? ((__int128)1 << (bits - 1)) - 1 : ((__int128)1 << bits) - 1;
    return value >= low && value <= high;
}

/* A float scalar is held as its bits, zero-extended, as native code holds it.
 * C reads a literal once its width is known, to the nearest value of that
 * width; a literal too large for it holds no value. */
int floatLiteralBits(const char *spelling, int bits, long long *raw)
{
    if (bits == 32) {
        float value = strtof(spelling,NULL);
        uint32_t held;
        memcpy(&held,&value,sizeof(held));
        *raw = (long long)held;
        return !isinf(value);
    }
    double value = strtod(spelling,NULL);
    memcpy(raw,&value,sizeof(*raw));
    return !isinf(value);
}

/* A float scalar's value: every 32-bit float is exactly one double. */
double floatValue(long long raw, int bits)
{
    if (bits == 32) {
        uint32_t held = (uint32_t)raw;
        float value;
        memcpy(&value,&held,sizeof(value));
        return value;
    }
    double value;
    memcpy(&value,&raw,sizeof(value));
    return value;
}

static long long floatBits(double value, int bits)
{
    long long raw;
    if (bits == 32) {
        float narrow = (float)value;
        uint32_t held;
        memcpy(&held,&narrow,sizeof(held));
        return (long long)held;
    }
    memcpy(&raw,&value,sizeof(raw));
    return raw;
}

/* A float as text: the fewest digits that read back as exactly this value,
 * with a fraction, `1.0`, and an exponent when very large or small, `1e+20`.
 * The helper native code calls (nativeWriteFloatBody) writes the same. */
static void floatText(long long raw, int bits, char *out, size_t size)
{
    double value = floatValue(raw,bits);
    int digits = 0;
    while (snprintf(out,size,"%.*e",digits,value), (bits == 32 ? strtof(out,NULL) : strtod(out,NULL)) != value) ++digits;
    const char *exponent = strchr(out,'e');
    if (!exponent) return; /* inf and -inf */
    int power = atoi(exponent + 1);
    if (power < -4 || power >= 16) return;
    snprintf(out,size,"%.*f",digits - power < 1 ? 1 : digits - power,value);
}

/* The type a literal has where nothing else gives it one: its family's. */
static RangeNode *literalType(Typer *typer, RangeNode *literal)
{
    return literal && literal->resolvedType ? specialize(typer,NULL,literal->resolvedType,NULL,NULL,literal) : NULL;
}

/* A value meeting a typed use: a literal takes the type, if its storage holds
 * it (the type's laws are not run), and a value where an optional of its
 * type is expected is the optional's present case holding it. */
static int evalAdopt(Eval *eval, RangeValue *value, RangeNode *type, RangeNode *at)
{
    if (!type || type->kind != RangeNodeSpecialization || value->kind == ValueNone || value->kind == ValueClosure) return EvalNormal;
    RangeNode *present = NULL, *wrapped = optionalWrapped(eval->typer,type,&present);
    // A macro's values hold a value of a type applying it in that type's case.
    if (!wrapped && macroUnion(type) && value->type && value->type->resolvedDeclaration != type->resolvedDeclaration
        && (present = wrappingCase(eval->typer,type,value->type))) wrapped = memberTypeIn(eval->typer,type,present->items[0]);
    if (wrapped && !(value->kind == ValueCase && value->type && value->type->resolvedDeclaration == type->resolvedDeclaration)) {
        RangeValue *payload = evalValues(eval,1);
        *payload = *value;
        int status = evalAdopt(eval,payload,wrapped,at);
        *value = (RangeValue){.kind=ValueCase,.type=type,.node=present,.values=payload,.count=1};
        return status;
    }
    if (value->kind != ValueLiteral) return EvalNormal;
    RangeNode *literal = value->node, *declaration = type->resolvedDeclaration;
    char name[160]; describeType(name,sizeof(name),type);
    int bits, isSigned;
    if (literal->kind == RangeNodeString && bytesDeclaration(declaration)) {
        *value = (RangeValue){.kind=ValueText,.type=type,.node=literal,.text=value->text,.length=value->length};
        return EvalNormal;
    }
    if (literal->kind == RangeNodeFloat && floatDeclaration(declaration) && scalarShape(eval->typer,type,&bits,&isSigned)) {
        long long raw;
        if (!floatLiteralBits(literal->name,bits,&raw)) return evalFail(eval,at,"%s does not fit %s",literal->name,name);
        *value = (RangeValue){.kind=ValueScalar,.type=type,.integer=raw};
        return EvalNormal;
    }
    if (literal->kind == RangeNodeInteger && !floatDeclaration(declaration) && scalarShape(eval->typer,type,&bits,&isSigned)) {
        if (!scalarFits(value->integer,bits,isSigned)) return evalFail(eval,at,"%lld does not fit %s",value->integer,name);
        *value = (RangeValue){.kind=ValueScalar,.type=type,.integer=value->integer};
        return EvalNormal;
    }
    return evalFail(eval,at,"a %s literal is not a value of %s",
                    literal->kind == RangeNodeString ? "string" : "numeric",name);
}

/* ---- text ---- */

/* A value as a message writes it: integers in decimal, a float as floatText
 * does, a case without a payload by its name, text as its bytes, a declaration
 * by its name, a specialization as a type is described. */
int evalWrite(Eval *eval, RangeValue value, RangeNode *at, const char **text, size_t *length)
{
    char piece[64];
    int bits = 64, isSigned = 1;
    switch (value.kind) {
    case ValueText: *text = value.text; *length = value.length; return EvalNormal;
    case ValueLiteral:
        if (value.node->kind == RangeNodeString) { *text = value.text; *length = value.length; return EvalNormal; }
        if (value.node->kind == RangeNodeFloat) { *text = value.node->name; *length = strlen(*text); return EvalNormal; }
        snprintf(piece,sizeof(piece),"%lld",value.integer);
        break;
    case ValueScalar:
        (void)scalarShape(eval->typer,value.type,&bits,&isSigned);
        if (floatDeclaration(value.type->resolvedDeclaration)) floatText(value.integer,bits,piece,sizeof(piece));
        else snprintf(piece,sizeof(piece),isSigned ? "%lld" : "%llu",value.integer);
        break;
    case ValueCase:
        if (value.count) return evalFail(eval,at,"a compile-time message cannot interpolate this value");
        *text = value.node->name; *length = strlen(*text);
        return EvalNormal;
    case ValueDeclaration:
        if (!value.node->name) return evalFail(eval,at,"a compile-time message cannot interpolate this value");
        *text = value.node->name; *length = strlen(*text);
        if (value.node->kind == RangeNodeSpecialization) {
            // A specialization is written as a type is described: Array<Element: Int>.
            char described[512];
            describeType(described,sizeof(described),value.node);
            *length = strlen(described);
            *text = rangeArenaIntern(eval->vm->arena,described,*length);
        }
        return EvalNormal;
    default: return evalFail(eval,at,"a compile-time message cannot interpolate this value");
    }
    *length = strlen(piece);
    *text = rangeArenaIntern(eval->vm->arena,piece,*length);
    return EvalNormal;
}

/* The text of a message or a string literal: its literal parts, and its
 * interpolated values as they are written. */
static int evalText(Eval *eval, EvalFrame *frame, RangeNode *node, const char **text, size_t *length)
{
    int status;
    if (node->kind != RangeNodeString) {
        RangeValue value;
        status = evalExpression(eval,frame,node,&value);
        return status ? status : evalWrite(eval,value,node,text,length);
    }
    size_t used = 0, capacity = 64;
    char *buffer = malloc(capacity);
    if (!buffer) abort();
    for (size_t i = 0; i < node->itemCount; ++i) {
        RangeNode *part = node->items[i];
        const char *piece = part->name;
        size_t size = (size_t)part->integer;
        if (!(part->flags & RangeFlagLiteral)) {
            RangeValue value;
            status = evalExpression(eval,frame,part->a,&value);
            if (!status) status = evalWrite(eval,value,part->a,&piece,&size);
            if (status) { free(buffer); return status; }
        }
        while (used + size + 1 > capacity) {
            capacity *= 2;
            buffer = realloc(buffer,capacity);
            if (!buffer) abort();
        }
        memcpy(buffer + used,piece,size);
        used += size;
    }
    *text = rangeArenaIntern(eval->vm->arena,buffer,used);
    *length = used;
    free(buffer);
    return EvalNormal;
}

/* ---- the macro-only inputs ---- */

/* A declaration's members and functions include what its written macros
 * emit, so a use of it at macro time first applies those that have not run:
 * `#target.cases.first()` needs the functions @collection gives Array. A failure
 * there fails the application that needed it. */
static void evalPrepare(Eval *eval, RangeNode *declaration)
{
    Resolver *vm = eval->vm;
    if (eval->outside) return; /* folding: every application has run */
    for (size_t i = 0; declaration->c && i < declaration->c->itemCount; ++i) {
        RangeNode *attribute = declaration->c->items[i];
        RangeMacroApplication *app = attribute->macroApplication;
        if (compilerAttribute(declaration,attribute) || !app || app->applied) continue;
        // Validation supplies no members; it needs all emissions to have landed.
        if (builtinTrait(app->declaration,BuiltinValidation)) continue;
        app->applied = 1;
        RangeNode *emitted = vm->emitted, *unit = vm->unit;
        vm->unit = app->unit ? app->unit : unit;
        for (size_t u = 0; u < vm->count; ++u)
            for (size_t j = 0; j < vm->units[u]->itemCount; ++j)
                if (vm->units[u]->items[j] == declaration) vm->unit = vm->units[u];
        mergeEmitted(vm,runMacroApplication(vm,attribute));
        vm->emitted = emitted; vm->unit = unit;
    }
}

/* In a law run, the value the checked specialization gives a declaration:
 * a generic's value there, or the literal in the member it populates; NULL
 * for any other declaration, or outside a law run. */
static RangeNode *lawValue(const RangeMacroApplication *law, RangeNode *declaration)
{
    if (!law || !law->specialization) return NULL;
    if (declaration == law->slot) return law->literal;
    RangeNode **slot = genericSlot(law->specialization,declaration);
    return slot ? *slot : NULL;
}

/* `.value` of a member kind: its initializer, known at macro time, or in a
 * law run the value the checked specialization gives it. A literal is a
 * value of no type yet, which takes its use's type; anything else is typed
 * where it is declared and run without a receiver, so a read of another
 * member is not known. */
static int evalInitializer(Eval *eval, RangeNode *declaration, RangeNode *at, RangeValue *out)
{
    RangeNode *rhs = lawValue(eval->application,declaration);
    if (!rhs) {
        RangeGraphValue raw = rangeGraphStoredField(eval->vm->arena,declaration,"value");
        rhs = !raw.collection && raw.storage == RangeGraphLink && raw.count ? raw.node : NULL;
    }
    RangeNodeKind kind; long long integer; const char *text;
    if (rhs && lawInputs(rhs,&kind,&integer,&text) && kind != RangeNodeCase) {
        *out = (RangeValue){.kind=ValueLiteral,.node=rhs->kind == RangeNodeUnary ? rhs->a : rhs,.integer=integer,
                            .text=text,.length=text ? strlen(text) : 0};
        return EvalNormal;
    }
    typeValueOnDemand(eval->typer,declaration);
    // What typing recorded beside the declaration, such as the absent case
    // `let v: T?` starts as, else what is written.
    if (declaration->lowered) rhs = declaration->lowered;
    if (!rhs) return evalFail(eval,at,"the value of '%s' is not known at macro time",declaration->name);
    EvalFrame none = {0};
    return evalExpression(eval,&none,rhs,out);
}

/* Keep a fixed snapshot of node links across reentrant evaluator calls.
 * Convert just the argument in flight, not a second array of RangeValues. */
typedef struct {
    Eval *eval;
    RangeNode *type, *append, *at, *caseType;
    RangeGraphValue raw;
    RangeValue *out;
} ReflectionFrame;

long compilerBeginCollection(ReflectionFrame *frame)
{
    EvalFrame none = {0};
    return evalConstruct(frame->eval,&none,frame->type,NULL,0,frame->at,frame->out);
}

long compilerInsertElement(ReflectionFrame *frame, long at)
{
    if ((size_t)at >= frame->raw.count) return evalStop(frame->eval);
    RangeNode *node = frame->raw.nodes[at];
    RangeValue ignored, element = {.kind=ValueDeclaration,.node=node};
    if (frame->caseType) element = (RangeValue){.kind=ValueCase,.type=frame->caseType,.node=node};
    else if (frame->raw.storage == RangeGraphBytes)
        element = (RangeValue){.kind=ValueText,.text=node->name,.length=strlen(node->name)};
    return evalInvoke(frame->eval,frame->append,NULL,frame->out,&element,NULL,frame->at,&ignored);
}

long buildReflection(ReflectionFrame *frame, long count);

/* A reflection list, such as Enum.cases: Array<EnumCase>, is the collection
 * its grammar field's type names, built as Range builds one: constructed,
 * then each declaration added in order with the collection's @insertion
 * function. The collection declares @iteration too, so the list can be read. */
static int evalList(Eval *eval, RangeNode *grammar, const char *name, RangeNode *type, RangeGraphValue raw,
                    RangeNode *at, RangeValue *out)
{
    RangeNode *collection = type && type->kind == RangeNodeSpecialization ? type->resolvedDeclaration : NULL;
    if (!collection || collection->kind != RangeNodeConstruct)
        return evalFail(eval,at,"reflection field %s.%s holds declarations; its type must be a collection construct",grammar->name,name);
    // The collection's own applications run first: they may emit the
    // @insertion function, as @collection does for Array.
    evalPrepare(eval,collection);
    size_t insertions = 0, iterations = 0;
    RangeNode *append = insertionFunction(collection,&insertions);
    if (insertions != 1 || append->itemCount != 1)
        return evalFail(eval,at,"reflection field %s.%s is %s, which %s to build it with%s",grammar->name,name,collection->name,
                        insertions > 1 ? "declares more than one @insertion function"
                        : insertions ? "declares an @insertion function that does not take one element"
                        : "declares no @insertion function",
                        eval->vm->emitted ? "; a macro that defines it cannot reflect through it" : "");
    (void)iterationFunction(collection,&iterations);
    if (iterations != 1)
        return evalFail(eval,at,"reflection field %s.%s is %s, which %s; a reflection list's collection declares both @iteration and @insertion%s",
                        grammar->name,name,collection->name,
                        iterations ? "declares more than one @iteration function" : "declares no @iteration function",
                        eval->vm->emitted ? "; a macro that defines it cannot reflect through it" : "");
    ReflectionFrame frame = {.eval=eval,.type=type,.append=append,.at=at,.raw=raw,.out=out};
    return (int)buildReflection(&frame,(long)raw.count);
}

/* `Direction.names`: the Array typing chose, built as a reflection list is,
 * with one case of the declaration added per name, in written order. */
static int evalNames(Eval *eval, EvalFrame *frame, RangeNode *expr, RangeValue *out)
{
    RangeNode *type = found(frame->key,expr)->type, *declaration = found(frame->key,expr)->resolvedDeclaration;
    size_t insertions = 0;
    RangeNode *append = type && type->values ? insertionFunction(type->resolvedDeclaration,&insertions) : NULL;
    if (!append || insertions != 1) return evalStop(eval);
    RangeGraphValue cases = rangeGraphStoredField(eval->vm->arena,declaration,"cases");
    ReflectionFrame list = {.eval=eval,.type=type,.append=append,.at=expr,.caseType=type->values[0],.raw=cases,.out=out};
    return (int)buildReflection(&list,(long)cases.count);
}

/* A single edge, shared by reads and direct splices. Only a read keeps
 * the owner of a name so that a later splice can refer back to it. */
static RangeValue graphScalar(Eval *eval, RangeGraphValue raw, RangeNode *owner)
{
    if (!raw.count) return (RangeValue){0};
    if (raw.storage == RangeGraphBit) return evalBool(eval,raw.boolean);
    if (raw.storage == RangeGraphBytes)
        return (RangeValue){.kind=ValueText,.node=owner,.text=raw.text,.length=strlen(raw.text)};
    return (RangeValue){.kind=ValueDeclaration,.node=raw.node};
}

/* `.field` of a declaration, such as `#target.members`: what C's adapter
 * holds there, as the value its grammar member's type says. An element of
 * `#target.macros`, an application, reads as the Macro it applies: its name. */
static int evalField(Eval *eval, RangeNode *owner, const char *name, RangeNode *at, RangeValue *out)
{
    RangeArena *arena = eval->vm->arena;
    if (eval->outside) return EvalUnknown; /* declarations are values of macros only */
    RangeNode *shape = owner->graphType ? owner->graphType : owner->kind == RangeNodeAttribute ? rangeGraphType(arena,"Macro") : NULL;
    if (rangeGraphFieldFlags(shape,name) < 0 || (!owner->graphType && !same(name,"name")))
        return evalFail(eval,at,"field '%s' is not declared by @type %s",name,shape ? shape->name : rangeNodeKindName(owner->kind));
    if (same(name,"value") && rangeNodeDeclaresValue(owner->kind)) return evalInitializer(eval,owner,at,out);
    RangeGraphValue raw = rangeGraphFieldAt(arena,owner,name,eval->application);
    RangeNode *grammar = owner->graphType ? grammarDeclaration(eval->vm,owner) : shape->resolvedDeclaration;
    RangeNode *member = grammar ? findMember(grammar,name) : NULL;
    if (!member && raw.collection)
        return evalFail(eval,at,"reflection field '%s' has no Range type: %s declares no member '%s' in the loaded grammar",
                        name,grammar ? grammar->name : shape->name,name);
    RangeNode *type = member ? memberType(eval->typer,grammar,member,ownSpecialization(eval->typer,grammar)) : NULL;
    if (raw.collection) {
        RangeNode *present = NULL;
        RangeNode *wrapped = type ? optionalWrapped(eval->typer,type,&present) : NULL;
        int status = evalList(eval,grammar,name,wrapped ? wrapped : type,raw,at,out);
        return status || !wrapped ? status : evalAdopt(eval,out,type,at);
    }
    *out = graphScalar(eval,raw,owner);
    // An optional field, such as Function.output, is a case of the optional.
    RangeNode *present = NULL, *wrapped = type ? optionalWrapped(eval->typer,type,&present) : NULL;
    if (wrapped && out->kind == ValueNone) {
        for (size_t i = 0; i < type->resolvedDeclaration->itemCount; ++i)
            if (type->resolvedDeclaration->items[i]->kind == RangeNodeEnumCase && !type->resolvedDeclaration->items[i]->itemCount)
                *out = (RangeValue){.kind=ValueCase,.type=type,.node=type->resolvedDeclaration->items[i]};
        return EvalNormal;
    }
    if (out->kind == ValueText && !deferredType(eval->typer,type)) out->type = wrapped ? wrapped : type;
    return evalAdopt(eval,out,type,at);
}

/* A copy #graph emits is new code: what the compiler found about the
 * original is found about it afresh. */
static void forgetFacts(RangeNode *copy)
{
    copy->found = 0;
    copy->lowered = copy->narrowed = copy->promoted = copy->specialization = NULL;
}

/* A float written back as code: a literal with every digit of its exact
 * value, so it reads back as this value at any width that holds it, negated
 * when below zero. Infinity has no literal. */
static int evalFloatLiteral(Eval *eval, double value, RangeNode *at, RangeNode **out)
{
    if (isinf(value)) return evalFail(eval,at,"cannot splice infinity: no literal writes it");
    RangeArena *arena = eval->vm->arena;
    char spelled[1500];
    snprintf(spelled,sizeof(spelled),"%.1074f",fabs(value));
    size_t length = strlen(spelled);
    while (spelled[length - 1] == '0' && spelled[length - 2] != '.') --length;
    RangeNode *node = rangeNodeCreate(arena,RangeNodeFloat,at->path,at->line,at->column);
    node->name = rangeArenaIntern(arena,spelled,length);
    if (signbit(value)) {
        RangeNode *negative = rangeNodeCreate(arena,RangeNodeUnary,at->path,at->line,at->column);
        negative->name = "-";
        negative->a = node;
        node = negative;
    }
    *out = node;
    return EvalNormal;
}

/* A spliced value becomes the source a person would have written there: a
 * declaration or a name, a reference; a specialization, a reference with its
 * generic arguments, each spliced in turn, as in `Array<Element: Int>`; a
 * literal or a scalar, a literal. */
static int evalSpliced(Eval *eval, RangeValue value, RangeNode *at, RangeNode **out)
{
    RangeArena *arena = eval->vm->arena;
    RangeNode *node = NULL;
    char spelled[32];
    int bits = 64, isSigned = 1;
    switch (value.kind) {
    case ValueNone: return evalFail(eval,at,"splice has no value");
    case ValueDeclaration: case ValueText: {
        if (value.kind == ValueText && value.node && value.node->kind == RangeNodeString) break;
        RangeNode *type = value.kind == ValueDeclaration && value.node->kind == RangeNodeSpecialization ? value.node : NULL;
        RangeNode *declaration = type ? type->resolvedDeclaration : value.node;
        if (type && declaration->kind == RangeNodeMacro) return evalFail(eval,at,"cannot splice the macro type %s",type->name);
        if (type && bareSpecialization(type)) type = NULL; /* Int<bits: 64, signed: true> is written Int */
        node = rangeNodeCreate(arena,RangeNodeName,at->path,at->line,at->column);
        node->name = value.kind == ValueText ? rangeArenaIntern(arena,value.text,value.length) : declaration->name;
        if (!node->name) return evalFail(eval,at,"cannot splice an unnamed %s",rangeNodeKindName(value.node->kind));
        if (value.kind == ValueDeclaration) node->resolvedDeclaration = declaration;
        if (!type || !type->values || !declaration->generics) break;
        node->generics = rangeNodeCreate(arena,RangeNodeBlock,at->path,at->line,at->column);
        node->generics->name = "genericArguments";
        for (size_t i = 0; i < declaration->generics->itemCount; ++i) {
            RangeNode *generic = declaration->generics->items[i], *held = type->values[i];
            RangeValue argument = {.kind=ValueDeclaration,.node=held};
            EvalFrame none = {0};
            int typed = generic->kind == RangeNodeTypeParameter;
            int status = !held || (typed && held->kind != RangeNodeSpecialization)
                ? evalFail(eval,at,"cannot splice %s: its generic %s holds no type or value a reference can write",declaration->name,generic->name)
                : typed ? EvalNormal : evalExpression(eval,&none,held,&argument);
            RangeNode *written = rangeNodeCreate(arena,RangeNodeArgument,at->path,at->line,at->column);
            written->name = generic->name;
            if (!status) status = evalSpliced(eval,argument,at,&written->a);
            if (status) return status;
            rangeNodeAppend(arena,node->generics,written);
        }
        break;
    }
    case ValueLiteral: case ValueScalar:
        if (value.kind == ValueLiteral && value.node->kind != RangeNodeInteger) break;
        (void)scalarShape(eval->typer,value.type,&bits,&isSigned);
        if (value.kind == ValueScalar && floatDeclaration(value.type->resolvedDeclaration)) {
            int status = evalFloatLiteral(eval,floatValue(value.integer,bits),at,&node);
            if (status) return status;
            break;
        }
        node = rangeNodeCreate(arena,RangeNodeInteger,at->path,at->line,at->column);
        node->integer = isSigned && value.integer < 0 ? -value.integer : value.integer;
        snprintf(spelled,sizeof(spelled),isSigned ? "%lld" : "%llu",node->integer);
        node->name = rangeArenaIntern(arena,spelled,strlen(spelled));
        if (isSigned && value.integer < 0) {
            RangeNode *negative = rangeNodeCreate(arena,RangeNodeUnary,at->path,at->line,at->column);
            negative->name = "-";
            negative->a = node;
            node = negative;
        }
        break;
    case ValueCase:
        // A case a literal writes is written as that literal.
        if (value.count || !value.type || !literalRule(value.type->resolvedDeclaration)
            || !literalMatch(eval->vm,at,literalRule(value.type->resolvedDeclaration)->literalPattern,value.node->name))
            return evalFail(eval,at,"cannot splice a compile-time enum value");
        node = rangeNodeCreate(arena,RangeNodeCase,at->path,at->line,at->column);
        node->name = value.node->name;
        node->resolvedType = value.type->resolvedDeclaration;
        break;
    default: return evalFail(eval,at,"cannot splice a compile-time %s value",value.kind == ValueClosure ? "closure" : "construct");
    }
    if (!node) {
        // A string literal, copied where the splice stands.
        node = rangeArenaAllocate(arena,sizeof(*node));
        *node = *value.node;
        forgetFacts(node);
        node->path = at->path; node->line = at->line; node->column = at->column;
    }
    node->emittedBy = eval->application->attribute;
    *out = node;
    return EvalNormal;
}

/* A splice: its value, spliced. `#target.field` is the node or the name C
 * holds there. */
static int evalSplice(Eval *eval, EvalFrame *frame, RangeNode *at, RangeNode **out)
{
    RangeValue value;
    if (at->kind == RangeNodeMemberAccess && at->a->kind == RangeNodeEnvironment && same(at->a->name,"target")
        && !found(frame->key,at)->narrowed) {
        RangeNode *target = eval->application->target;
        // Constraint expansion also splices a synthetic, unlinked target.
        if (rangeGraphFieldFlags(rangeGraphShape(eval->vm->arena,target->kind),at->name) < 0)
            return evalFail(eval,at,"field '%s' is not declared by the target grammar",at->name);
        RangeGraphValue raw = rangeGraphStoredField(eval->vm->arena,target,at->name);
        if (raw.collection) return evalFail(eval,at,"cannot splice a list of %zu declarations",raw.count);
        value = graphScalar(eval,raw,NULL);
    } else {
        int status = evalExpression(eval,frame,at,&value);
        if (status) return status;
    }
    return evalSpliced(eval,value,at,out);
}

/* Copy one quoted declaration for this application, filling its splices.
 * Nested macro declarations keep their own splices for their own runs. */
static int evalEmitNode(Eval *eval, EvalFrame *frame, RangeNode *node, int splice, RangeNode **out)
{
    *out = NULL;
    if (!node) return EvalNormal;
    RangeNode *attribute = eval->application->attribute;
    // An unnamed block spliced as an expression contributes its expression,
    // not a reference to a declaration. Keep the original source locations.
    if (splice && node->kind == RangeNodeEnvironment && same(node->name,"target")
        && eval->application->target->kind == RangeNodeMain) {
        RangeNode *body = eval->application->target->a;
        RangeNode *value = eval->application->target->b;
        if (!value && body->itemCount == 1 && body->items[0]->kind == RangeNodeExpressionStatement)
            value = body->items[0]->a;
        if (!value) return evalFail(eval,attribute,"@%s needs one expression in its block",attribute->name);
        eval->application->splicedBody = 1;
        return evalEmitNode(eval,frame,value,0,out);
    }
    if (splice && spliceChain(node)) return evalSplice(eval,frame,node,out);
    if (node->kind == RangeNodeMacro) splice = 0;
    size_t mask = eval->emittedCapacity - 1, slot = ((uintptr_t)node >> 4) & mask;
    if (eval->emittedCapacity)
        for (; eval->emittedFrom[slot]; slot = (slot + 1) & mask)
            if (eval->emittedFrom[slot] == node) { *out = eval->emittedTo[slot]; return EvalNormal; }
    if (2 * (eval->emittedCount + 1) > eval->emittedCapacity) {
        // Grow, keeping every pair.
        size_t capacity = eval->emittedCapacity ? eval->emittedCapacity * 2 : 256;
        RangeNode **from = rangeArenaAllocate(eval->vm->arena,capacity * sizeof(*from));
        RangeNode **to = rangeArenaAllocate(eval->vm->arena,capacity * sizeof(*to));
        memset(from,0,capacity * sizeof(*from));
        for (size_t i = 0; i < eval->emittedCapacity; ++i) {
            if (!eval->emittedFrom[i]) continue;
            size_t j = ((uintptr_t)eval->emittedFrom[i] >> 4) & (capacity - 1);
            while (from[j]) j = (j + 1) & (capacity - 1);
            from[j] = eval->emittedFrom[i]; to[j] = eval->emittedTo[i];
        }
        eval->emittedFrom = from; eval->emittedTo = to; eval->emittedCapacity = capacity;
        mask = capacity - 1;
        for (slot = ((uintptr_t)node >> 4) & mask; from[slot]; slot = (slot + 1) & mask) {}
    }
    RangeNode *copy = rangeArenaAllocate(eval->vm->arena,sizeof(*copy));
    *copy = *node;
    eval->emittedFrom[slot] = node; eval->emittedTo[slot] = copy; ++eval->emittedCount;
    copy->emittedBy = attribute;
    forgetFacts(copy);
    copy->resolvedDeclaration = NULL;
    copy->macroApplication = NULL;
    copy->items = NULL; copy->itemCount = 0; copy->itemCapacity = 0;
    int status;
    if ((status = evalEmitNode(eval,frame,node->a,splice,&copy->a))
        || (status = evalEmitNode(eval,frame,node->b,splice,&copy->b))
        || (status = evalEmitNode(eval,frame,node->c,splice,&copy->c))
        || (status = evalEmitNode(eval,frame,node->generics,splice,&copy->generics))
        || (status = evalEmitNode(eval,frame,node->annotations,splice,&copy->annotations))
        || (status = evalEmitNode(eval,frame,node->rhsReference,splice,&copy->rhsReference))) return status;
    for (size_t i = 0; i < node->itemCount; ++i) {
        RangeNode *item;
        if ((status = evalEmitNode(eval,frame,node->items[i],splice,&item))) return status;
        // `#members` among a construct's members: the text it holds is read
        // as the declarations a person would have written there.
        if (splice && node->items[i]->kind == RangeNodeEnvironment
            && (copy->kind == RangeNodeConstruct || copy->kind == RangeNodeExtension)) {
            const char *text = !item ? NULL : item->kind == RangeNodeName && !item->resolvedDeclaration ? item->name
                : item->kind == RangeNodeString && item->itemCount == 1 && (item->items[0]->flags & RangeFlagLiteral) ? item->items[0]->name : NULL;
            if (!text) return evalFail(eval,node->items[i],"#%s stands for members only when it holds text",node->items[i]->name);
            size_t length = strlen(text) + 26;
            char *source = rangeArenaAllocate(eval->vm->arena,length + 1), error[256];
            snprintf(source,length + 1,"construct Spliced {\n%s\n}\n",text);
            RangeNode *unit = compilerParseText(eval->vm->arena,node->path,source,strlen(source),error,sizeof(error));
            if (!unit || unit->itemCount != 1) return evalFail(eval,node->items[i],"#%s does not read as members: %s",node->items[i]->name,error);
            RangeNode *held = unit->items[0];
            for (size_t j = 0; j < held->itemCount; ++j) {
                // Literal spans belong to the parsed text, not the macro file.
                held->items[j]->source = unit->source;
                held->items[j]->emittedBy = copy->emittedBy;
                rangeNodeAppend(eval->vm->arena,copy,held->items[j]);
            }
            continue;
        }
        rangeNodeAppend(eval->vm->arena,copy,item);
    }
    if (splice) spliceDeclarationType(copy,node);
    // `let x: #type`, where #type holds text such as "Float<bits: 32>": the
    // text is read as the type a person would have written there.
    if (splice && rangeNodeDeclaresValue(copy->kind) && !copy->typeName && copy->itemCount == 1
        && copy->items[0]->kind == RangeNodeArgument && spliceChain(node->items[0]->a)) {
        RangeNode *text = copy->items[0]->a;
        if (text && text->kind == RangeNodeString && text->itemCount == 1 && (text->items[0]->flags & RangeFlagLiteral)) {
            char source[600], error[256];
            int length = snprintf(source,sizeof(source),"construct Spliced { let held: %s }\n",text->items[0]->name);
            RangeNode *unit = length > 0 && (size_t)length < sizeof(source)
                ? compilerParseText(eval->vm->arena,node->path,source,(size_t)length,error,sizeof(error)) : NULL;
            RangeNode *held = unit && unit->itemCount == 1 && unit->items[0]->itemCount == 1 ? unit->items[0]->items[0] : NULL;
            if (!held || !held->typeName) return evalFail(eval,node,"'%s' is not a type",text->items[0]->name);
            copy->typeName = held->typeName;
            copy->generics = held->generics;
            copy->rhsReference = held->rhsReference;
            copy->itemCount = 0;
        }
    }
    // `let #name: T`: the member takes the text the macro local holds.
    if (splice && node->name && node->name[0] == '#' && spliceChain(node->annotations)) {
        RangeNode *held = copy->annotations;
        const char *name = held && held->kind == RangeNodeName ? held->name
            : held && held->kind == RangeNodeString && held->itemCount == 1 && (held->items[0]->flags & RangeFlagLiteral) ? held->items[0]->name : NULL;
        if (!name || !*name) return evalFail(eval,node,"#%s names a member only when it holds text",node->annotations->name);
        if (strspn(name,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789") != strlen(name)
            || (*name >= '0' && *name <= '9'))
            return evalFail(eval,attribute,"'%s' is not a member name",name);
        copy->name = name;
        if (copy->kind == RangeNodeConstruct)
            for (size_t i = 0; i < copy->itemCount; ++i)
                if (copy->items[i]->kind == RangeNodeFunction) copy->items[i]->typeName = name;
        copy->annotations = NULL;
    }
    *out = copy;
    return EvalNormal;
}

/* A #graph block's declarations, into the running application's output. */
static int evalEmit(Eval *eval, EvalFrame *frame, RangeNode *emission)
{
    // A parameter belongs to its function's signature, which is read before
    // macros run; what a parameter's macro would emit, and where it lands, is
    // not decided.
    if (eval->application->target->kind == RangeNodeParameter)
        return evalFail(eval,emission,"#graph in a macro applied to a parameter is not implemented: where code emitted for "
                        "parameter '%s' of '%s' would land is not decided",eval->application->target->name,
                        eval->application->target->owner ? eval->application->target->owner->name : "?");
    for (size_t i = 0; i < emission->b->itemCount; ++i) {
        // Each emitted declaration is a fresh copy, sharing only within itself.
        if (eval->emittedCapacity) memset(eval->emittedFrom,0,eval->emittedCapacity * sizeof(*eval->emittedFrom));
        eval->emittedCount = 0;
        RangeNode *copy;
        int status = evalEmitNode(eval,frame,emission->b->items[i],1,&copy);
        if (status) return status;
        rangeNodeAppend(eval->vm->arena,eval->vm->emitted,copy);
    }
    return EvalNormal;
}

/* ---- calls ---- */

/* The element type of `member`, @many storage of `type`. */
RangeNode *manyElement(Typer *typer, RangeNode *type, RangeNode *member)
{
    SourceScope scope = {.owner=type->resolvedDeclaration};
    return resolveTypeReference(typer,&scope,member->typeName,member->generics,member->flags & ~RangeFlagMany,type,member);
}

/* The value of `type` that zeroed storage holds, as native code zero-fills
 * new slots: a scalar 0, no bytes, an enum's tag-0 case with zero fields,
 * or a construct with zero members and no slots. A field stored out of
 * line, as one holding its own enum is, holds no value then. */
static RangeValue evalZero(Eval *eval, RangeNode *type, unsigned depth)
{
    int bits, isSigned;
    if (!type || type->kind != RangeNodeSpecialization || depth > 16) return (RangeValue){0};
    RangeNode *declaration = type->resolvedDeclaration;
    if (scalarShape(eval->typer,type,&bits,&isSigned)) return (RangeValue){.kind=ValueScalar,.type=type};
    if (bytesDeclaration(declaration)) return (RangeValue){.kind=ValueText,.type=type,.text=""};
    int variant = declaration->kind == RangeNodeEnum;
    RangeValue zero = {.kind=variant ? ValueCase : ValueInstance,.type=type,.count=variant ? 0 : declaration->itemCount};
    for (size_t i = 0; variant && !zero.node && i < declaration->itemCount; ++i)
        if (declaration->items[i]->kind == RangeNodeEnumCase && !declaration->items[i]->integer) {
            zero.node = declaration->items[i];
            zero.count = zero.node->itemCount;
        }
    zero.values = evalValues(eval,zero.count);
    for (size_t i = 0; i < zero.count; ++i) {
        RangeNode *member = variant ? zero.node->items[i] : declaration->items[i];
        if (!variant && (!rangeNodeDeclaresValue(member->kind) || builtinMember(member) || member->kind == RangeNodeDerived
                         || member->kind == RangeNodeBinding)) continue;
        zero.values[i] = member->flags & RangeFlagMany ? (RangeValue){.kind=ValueSlots}
            : evalZero(eval,memberTypeIn(eval->typer,type,member),depth + 1);
    }
    return zero;
}

/* The builtin functions print, warning, and diagnostic: the message,
 * written to the compiler's output, reported as a warning at the
 * application (a law run per specialization repeats nothing), or ending
 * evaluation as a failure where it is called. Folding, they run at run. */
static int evalEffect(Eval *eval, RangeNode *function, RangeValue message, RangeNode *at)
{
    if (eval->outside) return EvalUnknown;
    RangeNode *site = at->kind == RangeNodeCall && at->a ? at->a : at;
    const char *text; size_t length;
    int status = evalWrite(eval,message,site,&text,&length);
    if (status) return status;
    if (isBuiltin(function,BuiltinWarning)) {
        RangeNode *application = eval->application && eval->application->attribute ? eval->application->attribute : site;
        if (eval->vm->report && !(eval->application && eval->application->specialization))
            sourceDiagnostic(eval->vm->report,application,1,"macro","%.*s",(int)length,text);
        return EvalNormal;
    }
    // What a macro refuses is wrong where it is applied. One shaping a copy
    // reports at the use that wrote its values, or at the declaration.
    RangeNode *target = eval->application ? eval->application->target : NULL;
    if (eval->application && eval->application->attribute
        && (!eval->application->specialization || builtinTrait(eval->application->declaration,BuiltinValidation)))
        site = eval->application->attribute;
    if (target && (target->shapedAt || target->shapedFrom || target->shapes)) site = target->shapedAt ? target->shapedAt : target;
    if (isBuiltin(function,BuiltinDiagnostic)) return evalFail(eval,site,"%.*s",(int)length,text);
    printf("%.*s\n",(int)length,text);
    return EvalNormal;
}

/* The integer builtins on a scalar's bits, as compiled code does them (see
 * nativeBits): nothing traps but a negative count. */
static int evalBits(Eval *eval, RangeNode *function, RangeBuiltin which, RangeValue *self, RangeValue *arguments, RangeNode *at, RangeValue *out)
{
    int bits, isSigned;
    if (!self || self->kind != ValueScalar || !scalarShape(eval->typer,self->type,&bits,&isSigned) || floatDeclaration(self->type->resolvedDeclaration))
        return evalFail(eval,at,"no C primitive is implemented for builtin function '%s'",function->name);
    unsigned long long mask = bits == 64 ? ~0ull : (1ull << bits) - 1, u = (unsigned long long)self->integer & mask, r = 0;
    long long n = which == BuiltinInverted ? 0 : arguments[0].integer;
    if (which == BuiltinAnd) r = u & (unsigned long long)n;
    else if (which == BuiltinOr) r = u | ((unsigned long long)n & mask);
    else if (which == BuiltinXor) r = u ^ ((unsigned long long)n & mask);
    else if (which == BuiltinInverted) r = ~u;
    else if (n < 0) return evalTrap(eval,at,"'%s' by a negative count",function->name);
    else if (which == BuiltinShiftedLeft) r = n < bits ? u << n : 0;
    else if (which == BuiltinShiftedRight && isSigned) {
        long long value = self->integer;
        r = (unsigned long long)(value < 0 ? ~(~value >> (n < 63 ? n : 63)) : value >> (n < 63 ? n : 63));
    } else if (which == BuiltinShiftedRight) r = n < 64 ? u >> n : 0;
    else {
        n %= bits;
        if (which == BuiltinRotatedLeft) n = (bits - n) % bits;
        r = n ? u >> n | u << (bits - n) : u;
    }
    r &= mask;
    if (isSigned && bits < 64 && (r >> (bits - 1) & 1)) r |= ~mask;
    *out = (RangeValue){.kind=ValueScalar,.type=self->type,.integer=(long long)r};
    return EvalNormal;
}

/* A C primitive a function declares with @builtin: on its receiver, one
 * byte of a bytes value, or the slot primitives on the receiver's one
 * @many member, whose new slots hold zero values, each new slot a step; at
 * the top level, the effects print, warning, and diagnostic. */
static int evalBuiltin(Eval *eval, RangeNode *function, RangeValue *self, RangeValue *arguments, RangeNode *at, RangeValue *out)
{
    RangeBuiltin which = builtinOf(function);
    if (builtinTrait(function,BuiltinEffect))
        return evalEffect(eval,function,arguments[0],at);
    // Neither startup arguments nor volatile memory belong to the compiler.
    if (which == BuiltinArgumentCount || which == BuiltinArgument ||
        which == BuiltinVolatileLoad || which == BuiltinVolatileStore) return EvalUnknown;
    // The GPU code's text is written once typing ends; Metal's own functions run only on the GPU.
    if (which == BuiltinMetalSource) {
        if (!eval->typer->metal) return eval->outside ? EvalUnknown : evalFail(eval,at,"the program's GPU code is written once it is typed, after macro time");
        *out = (RangeValue){.kind=ValueText,.type=found(NULL,function)->type,.text=eval->typer->metal,.length=eval->typer->metalLength};
        return EvalNormal;
    }
    if (appliesBuiltin(function,BuiltinMetal)) return evalFail(eval,at,"'%s' has a value only in GPU code",function->name);
    if (which >= BuiltinAnd && which <= BuiltinRotatedRight) return evalBits(eval,function,which,self,arguments,at,out);
    if (which == BuiltinByteRegion || which == BuiltinByteStorage) {
        RangeValue source = arguments[0];
        int array = which == BuiltinByteStorage;
        long long start = array ? 0 : arguments[1].integer, end = arguments[array ? 1 : 2].integer;
        RangeValue *slots = NULL;
        if (array && source.kind == ValueInstance)
            for (size_t i = 0; i < source.count; ++i)
                if (source.values[i].kind == ValueSlots) { slots = &source.values[i]; break; }
        if (array ? !slots : source.kind != ValueText) return evalStop(eval);
        if (start < 0 || end < start || (size_t)end > (array ? slots->count : source.length))
            return evalTrap(eval,at,"byte region is outside the storage");
        size_t length = (size_t)(end - start);
        char *text = rangeArenaAllocate(eval->vm->arena,length + 1);
        if (array) {
            for (size_t i = 0; i < length; ++i) text[i] = (char)slots->values[i].integer;
        } else if (length) memcpy(text,source.text + start,length);
        text[length] = '\0';
        *out = (RangeValue){.kind=ValueText,.type=function->type,.text=text,.length=length};
        return EvalNormal;
    }
    if (self && self->kind == ValueText && which == BuiltinByte) {
        if (arguments[0].integer < 0 || (size_t)arguments[0].integer >= self->length) return evalTrap(eval,at,"byte index is outside the bytes");
        *out = (RangeValue){.kind=ValueScalar,.type=function->type,.integer=(unsigned char)self->text[arguments[0].integer]};
        return EvalNormal;
    }
    if (!self || self->kind != ValueInstance || (which != BuiltinResize && which != BuiltinRead && which != BuiltinWrite))
        return evalFail(eval,at,"no C primitive is implemented for builtin function '%s'",function->name);
    RangeNode *declaration = self->type->resolvedDeclaration;
    size_t many = SIZE_MAX, found = 0;
    for (size_t i = 0; i < self->count; ++i)
        if (rangeNodeDeclaresValue(declaration->items[i]->kind) && (declaration->items[i]->flags & RangeFlagMany)) { many = i; ++found; }
    if (found != 1) return evalFail(eval,at,"builtin function '%s' requires exactly one @many member in %s",function->name,declaration->name);
    evalOwn(eval,self);
    RangeValue *slots = &self->values[many];
    long long index = arguments[0].integer;
    if (which == BuiltinResize) {
        if (index < 0) return evalTrap(eval,at,"resize to a negative slot count");
        size_t kept = (size_t)index < slots->count ? (size_t)index : slots->count;
        eval->steps += (size_t)index - kept < 100000 ? (unsigned)((size_t)index - kept) : 100000;
        int status = evalStep(eval,at);
        if (status) return status;
        RangeValue *values = evalValues(eval,(size_t)index), zero = evalZero(eval,manyElement(eval->typer,self->type,declaration->items[many]),0);
        memcpy(values,slots->values,kept * sizeof(*values));
        for (size_t i = kept; i < (size_t)index; ++i) values[i] = zero;
        *slots = (RangeValue){.kind=ValueSlots,.values=values,.count=(size_t)index};
        return EvalNormal;
    }
    // As native code: the filled slots, and never more than there are.
    size_t filled = filledMember(declaration), count = slots->count;
    if (filled != SIZE_MAX && self->values[filled].kind != ValueScalar && self->values[filled].kind != ValueLiteral) return evalStop(eval);
    if (filled != SIZE_MAX && (unsigned long long)self->values[filled].integer < count) count = (size_t)self->values[filled].integer;
    if (index < 0 || (size_t)index >= count)
        return filled == SIZE_MAX ? evalTrap(eval,at,"slot index is outside the @many storage")
            : evalTrap(eval,at,"no element at %lld: count is %zu",index,count);
    if (which == BuiltinRead) { *out = slots->values[index]; return EvalNormal; }
    evalOwn(eval,slots);
    slots->values[index] = arguments[1];
    return EvalNormal;
}

/* Run `function`, as typed under `key`, with these arguments, one per
 * parameter in order, or, given the `call` they are written in, one per
 * argument of it, each filling an open slot or replacing a filled let; on
 * `self` when it is a method: its body, or the C primitive it declares. A
 * generic function's specialization was typed as it was made; without a
 * key, the function is typed for its receiver first. */
static int evalInvoke(Eval *eval, RangeNode *function, RangeNode *key, RangeValue *self, RangeValue *arguments, RangeNode *call,
                      RangeNode *at, RangeValue *out)
{
    *out = (RangeValue){0};
    int status;
    if (!key && !eval->outside) key = typeOnDemand(eval->typer,function,self ? self->type : NULL);
    else if (!key) key = keyOf(function->owner,self ? self->type : NULL);
    if (found(key,function)->found & RangeFlagInvalid) return evalStop(eval);
    EvalFrame frame = {.self=self,.function=function,.key=key};
    size_t count = call ? call->itemCount : function->itemCount;
    RangeNode **inputs = call ? rangeArenaAllocate(eval->vm->arena,(count ? count : 1) * sizeof(*inputs)) : function->items;
    if (call) callInputs(function,call,inputs);
    for (size_t i = 0; i < count; ++i)
        if (!inputs[i] || (status = evalAdopt(eval,&arguments[i],found(frame.key,inputs[i])->type,at))) return inputs[i] ? status : evalStop(eval);
    if (function->flags & RangeFlagBuiltin) return evalBuiltin(eval,function,self,arguments,at,out);
    if (!function->a) return evalFail(eval,at,"'%s' has no body to run at macro time",function->name);
    // Folding, typing never runs: a body not typed yet is left to run.
    if (eval->outside && !(found(key,function)->found & RangeFlagTyped)) return EvalUnknown;
    if ((status = evalDeeper(eval,at))) return status;
    frame.output = found(frame.key,function)->type;
    for (size_t i = 0; i < count; ++i) evalBind(eval,&frame,inputs[i],arguments[i]);
    status = evalStatement(eval,&frame,function->a);
    --eval->depth;
    if (status == EvalReturn) { *out = eval->returned; return EvalNormal; }
    if (status) return status;
    if (frame.output && !unitType(eval->typer,frame.output))
        return evalFail(eval,at,"'%s' ended without returning a value",function->name);
    return EvalNormal;
}

/* `where(element)`: the closure's body with its parameters bound, in the
 * frame where it was written. It yields its one expression, or what `return`
 * gives; `return` ends the closure only. */
static int evalCallClosure(Eval *eval, RangeValue *closure, RangeValue *arguments, RangeNode *at, RangeValue *out)
{
    RangeNode *literal = closure->node, *key = closure->frame->key, *type = found(key,literal)->type;
    if (type && type->kind != RangeNodeFunctionType) type = NULL;
    int status = evalDeeper(eval,at);
    if (status) return status;
    EvalFrame frame = {.parent=closure->frame,.self=closure->frame->self,.function=closure->frame->function,
                       .output=type ? type->a : NULL,.key=key};
    for (size_t i = 0; i < literal->itemCount && !status; ++i) {
        status = evalAdopt(eval,&arguments[i],found(key,literal->items[i])->type,at);
        evalBind(eval,&frame,literal->items[i],arguments[i]);
    }
    RangeNode *value = closureResult(eval->typer,key,literal);
    if (!status && value) status = evalExpression(eval,&frame,value,out);
    else if (!status) {
        *out = (RangeValue){0};
        status = evalStatement(eval,&frame,literal->a);
        if (status == EvalReturn) { *out = eval->returned; status = EvalNormal; }
    }
    --eval->depth;
    return status ? status : evalAdopt(eval,out,frame.output,at);
}

/* A case with its payload, one argument per field in order. */
static int evalCase(Eval *eval, EvalFrame *frame, RangeNode *type, RangeNode *entry, RangeNode **arguments, size_t count, RangeValue *out)
{
    RangeValue *payload = evalValues(eval,count);
    for (size_t i = 0; i < count; ++i) {
        int status = evalExpression(eval,frame,arguments[i]->a,&payload[i]);
        if (!status && type && i < entry->itemCount) status = evalAdopt(eval,&payload[i],memberTypeIn(eval->typer,type,entry->items[i]),arguments[i]);
        if (status) return status;
    }
    *out = (RangeValue){.kind=ValueCase,.type=type,.node=entry,.values=payload,.count=count};
    return EvalNormal;
}

/* The value a construction gives a member, in both walkers: the argument
 * naming it, read under `key`; NULL when none does, and the member takes
 * its default. */
RangeNode *constructionArgument(RangeNode *key, RangeNode *member, RangeNode **arguments, size_t count)
{
    RangeNode *value = NULL;
    for (size_t j = 0; j < count; ++j) if (found(key,arguments[j])->resolvedDeclaration == member) value = arguments[j]->a;
    return value;
}

/* A scalar's or a bytes value's single input, the value itself: the
 * argument, else, *defaulted, the default of its first construction input
 * that has one, read under `own`; NULL for neither, and the value is zero. */
RangeNode *constructionSingle(RangeNode *own, RangeNode *declaration, RangeNode **arguments, size_t count, int *defaulted)
{
    *defaulted = !count;
    if (count) return arguments[0]->a;
    for (size_t i = 0; i < declaration->itemCount; ++i)
        if (constructionInput(declaration->items[i]) && declarationValue(own,declaration->items[i]))
            return declarationValue(own,declaration->items[i]);
    return NULL;
}

/* `Point(x: 1)`: each stored member is its argument or its default, which
 * sees the members before it; @many storage starts with no slots. A scalar's
 * or a bytes value's single input is the value itself, and an enum's the
 * case value given. */
static int evalConstruct(Eval *eval, EvalFrame *frame, RangeNode *type, RangeNode **arguments, size_t count, RangeNode *at,
                         RangeValue *out)
{
    if (!type || type->kind != RangeNodeSpecialization) return evalStop(eval);
    RangeNode *declaration = type->resolvedDeclaration;
    evalPrepare(eval,declaration);
    EvalFrame defaults = {.key=keyOf(declaration,type)};
    int status, bits, isSigned, defaulted;
    if (bytesDeclaration(declaration) || scalarShape(eval->typer,type,&bits,&isSigned)) {
        for (size_t i = 0; i < declaration->itemCount; ++i)
            if (constructionInput(declaration->items[i])) (void)memberTypeIn(eval->typer,type,declaration->items[i]); /* its default, as this specialization has it */
        RangeNode *value = constructionSingle(defaults.key,declaration,arguments,count,&defaulted);
        if (!value) { *out = evalZero(eval,type,0); return EvalNormal; }
        status = evalExpression(eval,defaulted ? &defaults : frame,value,out);
        // A number made from a value of another number type: that value, or a trap.
        RangeNode *from = defaulted ? NULL : found(frame->key,value)->type;
        int fromBits, fromSigned;
        if (!status && from && from != type && !bytesDeclaration(declaration) && scalarShape(eval->typer,from,&fromBits,&fromSigned)) {
            if ((status = evalAdopt(eval,out,from,at))) return status;
            if (out->kind != ValueScalar) return EvalUnknown;
            int fromFloat = floatDeclaration(from->resolvedDeclaration), toFloat = floatDeclaration(declaration);
            char name[160]; describeType(name,sizeof(name),type);
            long long raw = out->integer;
            if (fromFloat && !toFloat) return evalStop(eval);
            if (!fromFloat && !toFloat) {
                if (!scalarFits(scalarValue(*out,fromSigned),bits,isSigned)) return evalTrap(eval,at,"the value does not fit %s",name);
            } else if (!fromFloat) {
                __int128 whole = scalarValue(*out,fromSigned);
                double nearest = bits == 32 ? (double)(float)whole : (double)whole;
                // 2^64 and above is no __int128 a 64-bit integer holds.
                if (nearest >= 18446744073709551616.0 || (__int128)nearest != whole) return evalTrap(eval,at,"the value has no exact %s",name);
                raw = floatBits(nearest,bits);
            } else {
                double held = floatValue(raw,fromBits);
                if (bits == 32 && (double)(float)held != held) return evalTrap(eval,at,"the value has no exact %s",name);
                raw = floatBits(held,bits);
            }
            *out = (RangeValue){.kind=ValueScalar,.type=type,.integer=raw};
            return EvalNormal;
        }
        return status ? status : evalAdopt(eval,out,type,at);
    }
    if (declaration->kind == RangeNodeEnum) {
        if (count != 1) return evalStop(eval);
        status = evalExpression(eval,frame,arguments[0]->a,out);
        return status ? status : evalAdopt(eval,out,type,at);
    }
    RangeValue instance = {.kind=ValueInstance,.type=type,.count=declaration->itemCount};
    instance.values = evalValues(eval,instance.count);
    defaults.self = &instance;
    for (size_t i = 0; i < instance.count; ++i) {
        RangeNode *member = declaration->items[i], *value = constructionArgument(frame->key,member,arguments,count);
        if (!rangeNodeDeclaresValue(member->kind) || builtinMember(member) || member->kind == RangeNodeDerived) continue;
        if (member->flags & RangeFlagMany) { instance.values[i] = (RangeValue){.kind=ValueSlots}; continue; }
        RangeNode *memberType = memberTypeIn(eval->typer,type,member);
        if (value) status = evalExpression(eval,frame,value,&instance.values[i]);
        else if ((value = declarationValue(defaults.key,member)) == member)
            status = evalConstruct(eval,&defaults,memberType,member->items,member->itemCount,member,&instance.values[i]);
        else if (value) status = evalExpression(eval,&defaults,value,&instance.values[i]);
        else continue; /* a required input: typing reports it missing */
        if (!status) status = evalAdopt(eval,&instance.values[i],memberType,value);
        if (status) return status;
    }
    *out = instance;
    return EvalNormal;
}

/* The value a place names, to change in place: a local, a parameter, or a
 * member of the receiver, or a member of one of those; NULL for any other
 * expression. */
static RangeValue *evalPlace(Eval *eval, EvalFrame *frame, RangeNode *expr)
{
    RangeFacts *facts = found(frame->key,expr);
    if (facts->lowered || facts->narrowed) return NULL; /* it runs as something else, or reads a payload */
    if (facts->resolvedDeclaration && facts->resolvedDeclaration->kind == RangeNodeDerived) return NULL; /* computed, not held */
    if (expr->kind == RangeNodeName) {
        RangeValue *bound = evalNamed(frame,facts->resolvedDeclaration);
        if (bound) return bound;
        size_t member = evalMember(frame->self,facts->resolvedDeclaration);
        if (member == SIZE_MAX) return NULL;
        evalOwn(eval,frame->self);
        return &frame->self->values[member];
    }
    if (expr->kind != RangeNodeMemberAccess) return NULL;
    RangeValue *owner = evalPlace(eval,frame,expr->a);
    size_t member = owner ? evalMember(owner,facts->resolvedDeclaration) : SIZE_MAX;
    if (member == SIZE_MAX) return NULL;
    evalOwn(eval,owner);
    return &owner->values[member];
}

int callForm(const RangeNode *target)
{
    if (!target) return CallOther;
    if (target->kind == RangeNodeEnumCase) return CallCase;
    if (target->kind == RangeNodeConstruct || target->kind == RangeNodeEnum || target->kind == RangeNodeTypeParameter) return CallConstruct;
    if (target->kind == RangeNodeParameter || rangeNodeDeclaresValue(target->kind)) return CallClosure;
    return target->kind == RangeNodeFunction ? CallFunction : CallOther;
}

/* Whether `function`, called on `self`, changes it. */
static int evalChanges(Eval *eval, RangeNode *function, RangeNode *key, RangeValue *self)
{
    if (!key) key = eval->outside ? keyOf(function->owner,self->type) : typeOnDemand(eval->typer,function,self->type);
    if (eval->outside && !(found(key,function)->found & RangeFlagTyped)) return 0; /* left to run */
    int early = eval->typer->early;
    eval->typer->early = !eval->outside;
    int changes = changesReceiver(eval->typer,function,key);
    eval->typer->early = early;
    return changes;
}

/* A call, on the receiver it is called on or, for a sibling, the running
 * method's. A method that only reads its receiver has it as it is before the
 * arguments are worked out; one that changes it, as they leave it, and what
 * it makes of it goes back to its place. On a value known only at macro time,
 * the function its type declares with the call's name and labels. */
static int evalCall(Eval *eval, EvalFrame *frame, RangeNode *call, RangeValue *out)
{
    RangeFacts *facts = found(frame->key,call->a);
    RangeNode *callee = call->a, *target = facts->resolvedDeclaration, *type = found(frame->key,call)->type;
    int form = callForm(target);
    if (form == CallCase) return evalCase(eval,frame,type,target,call->items,call->itemCount,out);
    if (form == CallConstruct) return evalConstruct(eval,frame,type,call->items,call->itemCount,call,out);
    RangeValue receiver = {0}, *self = NULL, *place = NULL, *arguments = evalValues(eval,call->itemCount);
    int status;
    if (callee->kind == RangeNodeMemberAccess) {
        // `Folder.home()` runs with a type and no value of it.
        if (found(frame->key,callee->a)->found & RangeFlagTypeName) receiver.type = found(frame->key,callee->a)->type;
        else if ((status = evalExpression(eval,frame,callee->a,&receiver))) return status;
        self = &receiver;
    } else if (form == CallFunction && target->typeName && frame->self) {
        receiver = *frame->self;
        self = &receiver;
    }
    // Folding, a sibling of a method native code compiles, or a closure it
    // holds, runs with values known only then.
    if (evalRooted(eval,frame) && ((form == CallFunction && target->typeName && !self) || (form == CallClosure && !evalNamed(frame,target))))
        return EvalUnknown;
    for (size_t i = 0; i < call->itemCount; ++i)
        if ((status = evalExpression(eval,frame,call->items[i]->a,&arguments[i]))) return status;
    if (form == CallClosure) {
        RangeValue *closure = evalNamed(frame,target);
        if (!closure || closure->kind != ValueClosure) return evalFail(eval,call,"no closure is bound to '%s' here",callee->name);
        return evalCallClosure(eval,closure,arguments,call,out);
    }
    if (!target && callee->kind == RangeNodeMemberAccess) {
        char type[160]; describeType(type,sizeof(type),self->type);
        target = self->type && self->type->kind == RangeNodeSpecialization
            ? calledFunction(eval->typer,NULL,NULL,self->type->resolvedDeclaration,self->type,NULL,callee->name,call,NULL) : NULL;
        if (!target) return evalFail(eval,call,"%s has no function '%s'",type,callee->name);
        if (genericTemplate(target))
            return evalFail(eval,call,"'%s' of %s is generic; calling it on a value known only at macro time is not implemented",target->name,type);
    }
    if (!target || target->kind != RangeNodeFunction) return evalStop(eval);
    int changes = self && evalChanges(eval,target,facts->specialization,self);
    if (changes) place = callee->kind == RangeNodeMemberAccess ? evalPlace(eval,frame,callee->a) : frame->self;
    if (place) receiver = *place;
    status = evalInvoke(eval,target,facts->specialization,self,arguments,call,call,out);
    if (status || !place) return status;
    // A closure given may have changed what holds the place: it is found again.
    if (callee->kind == RangeNodeMemberAccess) place = evalPlace(eval,frame,callee->a);
    if (place) *place = receiver;
    return EvalNormal;
}

/* ---- operators ---- */

/* `=` on two values: a type with an equality function calls it; any other
 * value compares structurally, a declaration by identity. A literal takes
 * the other operand's type first. */
static int evalEquals(Eval *eval, RangeValue left, RangeValue right, RangeNode *at, int *equal)
{
    int status = EvalNormal;
    *equal = 0;
    if (left.kind == ValueLiteral && right.kind != ValueLiteral) status = evalAdopt(eval,&left,right.type,at);
    else if (right.kind == ValueLiteral && left.kind != ValueLiteral) status = evalAdopt(eval,&right,left.type,at);
    if (status || left.kind != right.kind) return status;
    RangeNode *function = left.kind == ValueCase || left.kind == ValueInstance ? equalityFunction(left.type) : NULL;
    if (function) {
        RangeValue result;
        status = evalInvoke(eval,function,NULL,&left,&right,NULL,at,&result);
        *equal = !status && evalTruth(result);
        return status;
    }
    switch (left.kind) {
    case ValueNone: *equal = 1; return EvalNormal;
    case ValueLiteral:
        if (left.node->kind == RangeNodeFloat && right.node->kind == RangeNodeFloat) {
            *equal = strtod(left.node->name,NULL) == strtod(right.node->name,NULL);
            return EvalNormal;
        }
        *equal = left.node->kind == right.node->kind && left.integer == right.integer && left.length == right.length
            && (!left.length || !memcmp(left.text,right.text,left.length));
        return EvalNormal;
    case ValueScalar:
        // A float compares by value: -0.0 and 0.0 are equal.
        if (left.type && floatDeclaration(left.type->resolvedDeclaration)) {
            int bits = 64, isSigned;
            (void)scalarShape(eval->typer,left.type,&bits,&isSigned);
            *equal = floatValue(left.integer,bits) == floatValue(right.integer,bits);
        } else *equal = left.integer == right.integer;
        return EvalNormal;
    case ValueText: *equal = left.length == right.length && (!left.length || !memcmp(left.text,right.text,left.length)); return EvalNormal;
    case ValueDeclaration: *equal = left.node == right.node; return EvalNormal;
    case ValueClosure: return evalFail(eval,at,"closures are not compared");
    case ValueCase: if (left.node != right.node) return EvalNormal; break;
    default: if (left.count != right.count) return EvalNormal; break;
    }
    *equal = 1;
    for (size_t i = 0; *equal && !status && i < left.count && i < right.count; ++i)
        status = evalEquals(eval,left.values[i],right.values[i],at,equal);
    return status;
}

int operatorForm(const RangeNode *expr, const RangeNode *function, int bytes)
{
    int binary = expr->kind == RangeNodeBinary;
    if (binary && shortCircuit(function)) return OperatorShortCircuit;
    if (binary && (same(expr->name,"=") || same(expr->name,"!="))) return OperatorEquality;
    return binary && same(expr->name,"+") && bytes ? OperatorJoin : OperatorScalar;
}

/* Evaluation and interval endpoints round at the same operation boundary.
 * Callers validate the operator and exclude zero divisors first. */
double floatArithmetic(char op, double left, double right, int bits)
{
    double result = op == '+' ? left + right : op == '-' ? left - right : op == '*' ? left * right : left / right;
    return bits == 32 ? (float)result : result;
}

/* A float operator's C primitive, trapping where native code traps. */
static int evalFloatPrimitive(Eval *eval, RangeNode *expr, RangeValue left, RangeValue right, int bits, const char *name, RangeValue *out)
{
    const char *op = expr->name;
    double a = floatValue(left.integer,bits), b = expr->kind == RangeNodeBinary ? floatValue(right.integer,bits) : 0, result;
    if (expr->kind == RangeNodeUnary) result = -a;
    else if (same(op,"<") || same(op,"<=") || same(op,">") || same(op,">=")) {
        *out = evalBool(eval,same(op,"<") ? a < b : same(op,"<=") ? a <= b : same(op,">") ? a > b : a >= b);
        return EvalNormal;
    } else if (same(op,"+") || same(op,"-") || same(op,"*") || same(op,"/")) {
        if (*op == '/' && b == 0) return evalTrap(eval,expr,"division by zero in '/'");
        result = floatArithmetic(*op,a,b,bits);
    } else return evalFail(eval,expr,"no C primitive implements builtin operator '%s' on %s",op,name);
    if (isnan(result)) return evalTrap(eval,expr,"result of '%s' is not a number in %s",op,name);
    *out = (RangeValue){.kind=ValueScalar,.type=left.type,.integer=floatBits(result,bits)};
    return EvalNormal;
}

/* A builtin operator's C primitive, by its operand's layout: scalar
 * arithmetic and comparison, trapping where native code traps, Bool's `!`,
 * and the join of two bytes values. */
static int evalPrimitive(Eval *eval, RangeNode *expr, RangeValue left, RangeValue right, RangeValue *out)
{
    const char *op = expr->name;
    char name[160]; describeType(name,sizeof(name),left.type);
    int bits, isSigned;
    if (same(op,"!") && left.kind == ValueCase) { *out = evalBool(eval,!evalTruth(left)); return EvalNormal; }
    if (operatorForm(expr,NULL,left.kind == ValueText) == OperatorJoin && right.kind == ValueText) {
        char *joined = rangeArenaAllocate(eval->vm->arena,left.length + right.length + 1);
        memcpy(joined,left.text,left.length);
        memcpy(joined + left.length,right.text,right.length);
        joined[left.length + right.length] = '\0';
        *out = (RangeValue){.kind=ValueText,.type=left.type,.text=joined,.length=left.length + right.length};
        return EvalNormal;
    }
    if (left.kind != ValueScalar || !scalarShape(eval->typer,left.type,&bits,&isSigned))
        return evalFail(eval,expr,"no C primitive implements builtin operator '%s' on %s",op,name);
    if (floatDeclaration(left.type->resolvedDeclaration)) return evalFloatPrimitive(eval,expr,left,right,bits,name,out);
    __int128 a = scalarValue(left,isSigned), b = scalarValue(right,isSigned), result = 0;
    if (expr->kind == RangeNodeUnary) result = -a;
    else if (same(op,"<") || same(op,"<=") || same(op,">") || same(op,">=")) {
        *out = evalBool(eval,same(op,"<") ? a < b : same(op,"<=") ? a <= b : same(op,">") ? a > b : a >= b);
        return EvalNormal;
    } else if (same(op,"+")) result = a + b;
    else if (same(op,"-")) result = a - b;
    else if (same(op,"*")) { if (__builtin_mul_overflow(a,b,&result)) return evalTrap(eval,expr,"result of '*' does not fit %s",name); }
    else if (same(op,"/") || same(op,"%")) {
        if (!b) return evalTrap(eval,expr,"division by zero in '%s'",op);
        result = same(op,"/") ? a / b : a % b;
    } else return evalFail(eval,expr,"no C primitive implements builtin operator '%s' on %s",op,name);
    if (!scalarFits(result,bits,isSigned)) return evalTrap(eval,expr,"result of '%s' does not fit %s",op,name);
    *out = (RangeValue){.kind=ValueScalar,.type=left.type,.integer=(long long)result};
    return EvalNormal;
}

/* `a op b` and `op a`: the function typing chose for the operator, or, on a
 * value known only at macro time, the one its type declares. A function with
 * a body is called; a builtin one is its C primitive. `&` and `|` evaluate
 * their right operand only when the left does not decide; `=` and `!=`
 * compare, as every type can. */
static int evalOperator(Eval *eval, EvalFrame *frame, RangeNode *expr, RangeValue *out)
{
    const char *op = expr->name;
    int binary = expr->kind == RangeNodeBinary, status;
    // `-128` is one literal.
    if (!binary && same(op,"-") && expr->a && expr->a->kind == RangeNodeInteger) {
        *out = (RangeValue){.kind=ValueLiteral,.node=expr->a,.integer=-expr->a->integer};
        return evalAdopt(eval,out,found(frame->key,expr)->type,expr);
    }
    RangeNode *resolved = found(frame->key,expr)->resolvedDeclaration;
    RangeNode *function = resolved && resolved->kind == RangeNodeFunction ? resolved : NULL;
    int logic = binary && (same(op,"&") || same(op,"|"));
    RangeValue left, right = {0};
    if ((status = evalExpression(eval,frame,expr->a,&left))) return status;
    if (resolved && resolved->kind == RangeNodeConstruct && (same(op,"=") || same(op,"!="))) {
        if (left.kind != ValueDeclaration) return evalFail(eval,expr,"a declaration kind test needs a declaration");
        RangeNode *node = left.node->kind == RangeNodeSpecialization ? left.node->resolvedDeclaration : left.node;
        *out = evalBool(eval,(grammarDeclaration(eval->vm,node) == resolved) == same(op,"="));
        return EvalNormal;
    }
    if (binary && !logic && (status = evalExpression(eval,frame,expr->b,&right))) return status;
    if (operatorForm(expr,function,left.kind == ValueText) == OperatorEquality) {
        int equal;
        status = evalEquals(eval,left,right,expr,&equal);
        *out = evalBool(eval,equal == same(op,"="));
        return status;
    }
    if (!function) {
        // Known only now: a literal takes the other operand's type, or its family's.
        if (left.kind == ValueLiteral)
            status = evalAdopt(eval,&left,right.kind != ValueLiteral && right.type ? right.type : literalType(eval->typer,left.node),expr);
        if (!status && right.kind == ValueLiteral) status = evalAdopt(eval,&right,left.type,expr);
        if (status) return status;
        function = operatorMeant(eval->typer,NULL,left.type,op,binary,NULL,binary ? right.type : NULL,NULL,NULL);
        char name[160]; describeType(name,sizeof(name),left.type);
        if (!function) return evalFail(eval,expr,"'%s' is not declared on %s",op,name);
    }
    if (operatorForm(expr,function,0) == OperatorShortCircuit) {
        if (evalTruth(left) == same(op,"|")) { *out = evalBool(eval,evalTruth(left)); return EvalNormal; }
        if ((status = evalExpression(eval,frame,expr->b,&right))) return status;
        *out = evalBool(eval,evalTruth(right));
        return EvalNormal;
    }
    if (logic && (status = evalExpression(eval,frame,expr->b,&right))) return status;
    if (function->flags & RangeFlagBuiltin) return evalPrimitive(eval,expr,left,right,out);
    return evalInvoke(eval,function,NULL,&left,&right,NULL,expr,out);
}

/* ---- expressions ---- */

/* A derived value, computed from its expression on every read. A member's
 * is computed on the instance it is read on, `self`, under that instance's
 * key; read through the running method's receiver while folding, it is
 * known only at run. A local's is computed in the frame that reads it,
 * which continues the one it was declared in. */
static int evalDerived(Eval *eval, EvalFrame *frame, RangeValue *self, RangeNode *derived, RangeNode *at, RangeValue *out)
{
    if (derived->owner && !(self && self->kind == ValueText && bytesType(self->type)) && evalMember(self,derived) == SIZE_MAX)
        return evalRooted(eval,frame) ? EvalUnknown : evalFail(eval,at,"the value of '%s' is not known at macro time",derived->name);
    int status = evalDeeper(eval,at);
    if (status) return status;
    EvalFrame member = {.self=self,.key=derived->owner ? keyOf(derived->owner,self->type) : NULL};
    status = evalDeclared(eval,derived->owner ? &member : frame,derived,out);
    --eval->depth;
    return status;
}

/* A value generic: the constant of the specialization the running body was
 * typed in, or of one it is typed within, its receiver's. */
static RangeNode *evalGeneric(EvalFrame *frame, RangeNode *declaration)
{
    if (declaration->kind != RangeNodeLet) return NULL;
    RangeNode **slot = genericSlot(frame->key,declaration);
    return slot ? *slot : NULL;
}

/* A name: a value of the frame, the receiver, a member of it, a value
 * generic, or a construct or enum, which is the declaration. */
static int evalName(Eval *eval, EvalFrame *frame, RangeNode *expr, RangeValue *out)
{
    RangeNode *declaration = found(frame->key,expr)->resolvedDeclaration;
    if (declaration && declaration->kind == RangeNodeDerived) return evalDerived(eval,frame,frame->self,declaration,expr,out);
    RangeValue *bound = evalNamed(frame,declaration);
    if (bound) { *out = *bound; return EvalNormal; }
    if (declaration && frame->self && frame->function && declaration == frame->function->receiver) { *out = *frame->self; return EvalNormal; }
    if (frame->self && frame->self->kind == ValueText && bytesType(frame->self->type) && declaration
        && declaration->kind == RangeNodeLet && nativeMemberIndex(frame->self->type->resolvedDeclaration,declaration) != SIZE_MAX
        && found(frame->key,expr)->type == frame->self->type) {
        *out = *frame->self;
        return EvalNormal;
    }
    size_t member = evalMember(frame->self,declaration);
    if (member != SIZE_MAX) { *out = frame->self->values[member]; return EvalNormal; }
    RangeNode *constant = declaration ? evalGeneric(frame,declaration) : NULL;
    if (constant) {
        EvalFrame none = {0};
        int status = evalExpression(eval,&none,constant,out);
        // The 9 of a Grid<width: 9> written in a generic body has its type there only: the name's use has it too.
        RangeNode *type = found(frame->key,declaration)->type;
        return status ? status : evalAdopt(eval,out,type ? type : found(frame->key,expr)->type,expr);
    }
    if (declaration && declaration->kind == RangeNodeTypeParameter && !expr->generics) {
        *out = (RangeValue){.kind=ValueDeclaration,.node=declaration}; /* a type parameter is its declaration */
        return EvalNormal;
    }
    if (declaration && (declaration->kind == RangeNodeConstruct || declaration->kind == RangeNodeEnum)) {
        // Written with generic arguments, the specialization typing selected,
        // or none, when typing reported why; one holding only defaults is
        // the declaration.
        RangeNode *specialization = found(frame->key,expr)->specialization;
        if (expr->generics && !specialization) return evalStop(eval);
        *out = (RangeValue){.kind=ValueDeclaration,
            .node=specialization && !bareSpecialization(specialization) ? specialization : declaration};
        return EvalNormal;
    }
    if (evalRooted(eval,frame)) return nativeKnownName(eval->outside,declaration,out); /* a name native code holds */
    return evalFail(eval,expr,"the value of '%s' is not known at macro time",expr->name);
}

/* `a.name`: a case named through its enum, a member of an instance, a reflection field of a declaration, the byte count
 * of text, or, on a value known only at macro time, whether it holds a case. */
static int evalMemberAccess(Eval *eval, EvalFrame *frame, RangeNode *expr, RangeValue *out)
{
    RangeNode *member = found(frame->key,expr)->resolvedDeclaration;
    if (member && member->kind == RangeNodeEnumCase) {
        *out = (RangeValue){.kind=ValueCase,.type=found(frame->key,expr)->type,.node=member};
        return EvalNormal;
    }
    if (member && member->kind == RangeNodeEnum) return evalNames(eval,frame,expr,out);
    RangeValue receiver;
    int status = evalExpression(eval,frame,expr->a,&receiver);
    if (status) return status;
    RangeNode *declaration = receiver.type && receiver.type->kind == RangeNodeSpecialization ? receiver.type->resolvedDeclaration : NULL;
    switch (receiver.kind) {
    case ValueDeclaration:
        // A specialization's fields are its declaration's, as written.
        return evalField(eval,receiver.node->kind == RangeNodeSpecialization ? receiver.node->resolvedDeclaration : receiver.node,
                         expr->name,expr,out);
    case ValueInstance: {
        RangeNode *named = member ? member : declaration ? findMember(declaration,expr->name) : NULL;
        if (named && named->kind == RangeNodeDerived) {
            RangeValue *self = evalValues(eval,1);
            *self = receiver;
            return evalDerived(eval,frame,self,named,expr,out);
        }
        size_t index = evalMember(&receiver,named);
        if (index == SIZE_MAX) break;
        *out = receiver.values[index];
        return EvalNormal;
    }
    case ValueText:
        if (member && member->kind == RangeNodeDerived)
            return evalDerived(eval,frame,&receiver,member,expr,out);
        if (member && member->kind == RangeNodeLet && found(frame->key,expr)->type == receiver.type) {
            *out = receiver;
            return EvalNormal;
        }
        if (!declaration || !isBuiltin(findMember(declaration,expr->name),BuiltinCount)) break;
        *out = (RangeValue){.kind=ValueScalar,.integer=(long long)receiver.length,
            .type=memberType(eval->typer,declaration,findMember(declaration,expr->name),receiver.type)};
        return EvalNormal;
    default: break;
    }
    char type[160]; describeType(type,sizeof(type),receiver.type);
    if (receiver.kind == ValueCase && enumCase(declaration,expr->name))
        return evalFail(eval,expr,"%s has no member '%s'; '%s' is a case, tested with =",type,expr->name,expr->name);
    return evalFail(eval,expr,"%s has no member '%s'",type,expr->name);
}

/* Whether `pattern` matches `value`; what it binds joins the frame. A name
 * bound on the right of `|` is the left side's. */
static int evalMatch(Eval *eval, EvalFrame *frame, RangeNode *pattern, RangeValue value, int *matched)
{
    int status = evalStep(eval,pattern);
    *matched = 1;
    if (status) return status;
    switch (pattern->integer) {
    case RangePatternAny: return EvalNormal;
    case RangePatternBind:
        // Folding, a name a condition binds for the code native code emits around it is bound at run.
        if (eval->outside && frame == eval->root) return EvalUnknown;
        evalBind(eval,frame,found(frame->key,pattern->a)->resolvedDeclaration ? found(frame->key,pattern->a)->resolvedDeclaration : pattern->a,value);
        return EvalNormal;
    case RangePatternCase: {
        RangeNode *declaration = value.kind == ValueCase && value.type ? value.type->resolvedDeclaration : NULL;
        RangeNode *entry = found(frame->key,pattern)->resolvedDeclaration ? found(frame->key,pattern)->resolvedDeclaration : enumCase(declaration,pattern->name);
        if (value.kind != ValueCase) return evalFail(eval,pattern,"'.%s' matches an enum case; this value is not one",pattern->name);
        if (!entry) { char type[160]; describeType(type,sizeof(type),value.type); return evalFail(eval,pattern,"%s has no case '%s'",type,pattern->name); }
        *matched = value.node == entry;
        for (size_t i = 0; *matched && !status && (pattern->flags & RangeFlagApplication) && i < pattern->itemCount && i < value.count; ++i)
            status = evalMatch(eval,frame,pattern->items[i]->a,value.values[i],matched);
        return status;
    }
    default: return evalFail(eval,pattern,"this pattern form is not run at macro time");
    }
}

/* The arm a switch runs, in both walkers: its first whose rows match, a
 * row's patterns matching the subjects and its condition holding; *chosen
 * is its index, or the arm count when none does. The arm runs in `arm`, a
 * frame inside `frame` that holds what its row binds. */
int evalChoose(Eval *eval, EvalFrame *frame, RangeNode *node, EvalFrame *arm, size_t *chosen)
{
    size_t width = node->c ? node->c->itemCount : 1;
    RangeValue *subjects = evalValues(eval,width);
    RangeNode **vector = rangeArenaAllocate(eval->vm->arena,(width ? width : 1) * sizeof(*vector));
    int status;
    *arm = (EvalFrame){.parent=frame,.self=frame->self,.function=frame->function,.output=frame->output,.key=frame->key};
    for (size_t k = 0; k < width; ++k)
        if ((status = evalExpression(eval,frame,node->c ? node->c->items[k] : node->a,&subjects[k]))) return status;
    for (*chosen = 0; *chosen < node->itemCount; ++*chosen) {
        RangeNode *entry = node->items[*chosen];
        int matched = (entry->flags & RangeFlagLiteral) != 0;
        for (size_t j = 0; !matched && j < entry->itemCount; ++j) {
            RangeNode *row = entry->items[j];
            patternRow(row,vector,width);
            matched = 1;
            for (size_t k = 0; matched && k < width; ++k)
                if (vector[k] && (status = evalMatch(eval,arm,vector[k],subjects[k],&matched))) return status;
            if (matched && row->b) {
                RangeValue condition;
                if ((status = evalExpression(eval,arm,row->b,&condition))) return status;
                matched = evalTruth(condition);
            }
        }
        if (matched) break;
    }
    return EvalNormal;
}

/* A switch expression is the value its arm yields; an arm that is a block
 * runs as a statement. */
static int evalSwitch(Eval *eval, EvalFrame *frame, RangeNode *node, RangeValue *out)
{
    EvalFrame arm;
    size_t chosen;
    int status = evalChoose(eval,frame,node,&arm,&chosen);
    *out = (RangeValue){0};
    if (status || chosen == node->itemCount) return status;
    RangeNode *entry = node->items[chosen];
    if (!entry->a) return evalStatement(eval,&arm,entry->b);
    status = evalExpression(eval,&arm,entry->a,out);
    return status ? status : evalAdopt(eval,out,found(frame->key,node)->type,entry->a);
}

/* A block that gives a value, its a, once its lines have run in a frame of
 * their own: what typing lowers a list of values to. */
static int evalGiven(Eval *eval, EvalFrame *frame, RangeNode *block, RangeValue *out)
{
    EvalFrame own = {.parent=frame,.self=frame->self,.function=frame->function,.output=frame->output,.key=frame->key};
    int status = evalStatement(eval,&own,block);
    return status ? status : evalExpression(eval,&own,block->a,out);
}

/* A literal: the value of the type typing gave it, or a literal of no type. */
static int evalLiteral(Eval *eval, EvalFrame *frame, RangeNode *expr, RangeValue *out)
{
    *out = (RangeValue){.kind=ValueLiteral,.node=expr,.integer=expr->integer};
    if (expr->kind == RangeNodeString) {
        int status = evalText(eval,frame,expr,&out->text,&out->length);
        if (status) return status;
        // Interpolated text is computed: no literal writes it as it is.
        if (expr->itemCount != 1 || !(expr->items[0]->flags & RangeFlagLiteral))
            *out = (RangeValue){.kind=ValueText,.type=found(frame->key,expr)->type,.text=out->text,.length=out->length};
    }
    return evalAdopt(eval,out,found(frame->key,expr)->type,expr);
}

/* An expression as written: what its own kind computes. */
int evalPlain(Eval *eval, EvalFrame *frame, RangeNode *expr, RangeValue *out)
{
    int status = evalStep(eval,expr);
    if (status) return status;
    switch (expr->kind) {
    case RangeNodeInteger: case RangeNodeFloat: case RangeNodeString: return evalLiteral(eval,frame,expr,out);
    case RangeNodeName: return evalName(eval,frame,expr,out);
    case RangeNodeEnvironment:
        // A splice of a macro local, or #target: the application's target.
        if (found(frame->key,expr)->resolvedDeclaration) return evalName(eval,frame,expr,out);
        if (!eval->application) return evalFail(eval,expr,"'#%s' is read outside a macro application",expr->name);
        if (eval->outside) return EvalUnknown; /* declarations are values of macros only */
        *out = (RangeValue){.kind=ValueDeclaration,.node=eval->application->target,.type=found(frame->key,expr)->type};
        return EvalNormal;
    case RangeNodeCase: {
        RangeFacts *facts = found(frame->key,expr);
        if (facts->resolvedDeclaration) {
            *out = (RangeValue){.kind=ValueCase,.type=facts->type,.node=facts->resolvedDeclaration};
            return EvalNormal;
        }
        // A generic's value is read where nothing types it: a literal names its own enum.
        RangeNode *entry = literalWord(expr) ? enumCase(expr->resolvedType,expr->name) : NULL;
        if (!entry) return evalStop(eval);
        *out = (RangeValue){.kind=ValueCase,.type=literalType(eval->typer,expr),.node=entry};
        return EvalNormal;
    }
    case RangeNodeMemberAccess: return evalMemberAccess(eval,frame,expr,out);
    case RangeNodeCall: return evalCall(eval,frame,expr,out);
    case RangeNodeCaseTest: {
        RangeValue subject;
        int matched;
        if ((status = evalExpression(eval,frame,expr->a,&subject)) || (status = evalMatch(eval,frame,expr->b,subject,&matched))) return status;
        *out = evalBool(eval,matched);
        return EvalNormal;
    }
    case RangeNodeClosure:
        *out = (RangeValue){.kind=ValueClosure,.node=expr,.frame=frame};
        return EvalNormal;
    case RangeNodeSwitch: return evalSwitch(eval,frame,expr,out);
    case RangeNodeBlock: return evalGiven(eval,frame,expr,out);
    case RangeNodeUnary: case RangeNodeBinary: return evalOperator(eval,frame,expr,out);
    case RangeNodeBindingArgument:
        // A binding reads and writes a cell at run: folding, it is never known.
        return eval->outside ? EvalUnknown : evalFail(eval,expr,"passing a state to a binding is not run at macro time");
    case RangeNodeEmission:
        // A shape-only block landed before the body ran; a law run emits nothing.
        if ((eval->application && eval->application->specialization) || (expr->found & RangeFlagShape)) return EvalNormal;
        return eval->application ? evalEmit(eval,frame,expr) : EvalUnknown;
    default: return evalFail(eval,expr,"%s expressions are not run at macro time",rangeNodeKindName(expr->kind));
    }
}

/* A value of `actual` where typing promoted it to `type`: the case holding
 * it, the optional's present case even when it is itself an optional, or a
 * macro's case for its type. */
static int evalPromote(Eval *eval, RangeValue *value, RangeNode *type, RangeNode *actual, RangeNode *at)
{
    RangeNode *present = wrappingCase(eval->typer,type,actual);
    if (!present) return evalFail(eval,at,"this value has no case of the type it is promoted to");
    RangeNode *wrapped = memberTypeIn(eval->typer,type,present->items[0]);
    RangeValue *payload = evalValues(eval,1);
    *payload = *value;
    int status = evalAdopt(eval,payload,wrapped,at);
    *value = (RangeValue){.kind=ValueCase,.type=type,.node=present,.values=payload,.count=1};
    return status;
}

/* An expression's value: what typing lowered it to, if anything, runs in
 * its place; a narrowed read is the payload of the present case it goes
 * through; a promoted value is the present case holding it. */
int evalExpression(Eval *eval, EvalFrame *frame, RangeNode *expr, RangeValue *out)
{
    *out = (RangeValue){0};
    if (!expr) return EvalNormal;
    RangeFacts *facts = found(frame->key,expr);
    int status = evalPlain(eval,frame,facts->lowered ? facts->lowered : expr,out);
    if (!status && facts->narrowed && (out->kind != ValueCase || out->node != facts->narrowed || out->count != 1))
        status = evalFail(eval,expr,"this narrowed value holds no payload");
    else if (!status && facts->narrowed) *out = out->values[0];
    if (!status && facts->promoted) status = evalPromote(eval,out,facts->promoted,facts->type,expr);
    if (eval->outside && frame == eval->root) nativeRemember(eval->outside,expr,status,out);
    return status;
}

/* ---- statements ---- */

/* A local's value: `let p: Point(x: 1)` constructs; `let r: step(x: 1)`
 * calls; a bare name that resolved to a value copies it. */
int evalDeclared(Eval *eval, EvalFrame *frame, RangeNode *node, RangeValue *value)
{
    RangeNode *initial = declarationValue(frame->key,node), *type = found(frame->key,node)->type;
    int status = initial == node ? evalConstruct(eval,frame,type,node->items,node->itemCount,node,value)
                                 : evalExpression(eval,frame,initial,value);
    return status ? status : evalAdopt(eval,value,type,node);
}

static int evalStatement(Eval *eval, EvalFrame *frame, RangeNode *node)
{
    if (!node) return EvalNormal;
    int status = evalStep(eval,node);
    if (status) return status;
    RangeValue value = {0};
    switch (node->kind) {
    case RangeNodeBlock:
        for (size_t i = 0; i < node->itemCount; ++i) if ((status = evalStatement(eval,frame,node->items[i]))) return status;
        return EvalNormal;
    case RangeNodeLet: case RangeNodeState:
        // A filled let the call replaced is bound already; its value is not computed.
        if (filledLet(frame->function,node)) for (EvalBinding *binding = frame->bindings; binding; binding = binding->next)
            if (binding->declaration == node) return EvalNormal;
        if (!(status = evalDeclared(eval,frame,node,&value))) evalBind(eval,frame,node,value);
        return status;
    case RangeNodeDerived: return EvalNormal; /* computed where it is read */
    case RangeNodeAssign: {
        RangeFacts *assigned = found(frame->key,node->a);
        RangeNode *target = assigned->type ? assigned->type
            : assigned->resolvedDeclaration ? found(frame->key,assigned->resolvedDeclaration)->type : NULL;
        if ((status = evalExpression(eval,frame,node->b,&value)) || (status = evalAdopt(eval,&value,target,node->b))) return status;
        RangeValue *place = evalPlace(eval,frame,node->a);
        if (!place) return evalStop(eval);
        *place = value;
        return EvalNormal;
    }
    case RangeNodeWhile:
        // A while without a condition ends only at break.
        for (;;) {
            if (node->a) {
                if ((status = evalExpression(eval,frame,node->a,&value))) return status;
                if (!evalTruth(value)) return EvalNormal;
            }
            status = evalStatement(eval,frame,node->b);
            if (status == EvalBreak) return EvalNormal;
            if (status && status != EvalContinue) return status;
        }
    case RangeNodeFor: return evalStatement(eval,frame,node->a); /* the loop it is written as */
    case RangeNodeBreak: return EvalBreak;
    case RangeNodeContinue: return EvalContinue;
    case RangeNodeReturn:
        if (node->a && ((status = evalExpression(eval,frame,node->a,&value)) || (status = evalAdopt(eval,&value,frame->output,node->a)))) return status;
        eval->returned = value;
        return EvalReturn;
    case RangeNodeSwitch: return evalSwitch(eval,frame,node,&value);
    case RangeNodeExpressionStatement: return evalExpression(eval,frame,node->a,&value);
    default: return evalFail(eval,node,"%s statements are not run at macro time",rangeNodeKindName(node->kind));
    }
}

/* An argument whose value evaluation could not compute: reported where the
 * argument is written, naming its parameter. A trap is known, so the error
 * states it, with the trap's place as a note when it is elsewhere; any other
 * value is not known at macro time, with the evaluator's reason as a note
 * unless the argument is the very name the reason is about. Its application
 * computes no values, so every later run stops. */
static int evalUnknownArgument(Eval *eval, RangeMacroApplication *declared, size_t index, const Eval *lexical)
{
    RangeNode *macro = declared->declaration, *labeled = declared->attribute->items[index], *argument = labeled->a;
    char text[768];
    int noted;
    if (lexical->trapped) {
        snprintf(text,sizeof(text),"the argument '%s' of @%s traps at macro time: %s",macro->items[index]->name,macro->name,lexical->message);
        noted = lexical->at && lexical->at != argument;
    } else {
        snprintf(text,sizeof(text),"the argument '%s' of @%s is not known at macro time",macro->items[index]->name,macro->name);
        noted = !(argument->kind == RangeNodeName && lexical->at == argument);
    }
    declared->argued = -1;
    if (!eval->vm->report) {
        int reasoned = noted && !lexical->trapped;
        return evalFail(eval,labeled,"%s%s%s",text,reasoned ? ": " : "",reasoned ? lexical->message : "");
    }
    sourceDiagnostic(eval->vm->report,labeled,0,"macro-validation","%s",text);
    if (noted) sourceDiagnostic(eval->vm->report,lexical->at ? lexical->at : argument,2,"macro-validation","%s",lexical->message);
    return evalStop(eval);
}

/* An application's parameters, bound in the macro's frame: its arguments'
 * values, computed once, where the application is written, at macro time,
 * and reused by every later run, law runs among them, since an argument
 * cannot see the target. */
static int evalArguments(Eval *eval, RangeMacroApplication *app, EvalFrame *frame)
{
    RangeNode *macro = app->declaration, *attribute = app->attribute;
    RangeMacroApplication *declared = attribute->macroApplication ? attribute->macroApplication : app;
    if (!declared->arguments) {
        if (!typeApplicationOnDemand(eval->typer,declared)) return evalStop(eval);
        Eval lexical = {.vm=eval->vm,.typer=eval->typer};
        EvalFrame none = {0};
        RangeValue *values = evalValues(eval,macro->itemCount);
        for (size_t i = 0; i < macro->itemCount; ++i) {
            RangeNode *argument = attribute->items[i]->a;
            int status = evalExpression(&lexical,&none,argument,&values[i]);
            if (status == EvalFailed && lexical.message) return evalUnknownArgument(eval,declared,i,&lexical);
            if (!status) status = evalAdopt(&lexical,&values[i],found(NULL,macro->items[i])->type,argument);
            if (status) {
                eval->message = lexical.message; eval->at = lexical.at; eval->trapped = lexical.trapped;
                return status;
            }
        }
        declared->arguments = values;
    }
    for (size_t i = 0; i < macro->itemCount; ++i) evalBind(eval,frame,macro->items[i],declared->arguments[i]);
    return EvalNormal;
}

/* Run an application against its target: its macro body, or with `shape`
 * only its shape-only #graph blocks. A failure is the application's (fail
 * reports it); returns 0 when the body stopped on a problem typing reported. */
int evalApplication(Resolver *vm, RangeMacroApplication *app, int shape)
{
    Eval eval = {.vm=vm,.typer=vm->typer,.application=app};
    EvalFrame frame = {0};
    RangeNode *body = app->declaration->a;
    int status = EvalNormal;
    if (shape) {
        for (size_t i = 0; !status && body && i < body->itemCount; ++i) {
            RangeNode *emission = body->items[i]->kind == RangeNodeExpressionStatement ? body->items[i]->a : NULL;
            if (emission && emission->kind == RangeNodeEmission && (emission->found & RangeFlagShape)) status = evalEmit(&eval,&frame,emission);
        }
    } else if (!typeMacroOnDemand(vm->typer,app)) return 0;
    else if (!(status = evalArguments(&eval,app,&frame))) status = evalStatement(&eval,&frame,body);
    if (status == EvalFailed && eval.message) fail(vm,eval.at,"%s",eval.message);
    return status != EvalFailed;
}
