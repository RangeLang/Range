/* GPU code: functions marked @gpu, @vertex and @fragment, checked against
 * what a GPU runs and written in the Metal Shading Language. The program
 * reads the text with metalSource(). Typing has run: every name, call and
 * operator here is resolved. Read the same keyed findings as native
 * code when a call reaches a specialization.
 *
 * The text holds the stage entries and what they reach: the constructs they
 * use as Metal structs, members in the same order, and the Range functions
 * they call, each before its first use. Every @gpu function is checked,
 * reached or not. Types and functions that apply @metal are Metal's own,
 * by the name it gives. */
#define _XOPEN_SOURCE 700
#include "compiler.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { char *text; size_t length, capacity; } GpuText;

typedef struct {
    Typer *typer;
    SourceReport *report;
    GpuText structs, functions;
    RangeNode **done; size_t doneCount, doneCapacity;     /* functions and structs written or being written */
    RangeNode **visiting; size_t visitingCount, visitingCapacity; /* functions being written, innermost last */
    RangeNode *function; /* the function being written */
    RangeNode *key;      /* its typed specialization, or NULL */
    int errors;
} Gpu;

static void gpuAppend(GpuText *text, const char *format, ...)
{
    va_list list, copy;
    va_start(list,format);
    va_copy(copy,list);
    int needed = vsnprintf(NULL,0,format,copy);
    va_end(copy);
    if (needed < 0) abort();
    if (text->length + (size_t)needed + 1 > text->capacity) {
        size_t capacity = text->capacity ? text->capacity : 256;
        while (text->length + (size_t)needed + 1 > capacity) capacity *= 2;
        text->text = realloc(text->text,capacity);
        if (!text->text) abort();
        text->capacity = capacity;
    }
    vsnprintf(text->text + text->length,(size_t)needed + 1,format,list);
    text->length += (size_t)needed;
    va_end(list);
}

static void gpuJoin(GpuText *into, GpuText *from)
{
    if (from->length) gpuAppend(into,"%s",from->text);
    free(from->text);
    *from = (GpuText){0};
}

static int gpuRefuse(Gpu *gpu, RangeNode *at, const char *format, ...)
{
    char message[768];
    va_list list;
    va_start(list,format);
    vsnprintf(message,sizeof(message),format,list);
    va_end(list);
    sourceDiagnostic(gpu->report,at,0,"gpu","%s",message);
    gpu->errors += 1;
    return 0;
}

static void gpuPush(RangeNode ***list, size_t *count, size_t *capacity, RangeNode *node)
{
    if (*count == *capacity) {
        *capacity = *capacity ? *capacity * 2 : 16;
        *list = realloc(*list,*capacity * sizeof(**list));
        if (!*list) abort();
    }
    (*list)[(*count)++] = node;
}

static int gpuDone(Gpu *gpu, RangeNode *node)
{
    for (size_t i = 0; i < gpu->doneCount; ++i) if (gpu->done[i] == node) return 1;
    return 0;
}

/* The value an application's one argument computed to at macro time. */
static RangeValue *gpuArgument(RangeNode *attribute)
{
    RangeMacroApplication *app = attribute ? attribute->macroApplication : NULL;
    return app && app->arguments && app->declaration->itemCount == 1 ? &app->arguments[0] : NULL;
}

/* Metal's name for a type or function applying @metal, or NULL. */
static const char *gpuMetalName(Gpu *gpu, const RangeNode *node)
{
    RangeValue *name = gpuArgument(builtinApplication(node,BuiltinMetal));
    // Written in emitted code, as @vector gives each Vector, the name is
    // still the string literal.
    RangeNode *literal = name && name->kind == ValueLiteral ? name->node : NULL;
    if (literal && literal->kind == RangeNodeString && literal->itemCount == 1 && (literal->items[0]->flags & RangeFlagLiteral))
        return literal->items[0]->name;
    if (!name || name->kind != ValueText || !name->text) return NULL;
    return rangeArenaIntern(gpu->report->arena,name->text,name->length);
}

static int gpuStage(const RangeNode *function)
{
    return builtinApplication(function,BuiltinVertex) || builtinApplication(function,BuiltinFragment);
}

static int gpuFunction(const RangeNode *function)
{
    return builtinApplication(function,BuiltinGpu) || gpuStage(function);
}

static int gpuGeneric(const RangeNode *declaration)
{
    return declaration->generics && declaration->generics->itemCount;
}

static int gpuStruct(Gpu *gpu, RangeNode *type, RangeNode *at);
static const char *gpuIdentifier(Gpu *gpu, const char *name);

/* Metal's name for a value type GPU code may hold: 32-bit floats and
 * integers, Bool, a 64-bit integer as a collection's position, a type
 * applying @metal, or a construct of these, written as a struct. */
static const char *gpuTypeName(Gpu *gpu, RangeNode *type, RangeNode *at)
{
    char name[160];
    if (!type || type->kind != RangeNodeSpecialization) {
        gpuRefuse(gpu,at,"this value has no type GPU code holds");
        return NULL;
    }
    describeType(name,sizeof(name),type);
    RangeNode *declaration = type->resolvedDeclaration;
    if (type == gpu->typer->booleanType) return "bool";
    if (type->scalarFloat && type->scalarBits == 32) return "float";
    if (type->scalarBits == 32 && !type->scalarFloat) return type->scalarSigned ? "int" : "uint";
    if (type->scalarBits == 64 && !type->scalarFloat && type->scalarSigned) return "long";
    if (type->scalarBits) {
        gpuRefuse(gpu,at,"GPU code holds 32-bit floats and integers; this is %s",name);
        return NULL;
    }
    if (bytesType(type)) { gpuRefuse(gpu,at,"GPU code holds no text; this is %s",name); return NULL; }
    if (declaration->kind != RangeNodeConstruct || gpuGeneric(declaration)) {
        gpuRefuse(gpu,at,"GPU code holds 32-bit numbers, Bool, vectors and constructs of them; this is %s",name);
        return NULL;
    }
    const char *metal = gpuMetalName(gpu,declaration);
    if (metal) return metal;
    return gpuStruct(gpu,type,at) ? gpuIdentifier(gpu,declaration->name) : NULL;
}

/* A construct GPU code uses, written as a Metal struct with its stored
 * members in order, once, after the structs it holds. */
static int gpuStruct(Gpu *gpu, RangeNode *type, RangeNode *at)
{
    RangeNode *declaration = type->resolvedDeclaration;
    if (gpuDone(gpu,declaration)) return 1;
    gpuPush(&gpu->done,&gpu->doneCount,&gpu->doneCapacity,declaration);
    if (!layoutOf(gpu->typer,type,at) || !type->memberOffsets || !type->memberTypes || type->variantTag)
        return gpuRefuse(gpu,at,"%s has no layout GPU code can hold",declaration->name);
    GpuText text = {0};
    gpuAppend(&text,"struct %s {",gpuIdentifier(gpu,declaration->name));
    int ok = 1;
    size_t members = 0;
    for (size_t i = 0; i < declaration->itemCount; ++i) {
        RangeNode *member = declaration->items[i];
        if (!rangeNodeDeclaresValue(member->kind) || type->memberOffsets[i] == SIZE_MAX) continue;
        if (member->kind != RangeNodeLet && member->kind != RangeNodeState) {
            ok = gpuRefuse(gpu,member,"GPU code holds constructs of stored values; '%s' of %s is not one",member->name,declaration->name);
            continue;
        }
        const char *name = gpuTypeName(gpu,type->memberTypes[i],member);
        if (!name) { ok = 0; continue; }
        gpuAppend(&text," %s %s%s%s;",name,member->name,
                  builtinApplication(member,BuiltinPosition) ? " [[position]]" : "",
                  builtinApplication(member,BuiltinFlat) ? " [[flat]]" : "");
        members += 1;
    }
    if (!members && ok) ok = gpuRefuse(gpu,at,"%s holds nothing, and a Metal struct holds something",declaration->name);
    gpuAppend(&text," };\n");
    if (ok) gpuJoin(&gpu->structs,&text);
    else free(text.text);
    return ok;
}

static RangeNode *gpuType(Gpu *gpu, RangeNode *node)
{
    return found(gpu->key,node)->type;
}

/* Whether a declaration is a stored or derived member of `owner`. */
static int gpuMemberOf(const RangeNode *owner, const RangeNode *declaration)
{
    if (owner) for (size_t i = 0; i < owner->itemCount; ++i) if (owner->items[i] == declaration) return 1;
    return 0;
}

static int gpuExpression(Gpu *gpu, GpuText *out, RangeNode *expr, int top);
static int gpuEnsure(Gpu *gpu, RangeNode *function, RangeNode *key, RangeNode *at);

static void gpuOpen(GpuText *out, int top) { if (!top) gpuAppend(out,"("); }
static void gpuClose(GpuText *out, int top) { if (!top) gpuAppend(out,")"); }

/* A literal, in the width its type gives. */
static int gpuLiteral(Gpu *gpu, GpuText *out, RangeNode *expr)
{
    RangeNode *type = gpuType(gpu,expr);
    if (expr->kind == RangeNodeString) return gpuRefuse(gpu,expr,"GPU code holds no text");
    if (!gpuTypeName(gpu,type,expr)) return 0;
    if (expr->kind == RangeNodeFloat) { gpuAppend(out,"%s",expr->name); return 1; }
    if (type->scalarFloat) { gpuAppend(out,"%lld.0",expr->integer); return 1; }
    gpuAppend(out,"%lld%s",expr->integer,!type->scalarSigned ? "u" : "");
    return 1;
}

/* The arguments of a call, in the order of the function's parameters. */
static int gpuArguments(Gpu *gpu, GpuText *out, RangeNode *call, RangeNode *function, int first)
{
    RangeNode **inputs = calloc(call->itemCount ? call->itemCount : 1,sizeof(*inputs));
    if (!inputs) abort();
    callInputs(function,call,inputs);
    int ok = 1;
    for (size_t p = 0; p < function->itemCount && ok; ++p) {
        size_t a = 0;
        while (a < call->itemCount && inputs[a] != function->items[p]) ++a;
        if (a == call->itemCount) { ok = gpuRefuse(gpu,call,"GPU code gives every parameter of '%s' an argument",function->name); break; }
        gpuAppend(out,"%s",first ? "" : ", ");
        first = 0;
        ok = gpuExpression(gpu,out,call->items[a]->a,1);
    }
    free(inputs);
    return ok;
}

/* `Vector(x: 1.0, y: 2.0)`: Metal's own type; `Float<bits: 32>(count)`:
 * a number made from another; `Corner(…)`: a struct, every member given. */
static int gpuConstruct(Gpu *gpu, GpuText *out, RangeNode *call, RangeNode *type)
{
    const char *name = gpuTypeName(gpu,type,call);
    if (!name) return 0;
    RangeNode *declaration = type->resolvedDeclaration;
    if (type->scalarBits) {
        if (call->itemCount != 1) return gpuRefuse(gpu,call,"GPU code makes a number from one value");
        gpuAppend(out,"%s(",name);
        int ok = gpuExpression(gpu,out,call->items[0]->a,1);
        gpuAppend(out,")");
        return ok;
    }
    int metal = gpuMetalName(gpu,declaration) != NULL, first = 1;
    gpuAppend(out,metal ? "%s(" : "%s{",name);
    for (size_t i = 0; i < declaration->itemCount; ++i) {
        RangeNode *member = declaration->items[i];
        if (!constructionInput(member)) continue;
        RangeNode *value = constructionArgument(gpu->key,member,call->items,call->itemCount);
        if (!value) return gpuRefuse(gpu,call,"GPU code gives every member of %s; '%s' is not given",declaration->name,member->name);
        gpuAppend(out,"%s",first ? "" : ", ");
        first = 0;
        if (!gpuExpression(gpu,out,value,1)) return 0;
    }
    gpuAppend(out,metal ? ")" : "}");
    return 1;
}

/* The receiver a method call reads: the value before the dot, or the
 * running method's own. */
static int gpuReceiver(Gpu *gpu, GpuText *out, RangeNode *callee)
{
    if (callee->kind == RangeNodeMemberAccess) return gpuExpression(gpu,out,callee->a,0);
    if (!gpu->function->owner) return gpuRefuse(gpu,callee,"'%s' is called without a receiver",callee->name);
    gpuAppend(out,"receiver");
    return 1;
}

/* What Metal calls a @gpu function: its name, or for a method its type's
 * name and its own. */
/* A name Metal reads: a copy @specializes made is named as its
 * specialization is written, `Vector<dimensions: 3>`, and becomes
 * Vector_dimensions_3. */
static const char *gpuIdentifier(Gpu *gpu, const char *name)
{
    if (!strpbrk(name,"<>:, ")) return name;
    size_t length = strlen(name), used = 0;
    char *text = rangeArenaAllocate(gpu->report->arena,length + 1);
    for (size_t i = 0; i < length; ++i) {
        int letter = (name[i] >= 'a' && name[i] <= 'z') || (name[i] >= 'A' && name[i] <= 'Z') || (name[i] >= '0' && name[i] <= '9') || name[i] == '_';
        if (letter) text[used++] = name[i];
        else if (used && text[used - 1] != '_') text[used++] = '_';
    }
    while (used && text[used - 1] == '_') --used;
    text[used] = 0;
    return text;
}

static const char *gpuFunctionName(Gpu *gpu, RangeNode *function, RangeNode *key)
{
    if (!function->owner && !key) return function->name;
    const char *owner = function->owner ? gpuIdentifier(gpu,function->owner->name) : "";
    // Each interned instance has one stable slot before we visit its body.
    char suffix[32] = "";
    if (key) {
        size_t i = 0;
        while (i < gpu->doneCount && gpu->done[i] != key) ++i;
        snprintf(suffix,sizeof(suffix),"_instance%zu",i);
    }
    size_t length = strlen(owner) + strlen(function->name) + strlen(suffix) + 2;
    char *name = rangeArenaAllocate(gpu->report->arena,length);
    snprintf(name,length,"%s%s%s%s",owner,*owner ? "_" : "",function->name,suffix);
    return name;
}

/* A space, such as Math: a construct holding no values, whose functions
 * are called through its name. Its one value is nothing to hand Metal, so
 * its functions take no receiver there. */
static int gpuSpace(const RangeNode *owner)
{
    if (!owner || owner->kind != RangeNodeConstruct || gpuGeneric(owner)) return 0;
    for (size_t i = 0; i < owner->itemCount; ++i)
        if (rangeNodeDeclaresValue(owner->items[i]->kind)) return 0;
    return 1;
}

static int gpuCall(Gpu *gpu, GpuText *out, RangeNode *call)
{
    // `clamp(…)` in a file that imports Math was typed as `Math.clamp(…)`.
    RangeNode *lowered = found(gpu->key,call)->lowered;
    if (lowered && lowered->kind == RangeNodeCall) call = lowered;
    RangeNode *callee = call->a;
    RangeFacts *facts = found(gpu->key,callee);
    RangeNode *target = facts->resolvedDeclaration, *key = facts->specialization;
    int form = callForm(target);
    if (form == CallConstruct) return gpuConstruct(gpu,out,call,gpuType(gpu,call));
    if (form != CallFunction) return gpuRefuse(gpu,call,"GPU code calls functions and makes values; this call is neither");
    // A collection's element, read from a buffer the program hands Metal.
    if (isBuiltin(target,BuiltinRead) && call->itemCount == 1 && callee->kind == RangeNodeMemberAccess) {
        RangeNode *buffer = found(gpu->key,callee->a)->resolvedDeclaration;
        if (callee->a->kind != RangeNodeName || !buffer || buffer->kind != RangeNodeParameter || !builtinApplication(buffer,BuiltinBuffer))
            return gpuRefuse(gpu,call,"GPU code reads a collection's elements only from a @buffer parameter");
        gpuAppend(out,"%s[",callee->a->name);
        int ok = gpuExpression(gpu,out,call->items[0]->a,1);
        gpuAppend(out,"]");
        return ok;
    }
    // Metal's own functions are generic over its types already.
    const char *metal = gpuMetalName(gpu,target);
    int method = (callee->kind == RangeNodeMemberAccess || target->owner) && !gpuSpace(target->owner);
    if (method && callee->kind == RangeNodeMemberAccess && found(gpu->key,callee->a)->found & RangeFlagTypeName)
        return gpuRefuse(gpu,call,"GPU code calls a function through a type's name only when the type holds nothing, as Math does");
    if (metal) {
        gpuAppend(out,"%s(",metal);
        if (method && !gpuReceiver(gpu,out,callee)) return 0;
        if (!gpuArguments(gpu,out,call,target,!method)) return 0;
        gpuAppend(out,")");
        return 1;
    }
    if (gpuStage(target)) return gpuRefuse(gpu,call,"'%s' is a stage's entry, which Metal runs; GPU code does not call it",target->name);
    // A shader can trap but cannot print the diagnostic. Never discard
    // an expression computing the message.
    if (isBuiltin(target,BuiltinDiagnostic) && call->itemCount == 1) {
        RangeNode *message = call->items[0]->a;
        if (message->kind == RangeNodeString && message->itemCount == 1 && (message->items[0]->flags & RangeFlagLiteral)) {
            gpuAppend(out,"__builtin_trap()");
            return 1;
        }
    }
    if (builtinTrait(target,BuiltinEffect))
        return gpuRefuse(gpu,call,"'%s' has an effect, and GPU code has none",target->name);
    if (method && changesReceiver(gpu->typer,target,key))
        return gpuRefuse(gpu,call,"GPU code cannot change the receiver of '%s'",target->name);
    if (!gpuEnsure(gpu,target,key,call)) return 0;
    gpuAppend(out,"%s(",gpuFunctionName(gpu,target,key));
    if (method && !gpuReceiver(gpu,out,callee)) return 0;
    if (!gpuArguments(gpu,out,call,target,!method)) return 0;
    gpuAppend(out,")");
    return 1;
}

/* The operator a written operator runs: its type's, a C primitive on a
 * number or Bool, or one with a body on a type Metal has. */
static int gpuOperator(Gpu *gpu, GpuText *out, RangeNode *expr, int top)
{
    RangeFacts *facts = found(gpu->key,expr);
    RangeNode *function = facts->resolvedDeclaration;
    if ((!function || function->kind != RangeNodeFunction) && facts->lowered && facts->lowered->kind == RangeNodeCall)
        function = found(gpu->key,facts->lowered->a)->resolvedDeclaration;
    RangeNode *left = gpuType(gpu,expr->a);
    if (!gpuTypeName(gpu,left,expr->a)) return 0;
    int equality = expr->kind == RangeNodeBinary && (same(expr->name,"=") || same(expr->name,"!="));
    int metal = left->resolvedDeclaration && gpuMetalName(gpu,left->resolvedDeclaration) != NULL;
    if (!equality && !metal && !(function && (function->flags & RangeFlagBuiltin)))
        return gpuRefuse(gpu,expr,"GPU code runs the operators of numbers, Bool and Metal's types; '%s' here has a body of its own",expr->name);
    if (equality && (metal || !left->scalarBits) && left != gpu->typer->booleanType)
        return gpuRefuse(gpu,expr,"GPU code compares numbers and Bool with '%s'",expr->name);
    const char *symbol = same(expr->name,"=") ? "==" : same(expr->name,"&") ? "&&" : same(expr->name,"|") ? "||" : expr->name;
    gpuOpen(out,top);
    int ok;
    if (expr->kind == RangeNodeUnary) {
        gpuAppend(out,"%s",symbol);
        ok = gpuExpression(gpu,out,expr->a,0);
    } else {
        ok = gpuExpression(gpu,out,expr->a,0);
        gpuAppend(out," %s ",symbol);
        ok = ok && gpuExpression(gpu,out,expr->b,0);
    }
    gpuClose(out,top);
    return ok;
}

/* A block given as a value: its branches, tried in order, as Metal's
 * conditional operator. */
static int gpuChoice(Gpu *gpu, GpuText *out, RangeNode *node, size_t arm, int top)
{
    RangeNode *entry = node->items[arm];
    RangeNode *row = entry->itemCount ? entry->items[0] : NULL;
    if (!entry->a) return gpuRefuse(gpu,entry,"a branch of a value GPU code computes gives a value");
    if (entry->c && entry->c->itemCount) return gpuRefuse(gpu,entry,"GPU code tests no cases");
    if (!row || (entry->flags & RangeFlagLiteral) || arm + 1 == node->itemCount) return gpuExpression(gpu,out,entry->a,top);
    if (row->integer != RangePatternRow || !row->b) return gpuRefuse(gpu,entry,"GPU code branches on conditions only");
    gpuOpen(out,top);
    int ok = gpuExpression(gpu,out,row->b,0);
    gpuAppend(out," ? ");
    ok = ok && gpuExpression(gpu,out,entry->a,0);
    gpuAppend(out," : ");
    ok = ok && gpuChoice(gpu,out,node,arm + 1,0);
    gpuClose(out,top);
    return ok;
}

static int gpuExpression(Gpu *gpu, GpuText *out, RangeNode *expr, int top)
{
    RangeFacts *facts = found(gpu->key,expr);
    if (facts->narrowed || facts->promoted) return gpuRefuse(gpu,expr,"GPU code holds no optionals");
    if (facts->lowered && facts->lowered->kind == RangeNodeCaseTest) return gpuRefuse(gpu,expr,"GPU code tests no cases");
    RangeNode *declaration = facts->resolvedDeclaration;
    switch (expr->kind) {
    case RangeNodeInteger: case RangeNodeFloat: case RangeNodeString: return gpuLiteral(gpu,out,expr);
    case RangeNodeName: {
        if (!declaration) return gpuRefuse(gpu,expr,"'%s' names nothing GPU code reads",expr->name);
        RangeNode **slot = genericSlot(gpu->key,declaration);
        if (slot) {
            RangeNodeKind kind;
            long long number;
            const char *text;
            if (!*slot || !lawInputs(*slot,&kind,&number,&text) || kind != RangeNodeInteger)
                return gpuRefuse(gpu,expr,"GPU value generic '%s' needs an integer",expr->name);
            const char *type = gpuTypeName(gpu,facts->type,expr);
            if (!type) return 0;
            gpuAppend(out,"%s(%lld)",type,number);
            return 1;
        }
        if (declaration->kind == RangeNodeDerived) return gpuRefuse(gpu,expr,"GPU code reads no derived values of its own yet");
        if (declaration->kind == RangeNodeParameter && builtinApplication(declaration,BuiltinBuffer))
            return gpuRefuse(gpu,expr,"GPU code reads a buffer's elements with read(at:)");
        if (gpu->function->owner && gpuMemberOf(gpu->function->owner,declaration)) gpuAppend(out,"receiver.%s",expr->name);
        else gpuAppend(out,"%s",expr->name);
        // The place an assignment writes has its declaration's type.
        return gpuTypeName(gpu,facts->type ? facts->type : gpuType(gpu,declaration),expr) != NULL;
    }
    case RangeNodeMemberAccess: {
        RangeNode *owner = gpuType(gpu,expr->a);
        if (!declaration || !rangeNodeDeclaresValue(declaration->kind))
            return gpuRefuse(gpu,expr,"GPU code reads members; '%s' is not one",expr->name);
        int metal = owner && owner->kind == RangeNodeSpecialization && gpuMetalName(gpu,owner->resolvedDeclaration) != NULL;
        if (declaration->kind == RangeNodeDerived && !metal)
            return gpuRefuse(gpu,expr,"GPU code reads the derived members of Metal's types only; '%s' is computed",expr->name);
        if (!gpuExpression(gpu,out,expr->a,0)) return 0;
        gpuAppend(out,".%s",expr->name);
        return gpuTypeName(gpu,facts->type ? facts->type : memberTypeIn(gpu->typer,owner,declaration),expr) != NULL;
    }
    case RangeNodeCall: return gpuCall(gpu,out,expr);
    case RangeNodeUnary: case RangeNodeBinary:
        // `-1.5` is one literal.
        if (expr->kind == RangeNodeUnary && same(expr->name,"-") && (expr->a->kind == RangeNodeFloat || expr->a->kind == RangeNodeInteger)) {
            gpuOpen(out,top);
            gpuAppend(out,"-");
            int ok = gpuLiteral(gpu,out,expr->a);
            gpuClose(out,top);
            return ok;
        }
        return gpuOperator(gpu,out,expr,top);
    case RangeNodeSwitch:
        if (!(expr->flags & RangeFlagValue) || !expr->itemCount) return gpuRefuse(gpu,expr,"this switch gives no value");
        if (expr->c && expr->c->itemCount) return gpuRefuse(gpu,expr,"GPU code branches on conditions only, not on a subject's cases");
        if (!gpuTypeName(gpu,facts->type,expr)) return 0;
        return gpuChoice(gpu,out,expr,0,top);
    case RangeNodeClosure: return gpuRefuse(gpu,expr,"GPU code passes no closures");
    case RangeNodeCase: return gpuRefuse(gpu,expr,"GPU code holds Bool and no other enum");
    default: return gpuRefuse(gpu,expr,"GPU code has no %s", rangeNodeKindName(expr->kind));
    }
}

static void gpuIndent(GpuText *out, int depth) { for (int i = 0; i < depth; ++i) gpuAppend(out,"    "); }

static int gpuStatements(Gpu *gpu, GpuText *out, RangeNode *block, int depth);

static int gpuStatement(Gpu *gpu, GpuText *out, RangeNode *node, int depth)
{
    switch (node->kind) {
    case RangeNodeLet: case RangeNodeState: {
        RangeNode *type = gpuType(gpu,node), *value = declarationValue(gpu->key,node);
        const char *name = gpuTypeName(gpu,type,node);
        if (!name) return 0;
        if (!value) return gpuRefuse(gpu,node,"a local of GPU code has a value");
        gpuIndent(out,depth);
        gpuAppend(out,"%s %s = ",name,node->name);
        int ok = value == node ? gpuConstruct(gpu,out,node,type) : gpuExpression(gpu,out,value,1);
        gpuAppend(out,";\n");
        return ok;
    }
    case RangeNodeAssign: {
        gpuIndent(out,depth);
        int ok = gpuExpression(gpu,out,node->a,1);
        gpuAppend(out," = ");
        ok = ok && gpuExpression(gpu,out,node->b,1);
        gpuAppend(out,";\n");
        return ok;
    }
    case RangeNodeReturn: {
        gpuIndent(out,depth);
        gpuAppend(out,"return");
        int ok = 1;
        if (node->a) { gpuAppend(out," "); ok = gpuExpression(gpu,out,node->a,1); }
        gpuAppend(out,";\n");
        return ok;
    }
    case RangeNodeExpressionStatement: {
        gpuIndent(out,depth);
        int ok = gpuExpression(gpu,out,node->a,1);
        gpuAppend(out,";\n");
        return ok;
    }
    case RangeNodeSwitch: {
        // Branches: the first arm whose condition holds runs.
        if (node->c && node->c->itemCount) return gpuRefuse(gpu,node,"GPU code branches on conditions only, not on a subject's cases");
        int ok = 1, written = 0;
        for (size_t i = 0; i < node->itemCount && ok; ++i) {
            RangeNode *entry = node->items[i], *row = entry->itemCount ? entry->items[0] : NULL;
            if (entry->c && entry->c->itemCount) return gpuRefuse(gpu,entry,"GPU code tests no cases");
            int otherwise = (entry->flags & RangeFlagLiteral) || !row;
            if (otherwise && (!entry->b || !entry->b->itemCount)) continue; /* a default that does nothing */
            if (!otherwise && (row->integer != RangePatternRow || !row->b)) return gpuRefuse(gpu,entry,"GPU code branches on conditions only");
            gpuIndent(out,depth);
            if (written) gpuAppend(out,"else ");
            if (!otherwise) {
                gpuAppend(out,"if (");
                ok = gpuExpression(gpu,out,row->b,1);
                gpuAppend(out,") ");
            }
            gpuAppend(out,"{\n");
            if (entry->a) {
                gpuIndent(out,depth + 1);
                ok = ok && gpuExpression(gpu,out,entry->a,1);
                gpuAppend(out,";\n");
            } else ok = ok && gpuStatements(gpu,out,entry->b,depth + 1);
            gpuIndent(out,depth);
            gpuAppend(out,"}\n");
            written = 1;
            if (otherwise) break;
        }
        return ok;
    }
    case RangeNodeBlock: return gpuStatements(gpu,out,node,depth);
    case RangeNodeWhile: {
        gpuIndent(out,depth);
        gpuAppend(out,"while (");
        if (!gpuExpression(gpu,out,node->a,1)) return 0;
        gpuAppend(out,") {\n");
        if (!gpuStatements(gpu,out,node->b,depth + 1)) return 0;
        gpuIndent(out,depth);
        gpuAppend(out,"}\n");
        return 1;
    }
    case RangeNodeFor: return gpuRefuse(gpu,node,"GPU code has no for loops yet");
    case RangeNodeDerived: return gpuRefuse(gpu,node,"GPU code holds no derived values of its own yet");
    default: return gpuRefuse(gpu,node,"GPU code has no %s statements",rangeNodeKindName(node->kind));
    }
}

static int gpuStatements(Gpu *gpu, GpuText *out, RangeNode *block, int depth)
{
    int ok = 1;
    for (size_t i = 0; block && i < block->itemCount; ++i) ok = gpuStatement(gpu,out,block->items[i],depth) && ok;
    return ok;
}

/* A construct with one @position member, a Vector<dimensions: 4>: what a vertex stage
 * returns and a fragment stage takes. */
static int gpuStageValue(Gpu *gpu, RangeNode *type)
{
    if (!type || type->kind != RangeNodeSpecialization || type->scalarBits) return 0;
    RangeNode *declaration = type->resolvedDeclaration;
    size_t positions = 0;
    for (size_t i = 0; i < declaration->itemCount; ++i) if (builtinApplication(declaration->items[i],BuiltinPosition)) ++positions;
    (void)gpu;
    return declaration->kind == RangeNodeConstruct && positions == 1;
}

static int gpuVector4(Gpu *gpu, RangeNode *type)
{
    const char *name = type && type->kind == RangeNodeSpecialization ? gpuMetalName(gpu,type->resolvedDeclaration) : NULL;
    return name && same(name,"float4");
}

/* A construct whose stored members are 32-bit scalars, or constructs of
 * them in turn, such as a Quad holding a Color: Range and Metal both lay
 * it out as its scalars one after another, 4 bytes apart. One of Metal's
 * own types is not one, since Metal aligns a float2 or float4 wider. */
static int gpuPlainConstruct(Gpu *gpu, RangeNode *type, RangeNode *at)
{
    for (size_t i = 0; i < type->resolvedDeclaration->itemCount; ++i) {
        if (type->memberOffsets[i] == SIZE_MAX) continue;
        RangeNode *member = type->memberTypes[i];
        if (member && member->scalarBits == 32) continue;
        if (member && !member->scalarBits && member->kind == RangeNodeSpecialization && member->memberOffsets
            && member->resolvedDeclaration && member->resolvedDeclaration->kind == RangeNodeConstruct
            && !gpuMetalName(gpu,member->resolvedDeclaration)) {
            if (!gpuPlainConstruct(gpu,member,at)) return 0;
            continue;
        }
        return gpuRefuse(gpu,at,"a buffer's constructs hold 32-bit numbers, or constructs of them, which Range and Metal lay out alike; "
                         "'%s' of %s is not one",type->resolvedDeclaration->items[i]->name,type->resolvedDeclaration->name);
    }
    return 1;
}

/* A buffer's element is laid out by Range and read by Metal as it lies:
 * a 32-bit scalar, one of Metal's types, or a construct of 32-bit scalars,
 * which both lay out the same way. */
static int gpuPlainElement(Gpu *gpu, RangeNode *type, RangeNode *at)
{
    if (!gpuTypeName(gpu,type,at)) return 0;
    if (type->scalarBits) return type->scalarBits == 32 || gpuRefuse(gpu,at,"a buffer holds 32-bit numbers or constructs of them");
    if (gpuMetalName(gpu,type->resolvedDeclaration)) return 1;
    return gpuPlainConstruct(gpu,type,at);
}

/* One parameter of a function, as Metal declares it: an entry's take a role. */
static int gpuParameter(Gpu *gpu, GpuText *out, RangeNode *function, RangeNode *parameter, int vertex, int fragment)
{
    if (parameter->flags & RangeFlagBinding) return gpuRefuse(gpu,parameter,"GPU code takes no binding parameters");
    RangeNode *type = gpuType(gpu,parameter), *buffer = builtinApplication(parameter,BuiltinBuffer);
    int vertexIndex = builtinApplication(parameter,BuiltinVertexIndex) != NULL, instanceIndex = builtinApplication(parameter,BuiltinInstanceIndex) != NULL;
    int roles = vertexIndex + instanceIndex + (buffer != NULL);
    if (roles > 1) return gpuRefuse(gpu,parameter,"a parameter takes one role");
    if (roles && !vertex && !fragment) return gpuRefuse(gpu,parameter,"only a stage's entry takes '%s' from Metal",parameter->name);
    if (vertexIndex || instanceIndex) {
        if (!vertex) return gpuRefuse(gpu,parameter,"only the vertex stage knows which corner and instance it runs for");
        if (!type || type->scalarBits != 32 || type->scalarSigned || type->scalarFloat)
            return gpuRefuse(gpu,parameter,"'%s' is an Int<bits: 32, signed: false>",parameter->name);
        gpuAppend(out,"uint %s [[%s]]",parameter->name,vertexIndex ? "vertex_id" : "instance_id");
        return 1;
    }
    if (buffer) {
        RangeValue *index = gpuArgument(buffer);
        RangeNode *slots = NULL;
        if (type && type->kind == RangeNodeSpecialization && !type->scalarBits)
            for (size_t i = 0; i < type->resolvedDeclaration->itemCount; ++i)
                if (type->resolvedDeclaration->items[i]->flags & RangeFlagMany) slots = type->resolvedDeclaration->items[i];
        if (!slots) return gpuRefuse(gpu,parameter,"a @buffer parameter is a collection, such as Array<Quad>");
        RangeNode *element = manyElement(gpu->typer,type,slots);
        if (!index || index->kind != ValueScalar || index->integer < 0 || index->integer > 30)
            return gpuRefuse(gpu,buffer,"Metal numbers buffers from 0 to 30");
        if (!gpuPlainElement(gpu,element,parameter)) return 0;
        gpuAppend(out,"constant %s *%s [[buffer(%lld)]]",gpuTypeName(gpu,element,parameter),parameter->name,index->integer);
        return 1;
    }
    if (fragment && gpuStageValue(gpu,type)) {
        for (size_t i = 0; i < function->itemCount && function->items[i] != parameter; ++i)
            if (!builtinApplication(function->items[i],BuiltinBuffer))
                return gpuRefuse(gpu,parameter,"a fragment stage takes only one vertex result");
        if (!gpuTypeName(gpu,type,parameter)) return 0;
        gpuAppend(out,"%s %s [[stage_in]]",type->resolvedDeclaration->name,parameter->name);
        return 1;
    }
    if (vertex || fragment)
        return gpuRefuse(gpu,parameter,"each parameter of a stage's entry takes a role: @vertexIndex, @instanceIndex or @buffer, "
                         "or, in a fragment stage, what the vertex stage returned");
    const char *name = gpuTypeName(gpu,type,parameter);
    if (!name) return 0;
    gpuAppend(out,"%s %s",name,parameter->name);
    return 1;
}

/* One function, written after everything it calls: its text is gathered
 * on its own and joins the rest when it is complete. */
static int gpuWrite(Gpu *gpu, RangeNode *function)
{
    int vertex = builtinApplication(function,BuiltinVertex) != NULL, fragment = builtinApplication(function,BuiltinFragment) != NULL;
    if (vertex + fragment + (builtinApplication(function,BuiltinGpu) != NULL) > 1)
        return gpuRefuse(gpu,function,"'%s' is either a stage's entry or a GPU function, once",function->name);
    if ((gpuGeneric(function) && !gpu->key) || (function->owner && gpuGeneric(function->owner)))
        return gpuRefuse(gpu,function,"GPU code is not generic yet; '%s' is",function->name);
    if ((vertex || fragment) && function->owner) return gpuRefuse(gpu,function,"a stage's entry is a top-level function");
    if (!function->a || (function->flags & (RangeFlagBuiltin | RangeFlagExtern)))
        return gpuRefuse(gpu,function,"GPU code has a body in Range");
    RangeNode *outer = gpu->function;
    gpu->function = function;
    GpuText text = {0};
    RangeNode *result = gpuType(gpu,function);
    int ok = 1;
    const char *output = "void";
    if (vertex && !gpuVector4(gpu,result) && !gpuStageValue(gpu,result))
        ok = gpuRefuse(gpu,function,"the vertex stage returns a Vector<dimensions: 4>, or a construct with one @position member");
    else if (fragment && !gpuVector4(gpu,result)) ok = gpuRefuse(gpu,function,"the fragment stage returns a Vector<dimensions: 4>, the pixel's color");
    else if (result && !unitType(gpu->typer,result)) output = gpuTypeName(gpu,result,function);
    if (!output) ok = 0;
    gpuAppend(&text,"%s%s %s(",vertex ? "vertex " : fragment ? "fragment " : "",output ? output : "void",gpuFunctionName(gpu,function,gpu->key));
    int first = 1;
    if (function->owner && !gpuSpace(function->owner)) {
        RangeNode *own = ownSpecialization(gpu->typer,function->owner);
        const char *receiver = own ? gpuTypeName(gpu,own,function) : NULL;
        if (!receiver) ok = 0;
        else gpuAppend(&text,"%s receiver",receiver);
        first = 0;
    }
    for (size_t i = 0; i < function->itemCount; ++i) {
        RangeNode *parameter = function->items[i];
        if (parameter->kind != RangeNodeParameter) continue;
        gpuAppend(&text,"%s",first ? "" : ", ");
        first = 0;
        ok = gpuParameter(gpu,&text,function,parameter,vertex,fragment) && ok;
    }
    gpuAppend(&text,") {\n");
    ok = gpuStatements(gpu,&text,function->a,1) && ok;
    gpuAppend(&text,"}\n");
    gpu->function = outer;
    if (ok) gpuJoin(&gpu->functions,&text);
    else free(text.text);
    return ok;
}

/* A function a body calls: written before the caller, once per instance; a call
 * back into a function still being written is recursion. */
static int gpuEnsure(Gpu *gpu, RangeNode *function, RangeNode *key, RangeNode *at)
{
    RangeNode *identity = key ? key : function;
    for (size_t i = 0; i < gpu->visitingCount; ++i)
        if (gpu->visiting[i] == identity) return gpuRefuse(gpu,at,"GPU code does not recurse; '%s' calls itself through this call",function->name);
    if (gpuDone(gpu,identity)) return 1;
    gpuPush(&gpu->done,&gpu->doneCount,&gpu->doneCapacity,identity);
    gpuPush(&gpu->visiting,&gpu->visitingCount,&gpu->visitingCapacity,identity);
    RangeNode *outer = gpu->key;
    gpu->key = key;
    int ok = gpuWrite(gpu,function);
    gpu->key = outer;
    gpu->visitingCount -= 1;
    return ok;
}

static void gpuCollect(RangeNode *owner, RangeNode ***list, size_t *count, size_t *capacity)
{
    for (size_t i = 0; i < owner->itemCount; ++i) {
        RangeNode *item = owner->items[i];
        if (item->kind == RangeNodeFunction && gpuFunction(item)) gpuPush(list,count,capacity,item);
        // A construct @specializes shapes is a template: its copies hold the code.
        if ((item->kind == RangeNodeConstruct || item->kind == RangeNodeEnum) && !item->shapes) gpuCollect(item,list,count,capacity);
    }
}

void gpuSource(Typer *typer)
{
    Gpu gpu = {.typer=typer,.report=typer->report};
    RangeNode **all = NULL;
    size_t count = 0, capacity = 0;
    for (size_t u = 0; u < typer->report->count; ++u) gpuCollect(typer->report->units[u],&all,&count,&capacity);
    // The entries and what they reach, then every other @gpu function, checked only.
    for (size_t i = 0; i < count; ++i) if (gpuStage(all[i])) (void)gpuEnsure(&gpu,all[i],NULL,all[i]);
    size_t reached = gpu.functions.length, structs = gpu.structs.length;
    for (size_t i = 0; i < count; ++i) if (!gpuStage(all[i])) (void)gpuEnsure(&gpu,all[i],NULL,all[i]);
    if (!gpu.errors) {
        GpuText text = {0};
        gpuAppend(&text,"#include <metal_stdlib>\nusing namespace metal;\n");
        if (structs) gpuAppend(&text,"%.*s",(int)structs,gpu.structs.text);
        if (reached) gpuAppend(&text,"%.*s",(int)reached,gpu.functions.text);
        typer->metal = text.text;
        typer->metalLength = text.length;
    }
    typer->metalWritten = 1;
    free(gpu.structs.text);
    free(gpu.functions.text);
    free(gpu.done);
    free(gpu.visiting);
    free(all);
}
