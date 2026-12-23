/* Known values: what native code finds a value to be before run. */
#define _XOPEN_SOURCE 700
#include "compiler.h"
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- known values ------------------------------------------------------------
 * Native code runs what a body it compiles says on the values it knows, and
 * every function, closure, construction and operator that reaches, each the
 * declaration or the C primitive typing chose, as native code runs it. The
 * root frame is that body's, whose names native code holds, and a value is
 * known before run only when everything it reaches is. What is known only at
 * run, an effect, a trap, a limit, or typing that has not run leaves it
 * unknown, and native code compiles it as written. */

static int evalStatement(Eval *, EvalFrame *, RangeNode *);
static int evalInvoke(Eval *, RangeNode *, RangeNode *, RangeValue *, RangeValue *, RangeNode *, RangeValue *);
static int evalConstruct(Eval *, EvalFrame *, RangeNode *, RangeNode **, size_t, RangeValue *);

static int evalStep(Eval *eval)
{
    return ++eval->steps > 100000 ? EvalUnknown : EvalNormal;
}

static int evalDeeper(Eval *eval)
{
    return ++eval->depth > 64 ? EvalUnknown : EvalNormal;
}

/* Whether a frame is the body native code compiles, or one inside it. */
static int evalRooted(const Eval *eval, const EvalFrame *frame)
{
    for (; frame; frame = frame->parent) if (frame == eval->root) return 1;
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
static int evalAdopt(Eval *eval, RangeValue *value, RangeNode *type)
{
    if (!type || type->kind != RangeNodeSpecialization || value->kind == ValueNone || value->kind == ValueClosure) return EvalNormal;
    RangeNode *present = NULL, *wrapped = optionalWrapped(eval->typer,type,&present);
    // A macro's values hold a value of a type applying it in that type's case.
    if (!wrapped && macroUnion(type) && value->type && value->type->resolvedDeclaration != type->resolvedDeclaration
        && (present = wrappingCase(eval->typer,type,value->type))) wrapped = memberTypeIn(eval->typer,type,present->items[0]);
    if (wrapped && !(value->kind == ValueCase && value->type && value->type->resolvedDeclaration == type->resolvedDeclaration)) {
        RangeValue *payload = evalValues(eval,1);
        *payload = *value;
        int status = evalAdopt(eval,payload,wrapped);
        *value = (RangeValue){.kind=ValueCase,.type=type,.node=present,.values=payload,.count=1};
        return status;
    }
    if (value->kind != ValueLiteral) return EvalNormal;
    RangeNode *literal = value->node, *declaration = type->resolvedDeclaration;
    int bits, isSigned;
    if (literal->kind == RangeNodeString && bytesDeclaration(declaration)) {
        *value = (RangeValue){.kind=ValueText,.type=type,.node=literal,.text=value->text,.length=value->length};
        return EvalNormal;
    }
    if (literal->kind == RangeNodeFloat && floatDeclaration(declaration) && scalarShape(eval->typer,type,&bits,&isSigned)) {
        long long raw;
        if (!floatLiteralBits(literal->name,bits,&raw)) return EvalUnknown;
        *value = (RangeValue){.kind=ValueScalar,.type=type,.integer=raw};
        return EvalNormal;
    }
    if (literal->kind == RangeNodeInteger && !floatDeclaration(declaration) && scalarShape(eval->typer,type,&bits,&isSigned)) {
        if (!scalarFits(value->integer,bits,isSigned)) return EvalUnknown;
        *value = (RangeValue){.kind=ValueScalar,.type=type,.integer=value->integer};
        return EvalNormal;
    }
    return EvalUnknown;
}

/* ---- text ---- */

/* A value as a message writes it: integers in decimal, a float as floatText
 * does, a case without a payload by its name, text as its bytes, a declaration
 * by its name, a specialization as a type is described. */
int evalWrite(Eval *eval, RangeValue value, const char **text, size_t *length)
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
        if (value.count) return EvalUnknown;
        *text = value.node->name; *length = strlen(*text);
        return EvalNormal;
    default: return EvalUnknown;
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
        return status ? status : evalWrite(eval,value,text,length);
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
            if (!status) status = evalWrite(eval,value,&piece,&size);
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

/* `Direction.names`: the Array typing chose, with one case of the
 * declaration added per name, in written order. */
static int evalNames(Eval *eval, EvalFrame *frame, RangeNode *expr, RangeValue *out)
{
    RangeNode *type = found(frame->key,expr)->type, *declaration = found(frame->key,expr)->resolvedDeclaration;
    size_t insertions = 0;
    RangeNode *append = type && type->values ? insertionFunction(type->resolvedDeclaration,&insertions) : NULL;
    if (!append || insertions != 1) return EvalUnknown;
    EvalFrame none = {0};
    int status = evalConstruct(eval,&none,type,NULL,0,out);
    for (size_t i = 0; !status && i < declaration->itemCount; ++i) {
        if (declaration->items[i]->kind != RangeNodeEnumCase) continue;
        RangeValue ignored, one = {.kind=ValueCase,.type=type->values[0],.node=declaration->items[i]};
        status = evalInvoke(eval,append,NULL,out,&one,NULL,&ignored);
    }
    return status;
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

/* The integer builtins on a scalar's bits, as compiled code does them (see
 * nativeBits): nothing traps but a negative count. */
static int evalBits(Eval *eval, RangeBuiltin which, RangeValue *self, RangeValue *arguments, RangeValue *out)
{
    int bits, isSigned;
    if (!self || self->kind != ValueScalar || !scalarShape(eval->typer,self->type,&bits,&isSigned) || floatDeclaration(self->type->resolvedDeclaration))
        return EvalUnknown;
    unsigned long long mask = bits == 64 ? ~0ull : (1ull << bits) - 1, u = (unsigned long long)self->integer & mask, r = 0;
    long long n = which == BuiltinInverted ? 0 : arguments[0].integer;
    if (which == BuiltinAnd) r = u & (unsigned long long)n;
    else if (which == BuiltinOr) r = u | ((unsigned long long)n & mask);
    else if (which == BuiltinXor) r = u ^ ((unsigned long long)n & mask);
    else if (which == BuiltinInverted) r = ~u;
    else if (n < 0) return EvalUnknown;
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
static int evalBuiltin(Eval *eval, RangeNode *function, RangeValue *self, RangeValue *arguments, RangeValue *out)
{
    RangeBuiltin which = builtinOf(function);
    // Effects, startup arguments and volatile memory belong to the run.
    if (builtinTrait(function,BuiltinEffect) || which == BuiltinArgumentCount || which == BuiltinArgument ||
        which == BuiltinVolatileLoad || which == BuiltinVolatileStore) return EvalUnknown;
    // The GPU code's text is written once typing ends; Metal's own functions run only on the GPU.
    if (which == BuiltinMetalSource) {
        if (!eval->typer->metal) return EvalUnknown;
        *out = (RangeValue){.kind=ValueText,.type=found(NULL,function)->type,.text=eval->typer->metal,.length=eval->typer->metalLength};
        return EvalNormal;
    }
    if (appliesBuiltin(function,BuiltinMetal)) return EvalUnknown;
    if (which >= BuiltinAnd && which <= BuiltinRotatedRight) return evalBits(eval,which,self,arguments,out);
    if (which == BuiltinByteRegion || which == BuiltinByteStorage) {
        RangeValue source = arguments[0];
        int array = which == BuiltinByteStorage;
        long long start = array ? 0 : arguments[1].integer, end = arguments[array ? 1 : 2].integer;
        RangeValue *slots = NULL;
        if (array && source.kind == ValueInstance)
            for (size_t i = 0; i < source.count; ++i)
                if (source.values[i].kind == ValueSlots) { slots = &source.values[i]; break; }
        if (array ? !slots : source.kind != ValueText) return EvalUnknown;
        if (start < 0 || end < start || (size_t)end > (array ? slots->count : source.length))
            return EvalUnknown;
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
        if (arguments[0].integer < 0 || (size_t)arguments[0].integer >= self->length) return EvalUnknown;
        *out = (RangeValue){.kind=ValueScalar,.type=function->type,.integer=(unsigned char)self->text[arguments[0].integer]};
        return EvalNormal;
    }
    if (!self || self->kind != ValueInstance || (which != BuiltinResize && which != BuiltinRead && which != BuiltinWrite))
        return EvalUnknown;
    RangeNode *declaration = self->type->resolvedDeclaration;
    size_t many = SIZE_MAX, found = 0;
    for (size_t i = 0; i < self->count; ++i)
        if (rangeNodeDeclaresValue(declaration->items[i]->kind) && (declaration->items[i]->flags & RangeFlagMany)) { many = i; ++found; }
    if (found != 1) return EvalUnknown;
    evalOwn(eval,self);
    RangeValue *slots = &self->values[many];
    long long index = arguments[0].integer;
    if (which == BuiltinResize) {
        if (index < 0) return EvalUnknown;
        size_t kept = (size_t)index < slots->count ? (size_t)index : slots->count;
        eval->steps += (size_t)index - kept < 100000 ? (unsigned)((size_t)index - kept) : 100000;
        int status = evalStep(eval);
        if (status) return status;
        RangeValue *values = evalValues(eval,(size_t)index), zero = evalZero(eval,manyElement(eval->typer,self->type,declaration->items[many]),0);
        memcpy(values,slots->values,kept * sizeof(*values));
        for (size_t i = kept; i < (size_t)index; ++i) values[i] = zero;
        *slots = (RangeValue){.kind=ValueSlots,.values=values,.count=(size_t)index};
        return EvalNormal;
    }
    // As native code: the filled slots, and never more than there are.
    size_t filled = filledMember(declaration), count = slots->count;
    if (filled != SIZE_MAX && self->values[filled].kind != ValueScalar && self->values[filled].kind != ValueLiteral) return EvalUnknown;
    if (filled != SIZE_MAX && (unsigned long long)self->values[filled].integer < count) count = (size_t)self->values[filled].integer;
    if (index < 0 || (size_t)index >= count)
        return EvalUnknown;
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
static int evalInvoke(Eval *eval, RangeNode *function, RangeNode *key, RangeValue *self, RangeValue *arguments, RangeNode *call, RangeValue *out)
{
    *out = (RangeValue){0};
    int status;
    if (!key) key = keyOf(function->owner,self ? self->type : NULL);
    if (found(key,function)->found & RangeFlagInvalid) return EvalUnknown;
    EvalFrame frame = {.self=self,.function=function,.key=key};
    size_t count = call ? call->itemCount : function->itemCount;
    RangeNode **inputs = call ? rangeArenaAllocate(eval->vm->arena,(count ? count : 1) * sizeof(*inputs)) : function->items;
    if (call) callInputs(function,call,inputs);
    for (size_t i = 0; i < count; ++i)
        if (!inputs[i] || (status = evalAdopt(eval,&arguments[i],found(frame.key,inputs[i])->type))) return inputs[i] ? status : EvalUnknown;
    if (function->flags & RangeFlagBuiltin) return evalBuiltin(eval,function,self,arguments,out);
    if (!function->a) return EvalUnknown;
    // Folding, typing never runs: a body not typed yet is left to run.
    if (!(found(key,function)->found & RangeFlagTyped)) return EvalUnknown;
    if ((status = evalDeeper(eval))) return status;
    frame.output = found(frame.key,function)->type;
    for (size_t i = 0; i < count; ++i) evalBind(eval,&frame,inputs[i],arguments[i]);
    status = evalStatement(eval,&frame,function->a);
    --eval->depth;
    if (status == EvalReturn) { *out = eval->returned; return EvalNormal; }
    if (status) return status;
    if (frame.output && !unitType(eval->typer,frame.output))
        return EvalUnknown;
    return EvalNormal;
}

/* `where(element)`: the closure's body with its parameters bound, in the
 * frame where it was written. It yields its one expression, or what `return`
 * gives; `return` ends the closure only. */
static int evalCallClosure(Eval *eval, RangeValue *closure, RangeValue *arguments, RangeValue *out)
{
    RangeNode *literal = closure->node, *key = closure->frame->key, *type = found(key,literal)->type;
    if (type && type->kind != RangeNodeFunctionType) type = NULL;
    int status = evalDeeper(eval);
    if (status) return status;
    EvalFrame frame = {.parent=closure->frame,.self=closure->frame->self,.function=closure->frame->function,
                       .output=type ? type->a : NULL,.key=key};
    for (size_t i = 0; i < literal->itemCount && !status; ++i) {
        status = evalAdopt(eval,&arguments[i],found(key,literal->items[i])->type);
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
    return status ? status : evalAdopt(eval,out,frame.output);
}

/* A case with its payload, one argument per field in order. */
static int evalCase(Eval *eval, EvalFrame *frame, RangeNode *type, RangeNode *entry, RangeNode **arguments, size_t count, RangeValue *out)
{
    RangeValue *payload = evalValues(eval,count);
    for (size_t i = 0; i < count; ++i) {
        int status = evalExpression(eval,frame,arguments[i]->a,&payload[i]);
        if (!status && type && i < entry->itemCount) status = evalAdopt(eval,&payload[i],memberTypeIn(eval->typer,type,entry->items[i]));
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
static int evalConstruct(Eval *eval, EvalFrame *frame, RangeNode *type, RangeNode **arguments, size_t count,
                         RangeValue *out)
{
    if (!type || type->kind != RangeNodeSpecialization) return EvalUnknown;
    RangeNode *declaration = type->resolvedDeclaration;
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
            if ((status = evalAdopt(eval,out,from))) return status;
            if (out->kind != ValueScalar) return EvalUnknown;
            int fromFloat = floatDeclaration(from->resolvedDeclaration), toFloat = floatDeclaration(declaration);
            long long raw = out->integer;
            if (fromFloat && !toFloat) return EvalUnknown;
            if (!fromFloat && !toFloat) {
                if (!scalarFits(scalarValue(*out,fromSigned),bits,isSigned)) return EvalUnknown;
            } else if (!fromFloat) {
                __int128 whole = scalarValue(*out,fromSigned);
                double nearest = bits == 32 ? (double)(float)whole : (double)whole;
                // 2^64 and above is no __int128 a 64-bit integer holds.
                if (nearest >= 18446744073709551616.0 || (__int128)nearest != whole) return EvalUnknown;
                raw = floatBits(nearest,bits);
            } else {
                double held = floatValue(raw,fromBits);
                if (bits == 32 && (double)(float)held != held) return EvalUnknown;
                raw = floatBits(held,bits);
            }
            *out = (RangeValue){.kind=ValueScalar,.type=type,.integer=raw};
            return EvalNormal;
        }
        return status ? status : evalAdopt(eval,out,type);
    }
    if (declaration->kind == RangeNodeEnum) {
        if (count != 1) return EvalUnknown;
        status = evalExpression(eval,frame,arguments[0]->a,out);
        return status ? status : evalAdopt(eval,out,type);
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
            status = evalConstruct(eval,&defaults,memberType,member->items,member->itemCount,&instance.values[i]);
        else if (value) status = evalExpression(eval,&defaults,value,&instance.values[i]);
        else continue; /* a required input: typing reports it missing */
        if (!status) status = evalAdopt(eval,&instance.values[i],memberType);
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
    if (!key) key = keyOf(function->owner,self->type);
    if (!(found(key,function)->found & RangeFlagTyped)) return 0; /* left to run */
    return changesReceiver(eval->typer,function,key);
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
    if (form == CallConstruct) return evalConstruct(eval,frame,type,call->items,call->itemCount,out);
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
        if (!closure || closure->kind != ValueClosure) return EvalUnknown;
        return evalCallClosure(eval,closure,arguments,out);
    }
    if (!target || target->kind != RangeNodeFunction) return EvalUnknown;
    int changes = self && evalChanges(eval,target,facts->specialization,self);
    if (changes) place = callee->kind == RangeNodeMemberAccess ? evalPlace(eval,frame,callee->a) : frame->self;
    if (place) receiver = *place;
    status = evalInvoke(eval,target,facts->specialization,self,arguments,call,out);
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
static int evalEquals(Eval *eval, RangeValue left, RangeValue right, int *equal)
{
    int status = EvalNormal;
    *equal = 0;
    if (left.kind == ValueLiteral && right.kind != ValueLiteral) status = evalAdopt(eval,&left,right.type);
    else if (right.kind == ValueLiteral && left.kind != ValueLiteral) status = evalAdopt(eval,&right,left.type);
    if (status || left.kind != right.kind) return status;
    RangeNode *function = left.kind == ValueCase || left.kind == ValueInstance ? equalityFunction(left.type) : NULL;
    if (function) {
        RangeValue result;
        status = evalInvoke(eval,function,NULL,&left,&right,NULL,&result);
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
    case ValueClosure: return EvalUnknown;
    case ValueCase: if (left.node != right.node) return EvalNormal; break;
    default: if (left.count != right.count) return EvalNormal; break;
    }
    *equal = 1;
    for (size_t i = 0; *equal && !status && i < left.count && i < right.count; ++i)
        status = evalEquals(eval,left.values[i],right.values[i],equal);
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

/* A float operator's C primitive, nothing where native code traps. */
static int evalFloatPrimitive(Eval *eval, RangeNode *expr, RangeValue left, RangeValue right, int bits, RangeValue *out)
{
    const char *op = expr->name;
    double a = floatValue(left.integer,bits), b = expr->kind == RangeNodeBinary ? floatValue(right.integer,bits) : 0, result;
    if (expr->kind == RangeNodeUnary) result = -a;
    else if (same(op,"<") || same(op,"<=") || same(op,">") || same(op,">=")) {
        *out = evalBool(eval,same(op,"<") ? a < b : same(op,"<=") ? a <= b : same(op,">") ? a > b : a >= b);
        return EvalNormal;
    } else if (same(op,"+") || same(op,"-") || same(op,"*") || same(op,"/")) {
        if (*op == '/' && b == 0) return EvalUnknown;
        result = floatArithmetic(*op,a,b,bits);
    } else return EvalUnknown;
    if (isnan(result)) return EvalUnknown;
    *out = (RangeValue){.kind=ValueScalar,.type=left.type,.integer=floatBits(result,bits)};
    return EvalNormal;
}

/* A builtin operator's C primitive, by its operand's layout: scalar
 * arithmetic and comparison, nothing where native code traps, Bool's `!`,
 * and the join of two bytes values. */
static int evalPrimitive(Eval *eval, RangeNode *expr, RangeValue left, RangeValue right, RangeValue *out)
{
    const char *op = expr->name;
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
        return EvalUnknown;
    if (floatDeclaration(left.type->resolvedDeclaration)) return evalFloatPrimitive(eval,expr,left,right,bits,out);
    __int128 a = scalarValue(left,isSigned), b = scalarValue(right,isSigned), result = 0;
    if (expr->kind == RangeNodeUnary) result = -a;
    else if (same(op,"<") || same(op,"<=") || same(op,">") || same(op,">=")) {
        *out = evalBool(eval,same(op,"<") ? a < b : same(op,"<=") ? a <= b : same(op,">") ? a > b : a >= b);
        return EvalNormal;
    } else if (same(op,"+")) result = a + b;
    else if (same(op,"-")) result = a - b;
    else if (same(op,"*")) { if (__builtin_mul_overflow(a,b,&result)) return EvalUnknown; }
    else if (same(op,"/") || same(op,"%")) {
        if (!b) return EvalUnknown;
        result = same(op,"/") ? a / b : a % b;
    } else return EvalUnknown;
    if (!scalarFits(result,bits,isSigned)) return EvalUnknown;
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
        return evalAdopt(eval,out,found(frame->key,expr)->type);
    }
    RangeNode *resolved = found(frame->key,expr)->resolvedDeclaration;
    RangeNode *function = resolved && resolved->kind == RangeNodeFunction ? resolved : NULL;
    int logic = binary && (same(op,"&") || same(op,"|"));
    RangeValue left, right = {0};
    if ((status = evalExpression(eval,frame,expr->a,&left))) return status;
    if (binary && !logic && (status = evalExpression(eval,frame,expr->b,&right))) return status;
    if (operatorForm(expr,function,left.kind == ValueText) == OperatorEquality) {
        int equal;
        status = evalEquals(eval,left,right,&equal);
        *out = evalBool(eval,equal == same(op,"="));
        return status;
    }
    if (!function) return EvalUnknown;
    if (operatorForm(expr,function,0) == OperatorShortCircuit) {
        if (evalTruth(left) == same(op,"|")) { *out = evalBool(eval,evalTruth(left)); return EvalNormal; }
        if ((status = evalExpression(eval,frame,expr->b,&right))) return status;
        *out = evalBool(eval,evalTruth(right));
        return EvalNormal;
    }
    if (logic && (status = evalExpression(eval,frame,expr->b,&right))) return status;
    if (function->flags & RangeFlagBuiltin) return evalPrimitive(eval,expr,left,right,out);
    return evalInvoke(eval,function,NULL,&left,&right,NULL,out);
}

/* ---- expressions ---- */

/* A derived value, computed from its expression on every read. A member's
 * is computed on the instance it is read on, `self`, under that instance's
 * key; read through the running method's receiver while folding, it is
 * known only at run. A local's is computed in the frame that reads it,
 * which continues the one it was declared in. */
static int evalDerived(Eval *eval, EvalFrame *frame, RangeValue *self, RangeNode *derived, RangeValue *out)
{
    if (derived->owner && !(self && self->kind == ValueText && bytesType(self->type)) && evalMember(self,derived) == SIZE_MAX)
        return EvalUnknown;
    int status = evalDeeper(eval);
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
    if (declaration && declaration->kind == RangeNodeDerived) return evalDerived(eval,frame,frame->self,declaration,out);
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
        return status ? status : evalAdopt(eval,out,type ? type : found(frame->key,expr)->type);
    }
    if (evalRooted(eval,frame)) return nativeKnownName(eval->outside,declaration,out); /* a name native code holds */
    return EvalUnknown;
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
    case ValueInstance: {
        RangeNode *named = member ? member : declaration ? findMember(declaration,expr->name) : NULL;
        if (named && named->kind == RangeNodeDerived) {
            RangeValue *self = evalValues(eval,1);
            *self = receiver;
            return evalDerived(eval,frame,self,named,out);
        }
        size_t index = evalMember(&receiver,named);
        if (index == SIZE_MAX) break;
        *out = receiver.values[index];
        return EvalNormal;
    }
    case ValueText:
        if (member && member->kind == RangeNodeDerived)
            return evalDerived(eval,frame,&receiver,member,out);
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
    return EvalUnknown;
}

/* Whether `pattern` matches `value`; what it binds joins the frame. A name
 * bound on the right of `|` is the left side's. */
static int evalMatch(Eval *eval, EvalFrame *frame, RangeNode *pattern, RangeValue value, int *matched)
{
    int status = evalStep(eval);
    *matched = 1;
    if (status) return status;
    switch (pattern->integer) {
    case RangePatternAny: return EvalNormal;
    case RangePatternBind:
        // Folding, a name a condition binds for the code native code emits around it is bound at run.
        if (frame == eval->root) return EvalUnknown;
        evalBind(eval,frame,found(frame->key,pattern->a)->resolvedDeclaration ? found(frame->key,pattern->a)->resolvedDeclaration : pattern->a,value);
        return EvalNormal;
    case RangePatternCase: {
        RangeNode *declaration = value.kind == ValueCase && value.type ? value.type->resolvedDeclaration : NULL;
        RangeNode *entry = found(frame->key,pattern)->resolvedDeclaration ? found(frame->key,pattern)->resolvedDeclaration : enumCase(declaration,pattern->name);
        if (value.kind != ValueCase) return EvalUnknown;
        if (!entry) return EvalUnknown;
        *matched = value.node == entry;
        for (size_t i = 0; *matched && !status && (pattern->flags & RangeFlagApplication) && i < pattern->itemCount && i < value.count; ++i)
            status = evalMatch(eval,frame,pattern->items[i]->a,value.values[i],matched);
        return status;
    }
    default: return EvalUnknown;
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
    return status ? status : evalAdopt(eval,out,found(frame->key,node)->type);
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
    return evalAdopt(eval,out,found(frame->key,expr)->type);
}

/* An expression as written: what its own kind computes. */
int evalPlain(Eval *eval, EvalFrame *frame, RangeNode *expr, RangeValue *out)
{
    int status = evalStep(eval);
    if (status) return status;
    switch (expr->kind) {
    case RangeNodeInteger: case RangeNodeFloat: case RangeNodeString: return evalLiteral(eval,frame,expr,out);
    case RangeNodeName: return evalName(eval,frame,expr,out);
    case RangeNodeCase: {
        RangeFacts *facts = found(frame->key,expr);
        if (facts->resolvedDeclaration) {
            *out = (RangeValue){.kind=ValueCase,.type=facts->type,.node=facts->resolvedDeclaration};
            return EvalNormal;
        }
        // A generic's value is read where nothing types it: a literal names its own enum.
        RangeNode *entry = literalWord(expr) ? enumCase(expr->resolvedType,expr->name) : NULL;
        if (!entry) return EvalUnknown;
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
    default: return EvalUnknown;
    }
}

/* A value of `actual` where typing promoted it to `type`: the case holding
 * it, the optional's present case even when it is itself an optional, or a
 * macro's case for its type. */
static int evalPromote(Eval *eval, RangeValue *value, RangeNode *type, RangeNode *actual)
{
    RangeNode *present = wrappingCase(eval->typer,type,actual);
    if (!present) return EvalUnknown;
    RangeNode *wrapped = memberTypeIn(eval->typer,type,present->items[0]);
    RangeValue *payload = evalValues(eval,1);
    *payload = *value;
    int status = evalAdopt(eval,payload,wrapped);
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
        status = EvalUnknown;
    else if (!status && facts->narrowed) *out = out->values[0];
    if (!status && facts->promoted) status = evalPromote(eval,out,facts->promoted,facts->type);
    if (frame == eval->root) nativeRemember(eval->outside,expr,status,out);
    return status;
}

/* ---- statements ---- */

/* A local's value: `let p: Point(x: 1)` constructs; `let r: step(x: 1)`
 * calls; a bare name that resolved to a value copies it. */
int evalDeclared(Eval *eval, EvalFrame *frame, RangeNode *node, RangeValue *value)
{
    RangeNode *initial = declarationValue(frame->key,node), *type = found(frame->key,node)->type;
    int status = initial == node ? evalConstruct(eval,frame,type,node->items,node->itemCount,value)
                                 : evalExpression(eval,frame,initial,value);
    return status ? status : evalAdopt(eval,value,type);
}

static int evalStatement(Eval *eval, EvalFrame *frame, RangeNode *node)
{
    if (!node) return EvalNormal;
    int status = evalStep(eval);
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
        if ((status = evalExpression(eval,frame,node->b,&value)) || (status = evalAdopt(eval,&value,target))) return status;
        RangeValue *place = evalPlace(eval,frame,node->a);
        if (!place) return EvalUnknown;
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
        if (node->a && ((status = evalExpression(eval,frame,node->a,&value)) || (status = evalAdopt(eval,&value,frame->output)))) return status;
        eval->returned = value;
        return EvalReturn;
    case RangeNodeSwitch: return evalSwitch(eval,frame,node,&value);
    case RangeNodeExpressionStatement: return evalExpression(eval,frame,node->a,&value);
    default: return EvalUnknown;
    }
}
