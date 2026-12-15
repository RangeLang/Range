/* Resolution: reading the graph, literal rules, name lookup, and source
 * diagnostics. */
#define _XOPEN_SOURCE 700
#include "compiler.h"
#include <regex.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int same(const char *a, const char *b) { return a && b && !strcmp(a,b); }

_Noreturn void fail(Resolver *vm, RangeNode *at, const char *format, ...)
{
    char detail[384]; va_list args; va_start(args,format);
    vsnprintf(detail,sizeof(detail),format,args); va_end(args);
    snprintf(vm->error,vm->errorSize,"%s:%d:%d: %s",
        at ? at->path : "<compiler>",at ? at->line : 1,at ? at->column : 1,detail);
    longjmp(vm->failure,1);
}

static RangeNode *graphTypeIdentity(RangeNode *node)
{
    return node->grammarDefinition ? node->grammarDefinition : node->graphType;
}

/* Whether an application writes the labels of a macro's parameters, in order. */
static int labelsFit(const RangeNode *attribute, const RangeNode *macro)
{
    if (attribute->itemCount != macro->itemCount) return 0;
    for (size_t i = 0; i < attribute->itemCount; ++i) if (!argumentFits(attribute->items[i],macro,i)) return 0;
    return 1;
}

/* Names select candidates; the declared target identity and the labels the
 * application writes select one, as a call's labels select an overload.
 * When no candidate's labels fit, the first for the target is selected, and
 * typing its arguments reports why they do not fit. */
static RangeNode *resolveMacroDeclaration(Resolver *vm, RangeNode *attribute,
                                          RangeNode *target, RangeNode **owner)
{
    RangeNode *macro = NULL, *first = NULL, *firstUnit = NULL;
    RangeNode *type = graphTypeIdentity(target);
    int named = 0;
    for (size_t u = 0; u < vm->count; ++u) for (size_t m = 0; m < vm->units[u]->itemCount; ++m) {
        RangeNode *candidate = vm->units[u]->items[m];
        if (candidate->kind != RangeNodeMacro || !same(candidate->name,attribute->name)) continue;
        named = 1;
        if (!candidate->b || !type) continue;
        RangeNode *wanted = candidate->b->resolvedDeclaration;
        if (wanted != type && !((candidate->b->flags & RangeFlagMacroType) && appliesMacro(type,wanted))) continue;
        if (!first) { first = candidate; firstUnit = vm->units[u]; }
        if (!labelsFit(attribute,candidate)) continue;
        if (macro) fail(vm,attribute,"ambiguous graph macro '%s' for target %s",attribute->name,type->name);
        macro = candidate;
        if (owner) *owner = vm->units[u];
    }
    if (!macro && first) {
        macro = first;
        if (owner) *owner = firstUnit;
    }
    if (!macro) {
        if (named) fail(vm,attribute,"no macro '%s' targets %s",attribute->name,
            type ? type->name : rangeNodeKindName(target->kind));
        fail(vm,attribute,"unresolved graph macro '%s'",attribute->name);
    }
    attribute->resolvedDeclaration = macro;
    return macro;
}

/* The grammar declaration of a node's kind: the language's, or, in sources
 * without the language grammar, a top-level construct named like the kind. */
RangeNode *grammarDeclaration(Resolver *vm, RangeNode *node)
{
    if (node->grammarDefinition) return node->grammarDefinition;
    if (!node->graphType) return NULL;
    RangeNode *found = NULL;
    for (size_t u = 0; u < vm->count; ++u) for (size_t i = 0; i < vm->units[u]->itemCount; ++i) {
        RangeNode *candidate = vm->units[u]->items[i];
        if (candidate->kind != RangeNodeConstruct || !same(candidate->name,node->graphType->name)) continue;
        if (found) return NULL;
        found = candidate;
    }
    return found;
}

/* One application site on a target: its macro declaration, selected by name
 * and the target's type. */
void resolveApplication(Resolver *vm, RangeNode *target, RangeNode *attribute)
{
    RangeNode *unit = NULL;
    attribute->macroApplication = NULL;
    if (same(attribute->name,"builtin")
        || (target->kind == RangeNodeFunction && same(attribute->name,"extern"))) return;
    RangeNode *macro = resolveMacroDeclaration(vm,attribute,target,&unit);
    // An application of @literal is a registered compiler primitive: it never
    // runs, and its arguments are typed as every application's are.
    RangeMacroApplication *app = rangeArenaAllocate(vm->arena,sizeof(*app));
    *app = (RangeMacroApplication){.declaration=macro,.target=target,.unit=unit,.attribute=attribute};
    attribute->resolvedDeclaration = macro;
    attribute->macroApplication = app;
}

/* Where an application was written: its location, and the application
 * that emitted it, if any. */
static void applicationSite(char *out, size_t size, const RangeNode *attribute)
{
    const RangeNode *emitter = attribute->emittedBy;
    int length = snprintf(out,size,"%s:%d:%d",attribute->path,attribute->line,attribute->column);
    if (emitter && length >= 0 && (size_t)length < size)
        snprintf(out + length,size - (size_t)length,", emitted by @%s at %s:%d:%d",emitter->name,emitter->path,emitter->line,emitter->column);
}

/* A macro applies to a declaration at most once: like a nominal type's
 * name, a macro's names one application there, whatever its arguments or
 * overload. A second is an error where it is attached, written on the
 * declaration or an extension of it, or emitted, before it runs; an emitted
 * one is reported at the application that emitted it. */
void singleApplication(Resolver *vm, RangeNode *declaration, RangeNode *attribute)
{
    if (same(attribute->name,"builtin") || same(attribute->name,"extern")) return;
    for (size_t i = 0; declaration->c && i < declaration->c->itemCount && declaration->c->items[i] != attribute; ++i) {
        RangeNode *first = declaration->c->items[i];
        if (!same(first->name,attribute->name)) continue;
        char site[512], again[512] = "";
        applicationSite(site,sizeof(site),first);
        if (attribute->emittedBy)
            snprintf(again,sizeof(again),"; @%s emits it again",attribute->emittedBy->name);
        fail(vm,attribute->emittedBy ? attribute->emittedBy : attribute,
             "@%s is already applied to '%s' at %s; a macro applies once per declaration%s",
             attribute->name,declaration->name ? declaration->name : rangeNodeKindName(declaration->kind),site,again);
    }
}

void resolveGraphTarget(Resolver *vm, RangeNode *target)
{
    if (!target->graphType) return;
    RangeNode *attributes = target->c;
    if (attributes) for (size_t a = 0; a < attributes->itemCount; ++a) {
        singleApplication(vm,target,attributes->items[a]);
        resolveApplication(vm,target,attributes->items[a]);
    }
    // A function's items are its parameters, which macros attach to as well.
    if (target->kind == RangeNodeConstruct || target->kind == RangeNodeEnum || target->kind == RangeNodeFunction)
        for (size_t i = 0; i < target->itemCount; ++i) resolveGraphTarget(vm,target->items[i]);
}

static size_t graphValueCount(RangeGraphValue value)
{
    return value.kind == RangeGraphNone ? 0 : value.kind == RangeGraphNodes ? value.count : 1;
}

void validateGraphShape(Resolver *vm, RangeNode *node, const char *source)
{
    if (!node) return;
    if (node->kind == RangeNodeUnit) source = node->source;
    else node->source = source;
    const char *type = node->kind == RangeNodeMacro ? "Macro"
        : node->kind == RangeNodeConstruct ? "Construct"
        : node->kind == RangeNodeEnum ? "Enum"
        : node->kind == RangeNodeEnumCase ? "EnumCase"
        : node->kind == RangeNodeFunction ? "Function"
        : node->kind == RangeNodeMain ? "Block"
        : node->kind == RangeNodeReturn ? "Return"
        : node->kind == RangeNodeLet ? "Let" : node->kind == RangeNodeState ? "State"
        : node->kind == RangeNodeDerived ? "Derived" : node->kind == RangeNodeBinding ? "Binding"
        : node->kind == RangeNodeTypeParameter ? "TypeParameter"
        : node->kind == RangeNodeParameter ? "Parameter" : NULL;
    if (type) {
        node->graphType = rangeGraphType(vm->arena,type);
        if (!node->graphType) fail(vm,node,"missing @type %s",type);
    }
    if (node->graphType) {
        type = node->graphType->name;
        /* These are physical storage adapters, not a list of permitted fields. */
        static const char *const storage[] = {"name","target","members","graph","macros","generics","value",
            "receiver","parameters","output","body","cases","functions","type","environment","provided"};
        for (size_t i = 0; i < sizeof(storage)/sizeof(*storage); ++i) {
            RangeGraphValue value = rangeGraphStoredField(vm->arena,node,storage[i]);
            if (graphValueCount(value) && !rangeGraphField(node->graphType,storage[i]))
                fail(vm,node,"field '%s' is not declared by @type %s",storage[i],type);
        }
        for (size_t i = 0; i < node->graphType->itemCount; ++i) {
            RangeNode *field = node->graphType->items[i];
            RangeGraphValue value = rangeGraphStoredField(vm->arena,node,field->name);
            size_t count = graphValueCount(value);
            if (!count && !(field->flags & RangeFlagOptional))
                fail(vm,node,"@type %s requires field '%s'",type,field->name);
            if (count > 1 && !(field->flags & RangeFlagMany))
                fail(vm,node,"@type %s field '%s' allows at most one value",type,field->name);
            if ((field->flags & RangeFlagMany) && count && value.kind != RangeGraphNodes)
                fail(vm,node,"@type %s field '%s' requires many-value storage",type,field->name);
            if (field->a && value.kind == RangeGraphNode) value.node->graphType = field->a;
            else if (field->a && value.kind == RangeGraphNodes)
                for (size_t j = 0; j < value.count; ++j) value.nodes[j]->graphType = field->a;
            else if (field->a && count) fail(vm,node,"@type %s field '%s' requires node storage",type,field->name);
        }
    }
    validateGraphShape(vm,node->a,source); validateGraphShape(vm,node->b,source); validateGraphShape(vm,node->c,source);
    validateGraphShape(vm,node->generics,source); validateGraphShape(vm,node->annotations,source);
    for (size_t i = 0; i < node->itemCount; ++i) validateGraphShape(vm,node->items[i],source);
}

/* Bootstrap literal recognition: Core supplies patterns; C supplies regex. */
static const char *literalString(Resolver *vm, RangeNode *node)
{
    if (!node || node->kind != RangeNodeString || node->itemCount != 1
        || !(node->items[0]->flags & RangeFlagLiteral))
        fail(vm,node,"literal pattern requires a non-interpolated string");
    return node->items[0]->name;
}

/* Each literal pattern is compiled once per process; every literal in the
 * program is matched against the compiled form. */
static regex_t *literalRegex(Resolver *vm, RangeNode *at, const char *pattern)
{
    static struct { char *pattern; regex_t regex; } cache[32];
    static size_t cached;
    for (size_t i = 0; i < cached; ++i) if (!strcmp(cache[i].pattern,pattern)) return &cache[i].regex;
    regex_t regex;
    int code = regcomp(&regex,pattern,REG_EXTENDED);
    if (code) {
        char detail[256];
        regerror(code,&regex,detail,sizeof(detail));
        fail(vm,at,"invalid literal regex: %s",detail);
    }
    if (cached == sizeof(cache)/sizeof(*cache)) { regfree(&cache[0].regex); free(cache[0].pattern); cache[0] = cache[--cached]; }
    char *copy = strdup(pattern);
    if (!copy) abort();
    cache[cached].pattern = copy;
    cache[cached].regex = regex;
    return &cache[cached++].regex;
}

int literalMatch(Resolver *vm, RangeNode *at, const char *pattern, const char *input)
{
    regex_t *regex = literalRegex(vm,at,pattern);
    regmatch_t match;
    int code = input ? regexec(regex,input,1,&match,0) : REG_NOMATCH;
    if (code && code != REG_NOMATCH) {
        char detail[256];
        regerror(code,regex,detail,sizeof(detail));
        fail(vm,at,"literal regex matching failed: %s",detail);
    }
    return !code && match.rm_so == 0 && match.rm_eo >= 0 && (size_t)match.rm_eo == strlen(input);
}

/* A builtin macro is `@builtin macro name`; its name selects the C primitive. */
int macroBuiltin(RangeNode *node, const char *name)
{
    if (!node || node->kind != RangeNodeMacro || !node->c || !same(node->name,name)) return 0;
    for (size_t i = 0; i < node->c->itemCount; ++i)
        if (same(node->c->items[i]->name,"builtin")) return 1;
    return 0;
}

/* A builtin top-level function is `@builtin function name`; its name
 * selects the C primitive that runs where its body would. */
int builtinFunction(const RangeNode *node, const char *name)
{
    return node && node->kind == RangeNodeFunction && (node->flags & RangeFlagBuiltin) && !node->owner
        && !node->typeName && same(node->name,name);
}

/* A role marks the function C calls for a construct: @iteration for `for … in`
 * and @insertion for building reflection lists. Applying one has no
 * compile-time effect. */
int roleMacro(RangeNode *node)
{
    return macroBuiltin(node,"iteration") || macroBuiltin(node,"insertion");
}

/* The GPU's macros mark functions, parameters and members for the C pass
 * that writes GPU code in the Metal Shading Language (gpu.c); applying one
 * has no compile-time effect beyond computing its arguments. */
int gpuMacro(RangeNode *node)
{
    static const char *const names[] = {"gpu","vertex","fragment","vertexIndex","instanceIndex","buffer","position","flat","metal",NULL};
    for (size_t i = 0; names[i]; ++i) if (macroBuiltin(node,names[i])) return 1;
    return 0;
}

static void registerLiteralRules(Resolver *vm)
{
    RangeNode *builtin = NULL;
    for (size_t u = 0; u < vm->count; ++u) for (size_t i = 0; i < vm->units[u]->itemCount; ++i) {
        RangeNode *node = vm->units[u]->items[i];
        if (!macroBuiltin(node,"literal")) continue;
        if (builtin) fail(vm,node,"ambiguous literal builtin");
        if (!node->b || !same(node->b->name,"Macro") || node->itemCount != 1
            || !node->items[0]->b || node->a)
            fail(vm,node,"literal builtin requires one pattern parameter, target Macro, and no body");
        builtin = node;
    }
    for (size_t u = 0; u < vm->count; ++u) for (size_t i = 0; i < vm->units[u]->itemCount; ++i) {
        RangeNode *node = vm->units[u]->items[i];
        node->literalPattern = NULL;
        if (!node->c) continue;
        for (size_t j = 0; j < node->c->itemCount; ++j) {
            RangeNode *a = node->c->items[j];
            if (!builtin || !same(a->name,builtin->name)) continue;
            if (resolveMacroDeclaration(vm,a,node,NULL) != builtin) continue;
            if (node->kind != RangeNodeMacro) fail(vm,a,"literal rule must target a Macro");
            singleApplication(vm,node,a);
            // Typing checks the argument against the parameter, as it checks
            // any application's; reading it needs a literal pattern now.
            if (a->itemCount != 1) continue;
            const char *pattern = literalString(vm,a->items[0]->a);
            (void)literalMatch(vm,a,pattern,NULL);
            node->literalPattern = pattern;
            a->resolvedDeclaration = builtin;
        }
    }
}

#ifndef RANGE_LANGUAGE_DIR
#define RANGE_LANGUAGE_DIR "Language"
#endif

static int isLanguageNode(const RangeNode *node)
{
    static const char *const directories[] = {
        RANGE_LANGUAGE_DIR "/Functions", RANGE_LANGUAGE_DIR "/Grammar", RANGE_LANGUAGE_DIR "/Macros",
        RANGE_LANGUAGE_DIR "/Types"
    };
    if (!node->path) return 0;
    for (size_t i = 0; i < sizeof(directories)/sizeof(*directories); ++i) {
        size_t length = strlen(directories[i]);
        if (!strncmp(node->path,directories[i],length) && node->path[length] == '/') return 1;
    }
    return 0;
}

/* A macro type @name admits declarations that applied that macro. */
int appliesMacro(const RangeNode *declaration, const RangeNode *macro)
{
    if (!declaration || !declaration->c || !macro) return 0;
    for (size_t i = 0; i < declaration->c->itemCount; ++i) {
        const RangeNode *attribute = declaration->c->items[i];
        if (same(attribute->name,macro->name)
            && (!attribute->resolvedDeclaration || attribute->resolvedDeclaration == macro)) return 1;
    }
    return 0;
}

/* Whether a construct applies the macro some literals select, as flagged. */
static int appliesLiteralMacro(const RangeNode *declaration, int flag)
{
    if (!declaration || declaration->kind != RangeNodeConstruct || !declaration->c) return 0;
    for (size_t i = 0; i < declaration->c->itemCount; ++i) {
        const RangeNode *macro = declaration->c->items[i]->resolvedDeclaration;
        if (macro && macro->kind == RangeNodeMacro && (macro->found & flag)) return 1;
    }
    return 0;
}

/* A construct applying the macro integer literals select is a scalar: C
 * reads its width and signedness from its generics bits and signed. One
 * applying the macro float literals select is a scalar of that width too. */
int scalarDeclaration(const RangeNode *declaration)
{
    return appliesLiteralMacro(declaration,RangeFlagScalar | RangeFlagFloat);
}

int floatDeclaration(const RangeNode *declaration)
{
    return appliesLiteralMacro(declaration,RangeFlagFloat);
}

/* A construct applying the macro string literals select holds UTF-8 bytes
 * in C: an address, a byte count, and the block that owns them. */
int bytesDeclaration(const RangeNode *declaration)
{
    return appliesLiteralMacro(declaration,RangeFlagBytes);
}

static RangeNode *macroType(Resolver *vm, RangeNode *at, const char *name)
{
    RangeNode *found = NULL;
    for (size_t u = 0; u < vm->count; ++u) for (size_t i = 0; i < vm->units[u]->itemCount; ++i) {
        RangeNode *candidate = vm->units[u]->items[i];
        if (candidate->kind != RangeNodeMacro || !same(candidate->name,name)) continue;
        if (found) fail(vm,at,"ambiguous macro type '@%s'",name);
        found = candidate;
    }
    if (!found) fail(vm,at,"unknown macro type '@%s'",name);
    return found;
}

/* In macro code `#` names #target, the declaration the macro is attached
 * to; `#target.field` must exist on the target type, or on every kind a
 * macro type admits. #graph code splices macro locals too: typing checks it. */
static void validateTargetReferences(Resolver *vm, RangeNode *node, RangeNode *type, RangeNode *nominal)
{
    if (!node || node->kind == RangeNodeEmission) return; /* deferred code */
    if (node->kind == RangeNodeEnvironment && !same(node->name,"target"))
        fail(vm,node,"'#%s' names nothing here; in macro code, #target is the declaration the macro is attached to",node->name);
    if (node->kind == RangeNodeEnvironment && !type && !nominal) fail(vm,node,"#target requires a declared macro target");
    int field = node->kind == RangeNodeMemberAccess && node->a && node->a->kind == RangeNodeEnvironment && same(node->a->name,"target");
    if (field && nominal) {
        size_t kinds = 0;
        RangeNode *shapes = vm->arena->graphTypes;
        for (size_t i = 0; i < shapes->itemCount; ++i) {
            RangeNode *shape = shapes->items[i];
            if (!appliesMacro(shape->resolvedDeclaration,nominal)) continue;
            ++kinds;
            if (!rangeGraphField(shape,node->name))
                fail(vm,node,"field '%s' is not declared by %s, which applies @%s",node->name,shape->name,nominal->name);
        }
        if (!kinds) fail(vm,node,"no declaration kind applies @%s",nominal->name);
    } else if (field && type && !rangeGraphField(type,node->name))
        fail(vm,node,"field '%s' is not declared by @type %s",node->name,type->name);
    validateTargetReferences(vm,node->a,type,nominal); validateTargetReferences(vm,node->b,type,nominal);
    validateTargetReferences(vm,node->c,type,nominal); validateTargetReferences(vm,node->generics,type,nominal);
    for (size_t i = 0; i < node->itemCount; ++i) validateTargetReferences(vm,node->items[i],type,nominal);
}

/* Whether quoted code splices only #target or `#target.field`, a single
 * node of the target's shape. A nested macro's splices are its own. */
static int shapeSplices(const RangeNode *shape, const RangeNode *node)
{
    if (!node || node->kind == RangeNodeMacro) return 1;
    if (spliceChain(node)) {
        if (node->kind == RangeNodeEnvironment) return same(node->name,"target");
        if (node->kind != RangeNodeMemberAccess || node->a->kind != RangeNodeEnvironment || !same(node->a->name,"target")) return 0;
        const RangeNode *field = rangeGraphField(shape,node->name);
        return field && !(field->flags & (RangeFlagMany | RangeFlagOptional));
    }
    if (!shapeSplices(shape,node->a) || !shapeSplices(shape,node->b) || !shapeSplices(shape,node->c)
        || !shapeSplices(shape,node->generics) || !shapeSplices(shape,node->annotations)
        || !shapeSplices(shape,node->rhsReference)) return 0;
    for (size_t i = 0; i < node->itemCount; ++i) if (!shapeSplices(shape,node->items[i])) return 0;
    return 1;
}

/* A #graph block written as a statement of the macro's body, outside any
 * switch, loop, or closure, whose splices read only the target's shape:
 * what it emits depends on nothing the body computes, so it is emitted
 * before any macro body runs. */
static void markShapeBlocks(RangeNode *macro, const RangeNode *shape)
{
    for (size_t i = 0; shape && macro->a && i < macro->a->itemCount; ++i) {
        RangeNode *statement = macro->a->items[i];
        RangeNode *emission = statement->kind == RangeNodeExpressionStatement ? statement->a : NULL;
        if (emission && emission->kind == RangeNodeEmission && shapeSplices(shape,emission->b))
            emission->found |= RangeFlagShape;
    }
}

void linkGrammarNodes(Resolver *vm, RangeNode *node)
{
    if (!node) return;
    node->grammarDefinition = node->graphType ? node->graphType->resolvedDeclaration : NULL;
    if (node->kind == RangeNodeMacro) {
        RangeNode *shape = NULL, *nominal = NULL;
        if (node->b) {
            if ((node->b->flags & ~RangeFlagMacroType) || node->b->generics)
                fail(vm,node->b,"macro target requires one declaration type");
            if (node->b->flags & RangeFlagMacroType) {
                nominal = macroType(vm,node->b,node->b->name);
                node->b->resolvedDeclaration = nominal;
            } else {
                shape = rangeGraphType(vm->arena,node->b->name);
                if (!shape) fail(vm,node->b,"unknown macro target type '%s'",node->b->name);
                node->b->resolvedDeclaration = shape->resolvedDeclaration ? shape->resolvedDeclaration : shape;
            }
        }
        validateTargetReferences(vm,node->a,shape,nominal);
        markShapeBlocks(node,shape);
    }
    linkGrammarNodes(vm,node->a); linkGrammarNodes(vm,node->b); linkGrammarNodes(vm,node->c);
    linkGrammarNodes(vm,node->generics); linkGrammarNodes(vm,node->annotations);
    for (size_t i = 0; i < node->itemCount; ++i) linkGrammarNodes(vm,node->items[i]);
}

/* C parses structure; ordinary language declarations supply node identities. */
static void registerGrammarDefinitions(Resolver *vm)
{
    for (size_t i = 0; i < vm->arena->graphTypes->itemCount; ++i)
        vm->arena->graphTypes->items[i]->resolvedDeclaration = NULL;
    for (size_t u = 0; u < vm->count; ++u) for (size_t i = 0; i < vm->units[u]->itemCount; ++i) {
        RangeNode *definition = vm->units[u]->items[i];
        if (definition->kind != RangeNodeConstruct || !isLanguageNode(definition)) continue;
        RangeNode *shape = rangeGraphType(vm->arena,definition->name);
        if (!shape) continue;
        if (shape->resolvedDeclaration)
            fail(vm,definition,"ambiguous language grammar construct '%s'",definition->name);
        for (size_t j = 0; j < definition->itemCount; ++j) {
            RangeNode *field = definition->items[j];
            if (!rangeNodeDeclaresValue(field->kind) || !rangeGraphField(shape,field->name))
                fail(vm,field,"no C field adapter for %s.%s",definition->name,field->name ? field->name : "<unnamed>");
            for (size_t k = 0; k < j; ++k)
                if (same(definition->items[k]->name,field->name))
                    fail(vm,field,"duplicate language grammar field '%s'",field->name);
        }
        shape->resolvedDeclaration = definition;
    }
    for (size_t u = 0; u < vm->count; ++u) linkGrammarNodes(vm,vm->units[u]);
}

/* Whether a construct or enum applies @default: it is what a literal its
 * rule selects is where nothing gives the literal a type. */
int literalDefaultMarked(const RangeNode *declaration)
{
    for (size_t i = 0; declaration && declaration->c && i < declaration->c->itemCount; ++i)
        if (macroBuiltin(declaration->c->items[i]->resolvedDeclaration,"default")) return 1;
    return 0;
}

/* Any number of constructs may apply a literal macro; the expected type picks
 * one. Where none is expected, the literal is the construct that applies
 * @default, or the only one the language declares. */
static void registerLiteralDefaults(Resolver *vm)
{
    for (size_t u = 0; u < vm->count; ++u) for (size_t i = 0; i < vm->units[u]->itemCount; ++i) {
        RangeNode *macro = vm->units[u]->items[i];
        macro->literalDefault = NULL;
        macro->found &= ~(RangeFlagScalar | RangeFlagBytes | RangeFlagFloat);
        if (macro->kind != RangeNodeMacro || !macro->literalPattern || !isLanguageNode(macro)) continue;
        // The macro integer literals select makes its constructs scalars, the
        // one float literals select float scalars; the one string literals
        // select makes its constructs hold bytes.
        if (literalMatch(vm,macro,macro->literalPattern,"0")) macro->found |= RangeFlagScalar;
        if (literalMatch(vm,macro,macro->literalPattern,"0.0")) macro->found |= RangeFlagFloat;
        if (literalMatch(vm,macro,macro->literalPattern,"\"\"")) macro->found |= RangeFlagBytes;
        RangeNode *only = NULL, *marked = NULL;
        size_t count = 0;
        for (size_t v = 0; v < vm->count; ++v) for (size_t j = 0; j < vm->units[v]->itemCount; ++j) {
            RangeNode *construct = vm->units[v]->items[j];
            if ((construct->kind != RangeNodeConstruct && construct->kind != RangeNodeEnum) || !construct->c) continue;
            for (size_t k = 0; k < construct->c->itemCount; ++k) {
                RangeNode *attribute = construct->c->items[k];
                if (attribute->resolvedDeclaration != macro) continue;
                // A program's own type takes the literal where it is expected;
                // it is the default only by applying @default.
                if (isLanguageNode(construct) && only != construct) { count += 1; only = construct; }
                if (!literalDefaultMarked(construct)) continue;
                if (marked && marked != construct)
                    fail(vm,attribute,"literal macro '%s' has two defaults: '%s' and '%s' both apply @default",
                        macro->name,marked->name,construct->name);
                marked = construct;
            }
        }
        if (!count) fail(vm,macro,"literal macro '%s' requires one Core construct",macro->name);
        if (!marked && count > 1)
            fail(vm,macro,"literal macro '%s' has multiple Core constructs and none applies @default",macro->name);
        macro->literalDefault = marked ? marked : only;
    }
}

/* A string literal's spelling is its quoted source text, interpolation included. */
static const char *stringSpelling(Resolver *vm, const RangeNode *node)
{
    if (!node->source || node->spanEnd <= node->spanStart) return NULL;
    return rangeArenaIntern(vm->arena,node->source + node->spanStart,node->spanEnd - node->spanStart);
}

/* The literal rule that selects this spelling where nothing gives it a
 * type. Rules may overlap, as `"("` is a String and a Byte; then the one
 * whose construct applies @default selects it, and the type expected where
 * it is written may choose another (typeLiteral). */
static RangeNode *selectedLiteralRule(Resolver *vm, RangeNode *at, const char *spelling)
{
    RangeNode *selected = NULL, *marked = NULL;
    size_t count = 0, defaults = 0;
    for (size_t u = 0; u < vm->count; ++u) for (size_t i = 0; i < vm->units[u]->itemCount; ++i) {
        RangeNode *macro = vm->units[u]->items[i];
        if (!macro->literalPattern || !macro->literalDefault || !spelling
            || !literalMatch(vm,at,macro->literalPattern,spelling)) continue;
        selected = macro;
        count += 1;
        if (literalDefaultMarked(macro->literalDefault)) { marked = macro; defaults += 1; }
    }
    if (count > 1 && defaults > 1) fail(vm,at,"ambiguous Core literal '%s': more than one of the rules it matches selects a construct applying @default",spelling);
    if (count > 1 && !defaults) fail(vm,at,"ambiguous Core literal '%s': it matches more than one rule, and none selects a construct applying @default",spelling);
    return count > 1 ? marked : selected;
}

/* A word is a name until a rule selects it, since rules are known only after
 * parsing, and a literal of an enum is the case with the same text. So a word
 * is read here, once: it becomes the case node `.true` is, holding the enum it
 * names for itself, and every later pass has one path. */
static void readLiteralWord(Resolver *vm, RangeNode *node)
{
    // `let c: true` stood where a type may, so the parser left its name there;
    // it is the value any other expression would have been.
    if (node->typeName && node->rhsReference && !node->generics && selectedLiteralRule(vm,node,node->typeName)) {
        RangeNode *argument = rangeNodeCreate(vm->arena,RangeNodeArgument,node->path,node->line,node->column);
        argument->a = node->rhsReference;
        argument->a->integer = RangeNameRead;
        node->rhsReference = NULL;
        node->typeName = NULL;
        rangeNodeAppend(vm->arena,node,argument);
    }
    if (node->kind != RangeNodeName || node->integer != RangeNameRead || node->generics || (node->flags & ~RangeFlagEarlier)) return;
    RangeNode *rule = selectedLiteralRule(vm,node,node->name);
    if (!rule) return;
    if (rule->literalDefault->kind != RangeNodeEnum)
        fail(vm,node,"the literal '%s' names a case, and macro '%s' selects %s, which is not an enum",node->name,rule->name,rule->literalDefault->name);
    node->kind = RangeNodeCase;
    node->flags = 0;
    node->resolvedType = rule->literalDefault;
}

void resolveLiteralDefaults(Resolver *vm, RangeNode *node)
{
    if (!node) return;
    readLiteralWord(vm,node);
    if (node->kind == RangeNodeInteger || node->kind == RangeNodeFloat || node->kind == RangeNodeString) {
        RangeNode *selected = selectedLiteralRule(vm,node,node->kind == RangeNodeString ? stringSpelling(vm,node) : node->name);
        node->resolvedDeclaration = selected;
        node->resolvedType = selected ? selected->literalDefault : NULL;
    }
    resolveLiteralDefaults(vm,node->a); resolveLiteralDefaults(vm,node->b);
    resolveLiteralDefaults(vm,node->c); resolveLiteralDefaults(vm,node->generics);
    resolveLiteralDefaults(vm,node->annotations); resolveLiteralDefaults(vm,node->rhsReference);
    for (size_t i = 0; i < node->itemCount; ++i) resolveLiteralDefaults(vm,node->items[i]);
}

int matchLiteralRule(RangeArena *arena, RangeNode **units, size_t count,
    const char *name, const char *input, int *matched, char *error, size_t errorSize)
{
    if (!resolveGraphApplications(arena,units,count,error,errorSize)) return 0;
    Resolver *vm = calloc(1,sizeof(*vm));
    if (!vm) { snprintf(error,errorSize,"cannot allocate literal matcher"); return 0; }
    vm->arena=arena; vm->units=units; vm->count=count; vm->error=error; vm->errorSize=errorSize;
    int ok = 0;
    if (setjmp(vm->failure) == 0) {
        RangeNode *macro = NULL;
        for (size_t u = 0; u < count; ++u) for (size_t i = 0; i < units[u]->itemCount; ++i) {
            RangeNode *node = units[u]->items[i];
            if (node->kind != RangeNodeMacro || !same(node->name,name) || !node->literalPattern) continue;
            if (macro) fail(vm,node,"ambiguous literal macro '%s'",name);
            macro = node;
        }
        if (!macro || !macro->literalPattern) fail(vm,macro,"macro '%s' has no literal rule",name);
        *matched = literalMatch(vm,macro,macro->literalPattern,input);
        ok = 1;
    }
    free(vm);
    return ok;
}

/* The constructs and enums enclosing `node`, innermost first. */
int enclosing(RangeNode *within, RangeNode *node, RangeNode **chain, size_t *count, size_t capacity)
{
    for (size_t i = 0; i < within->itemCount; ++i) {
        RangeNode *item = within->items[i];
        if (item == node) return 1;
        if (item->kind != RangeNodeConstruct && item->kind != RangeNodeEnum) continue;
        if (enclosing(item,node,chain,count,capacity)) {
            if (*count < capacity) chain[(*count)++] = item;
            return 1;
        }
    }
    return 0;
}

/* The construct or enum a written type names, seen from `from`: a scope's own
 * name, its type parameters, and its nested types, from the innermost scope
 * out, then the program's top-level declarations. A type parameter names no
 * declaration; `T?` names the declaration applying @optional. */
static RangeNode *namedDeclaration(Resolver *vm, RangeNode *from, const char *name, int flags,
                                   RangeNode *at, const char *what)
{
    if (!name || !*name || (flags & (RangeFlagMacroType | RangeFlagMany))) return NULL;
    RangeNode *found = NULL;
    if (flags & RangeFlagOptional) {
        for (size_t u = 0; u < vm->count; ++u) for (size_t i = 0; i < vm->units[u]->itemCount; ++i) {
            RangeNode *candidate = vm->units[u]->items[i];
            if ((candidate->kind != RangeNodeConstruct && candidate->kind != RangeNodeEnum)
                || !appliesBuiltin(candidate,"optional")) continue;
            if (found) return NULL; /* reported where the type is checked */
            found = candidate;
        }
        return found;
    }
    const char *dot = strchr(name,'.');
    size_t length = dot ? (size_t)(dot - name) : strlen(name);
    RangeNode *chain[32];
    size_t count = 0;
    if (from) {
        chain[count++] = from;
        for (size_t u = 0; u < vm->count; ++u) if (enclosing(vm->units[u],from,chain,&count,32)) break;
    }
    for (size_t i = 0; i < count && !found; ++i) {
        RangeNode *scope = chain[i];
        if ((scope->kind == RangeNodeConstruct || scope->kind == RangeNodeEnum) && scope->name
            && !strncmp(scope->name,name,length) && !scope->name[length]) { found = scope; break; }
        for (size_t j = 0; scope->generics && j < scope->generics->itemCount; ++j) {
            RangeNode *generic = scope->generics->items[j];
            if (generic->kind == RangeNodeTypeParameter && generic->name
                && !strncmp(generic->name,name,length) && !generic->name[length]) return NULL;
        }
        found = nestedDeclaration(scope,name,length);
    }
    for (size_t u = 0; u < vm->count && !found; ++u) for (size_t i = 0; i < vm->units[u]->itemCount; ++i) {
        RangeNode *candidate = vm->units[u]->items[i];
        if ((candidate->kind != RangeNodeConstruct && candidate->kind != RangeNodeEnum) || !candidate->name
            || strncmp(candidate->name,name,length) || candidate->name[length]) continue;
        for (size_t v = u, k = i + 1; v < vm->count; ++v, k = 0) for (; k < vm->units[v]->itemCount; ++k) {
            RangeNode *other = vm->units[v]->items[k];
            if ((other->kind == RangeNodeConstruct || other->kind == RangeNodeEnum) && other->name
                && !strncmp(other->name,name,length) && !other->name[length])
                fail(vm,at,"ambiguous %s '%s'",what,name);
        }
        found = candidate;
        break;
    }
    while (found && dot) {
        const char *next = strchr(dot + 1,'.');
        found = nestedDeclaration(found,dot + 1,next ? (size_t)(next - dot - 1) : strlen(dot + 1));
        dot = next;
    }
    return found;
}

/* Whether a value named `name` is in reach of a function: a member of an
 * owner, or a value parameter of the function's or an owner's generics. */
static int valueInReach(const RangeNode *function, const char *name)
{
    for (const RangeNode *scope = function; scope; scope = scope->owner) {
        for (size_t i = 0; scope->generics && i < scope->generics->itemCount; ++i) {
            const RangeNode *generic = scope->generics->items[i];
            if (generic->kind != RangeNodeTypeParameter && generic->name && !strcmp(generic->name,name)) return 1;
        }
        if (scope == function) continue;
        for (size_t i = 0; i < scope->itemCount; ++i)
            if (rangeNodeDeclaresValue(scope->items[i]->kind) && scope->items[i]->name && !strcmp(scope->items[i]->name,name)) return 1;
    }
    return 0;
}

/* `let copy: width` at a function's top is written as an open slot is,
 * `let text: String`. The parser reads both as a slot; here, where the
 * members and the literal words are known, a slot whose type names a value in
 * reach goes back into the body as the copy it is, at the line it stood on. */
static void settleOpenSlots(Resolver *vm, RangeNode *function)
{
    size_t kept = 0, returned = 0;
    for (size_t i = 0; i < function->itemCount; ++i) {
        RangeNode *slot = function->items[i];
        const char *written = slot->kind == RangeNodeParameter && (slot->flags & RangeFlagOpen) && slot->b ? slot->b->name : NULL;
        const char *dot = written ? strchr(written,'.') : NULL;
        /* A path is a slot when it names a nested type; a bare name is one
         * unless it names a value or is a literal word, as `true` is. */
        if (!written || !function->a
            || (dot ? namedDeclaration(vm,function,written,0,slot->b,"slot type") != NULL
                    : !valueInReach(function,written) && !selectedLiteralRule(vm,slot,written))) {
            function->items[kept++] = slot;
            continue;
        }
        RangeNode *copy = rangeNodeCreate(vm->arena,RangeNodeLet,slot->path,slot->line,slot->column);
        copy->name = slot->name;
        if (dot) {
            RangeNode *read = NULL;
            for (const char *part = written; part; ) {
                const char *end = strchr(part,'.');
                size_t size = end ? (size_t)(end - part) : strlen(part);
                RangeNode *next = rangeNodeCreate(vm->arena,read ? RangeNodeMemberAccess : RangeNodeName,slot->path,slot->b->line,slot->b->column);
                next->name = rangeArenaIntern(vm->arena,part,size);
                next->a = read;
                read = next;
                part = end ? end + 1 : NULL;
            }
            RangeNode *argument = rangeNodeCreate(vm->arena,RangeNodeArgument,slot->path,slot->b->line,slot->b->column);
            argument->a = read;
            rangeNodeAppend(vm->arena,copy,argument);
        } else {
            copy->typeName = written;
            copy->rhsReference = slot->b;
        }
        copy->rhsStart = slot->rhsStart;
        copy->rhsEnd = slot->rhsEnd;
        copy->annotations = slot->c;
        RangeNode *body = function->a;
        size_t at = (size_t)slot->integer + returned++;
        if (at > body->itemCount) at = body->itemCount;
        rangeNodeAppend(vm->arena,body,copy);
        for (size_t j = body->itemCount - 1; j > at; --j) body->items[j] = body->items[j - 1];
        body->items[at] = copy;
    }
    function->itemCount = kept;
}

/* A function's output and parameter types link to the constructs and enums
 * they name, and a method to its owner, without replacing source nodes; the
 * graph exposes them as Function.output, Parameter.type, and
 * Function.receiver. Missing declarations stay unlinked here and are
 * reported where they are checked. */
void resolveSignatureTypes(Resolver *vm, RangeNode *node, RangeNode *owner)
{
    if (!node) return;
    if (node->kind == RangeNodeFunction) {
        if (owner) node->owner = owner;
        settleOpenSlots(vm,node);
        RangeNode *output = node->b;
        if (output && output->kind == RangeNodeName)
            output->resolvedDeclaration = namedDeclaration(vm,node,output->name,output->flags,output,"graph output");
        for (size_t i = 0; i < node->itemCount; ++i) {
            RangeNode *parameter = node->items[i];
            if (parameter->kind == RangeNodeParameter) parameter->owner = node; /* the function a parameter macro's target belongs to */
            if (parameter->kind == RangeNodeParameter && parameter->b && parameter->b->kind == RangeNodeName)
                parameter->b->resolvedDeclaration = namedDeclaration(vm,node,parameter->b->name,parameter->flags,parameter->b,"parameter type");
        }
        return;
    }
    if (node->kind != RangeNodeUnit && node->kind != RangeNodeConstruct && node->kind != RangeNodeEnum) return;
    for (size_t i = 0; i < node->itemCount; ++i)
        resolveSignatureTypes(vm,node->items[i],node->kind == RangeNodeUnit ? NULL : node);
}

/* The type `diagnostic` returns has no values: a call of it never returns.
 * `Never {}` is written as a declaration that holds nothing, which is one
 * value, as Void is; the builtin function's result makes it the declaration
 * with no cases, so every later pass reads it from its cases, as before. */
static void settleNoValues(Resolver *vm)
{
    for (size_t u = 0; u < vm->count; ++u) for (size_t i = 0; i < vm->units[u]->itemCount; ++i) {
        RangeNode *function = vm->units[u]->items[i];
        if (!builtinFunction(function,"diagnostic") || !function->b) continue;
        RangeNode *result = function->b->resolvedDeclaration;
        if (result && result->kind == RangeNodeConstruct && !result->itemCount && !result->generics)
            result->kind = RangeNodeEnum;
    }
}

int resolveGraphApplications(RangeArena *arena, RangeNode **units, size_t count,
                             char *error, size_t errorSize)
{
    Resolver *vm = calloc(1,sizeof(*vm));
    if (!vm) { snprintf(error,errorSize,"cannot allocate graph resolver"); return 0; }
    vm->arena=arena; vm->units=units; vm->count=count; vm->error=error; vm->errorSize=errorSize;
    int ok = 0;
    if (setjmp(vm->failure) == 0) {
        for (size_t u = 0; u < count; ++u) validateGraphShape(vm,units[u],units[u]->source);
        registerGrammarDefinitions(vm);
        registerLiteralRules(vm);
        // Signature types link before macro bindings read them, and again once
        // applications are resolved, which `T?` (the @optional enum) needs.
        for (size_t u = 0; u < count; ++u) resolveSignatureTypes(vm,units[u],NULL);
        for (size_t u = 0; u < count; ++u)
            for (size_t i = 0; i < units[u]->itemCount; ++i) resolveGraphTarget(vm,units[u]->items[i]);
        for (size_t u = 0; u < count; ++u) resolveSignatureTypes(vm,units[u],NULL);
        settleNoValues(vm);
        registerLiteralDefaults(vm);
        // A literal word such as `true` is known only now: a top `let ok: true`
        // read as an open slot settles as the value it is.
        for (size_t u = 0; u < count; ++u) resolveSignatureTypes(vm,units[u],NULL);
        for (size_t u = 0; u < count; ++u) resolveLiteralDefaults(vm,units[u]);
        ok = 1;
    }
    free(vm);
    return ok;
}

/* A splice is a # chain such as #element or #target.name; the whole chain
 * runs at macro time. `#element(…)` and `#target.name(…)` call the spliced
 * name where the code lands: only the name is spliced, since a declaration
 * value has fields and no functions. */
int spliceChain(const RangeNode *node)
{
    while (node && (node->kind == RangeNodeMemberAccess || node->kind == RangeNodeCall)) {
        const RangeNode *callee = node->kind == RangeNodeCall ? node->a : NULL;
        if (callee && (callee->kind == RangeNodeEnvironment
                       || (callee->kind == RangeNodeMemberAccess && callee->a && callee->a->kind == RangeNodeEnvironment
                           && same(callee->a->name,"target")))) return 0;
        node = node->a;
    }
    return node && node->kind == RangeNodeEnvironment;
}

/* `let x: #element` becomes `let x: Element`: a spliced name in a
 * declaration RHS takes the type position, as the parser would place it,
 * with the generic arguments a spliced specialization writes. */
void spliceDeclarationType(RangeNode *copy, const RangeNode *original)
{
    if (!rangeNodeDeclaresValue(copy->kind) || copy->typeName
        || copy->itemCount != 1 || copy->items[0]->kind != RangeNodeArgument
        || !spliceChain(original->items[0]->a) || copy->items[0]->a->kind != RangeNodeName) return;
    RangeNode *reference = copy->items[0]->a;
    copy->typeName = reference->name;
    copy->generics = reference->generics;
    copy->itemCount = 0;
    if (!copy->flags) copy->rhsReference = reference;
}

/* The parameter a trailing closure fills: the function's last function-typed
 * parameter, SIZE_MAX when it has none. */
static size_t trailingParameter(const RangeNode *function)
{
    for (size_t i = function->itemCount; i-- > 0;)
        if (function->items[i]->flags & RangeFlagFunction) return i;
    return SIZE_MAX;
}

/* An argument fits a parameter by its label, or, written as a trailing
 * closure, `xs.filter { m in … }`, by being the last function-typed one. */
int argumentFits(const RangeNode *argument, const RangeNode *function, size_t index)
{
    if (same(argument->name,function->items[index]->name)) return 1;
    return !argument->name && (argument->flags & RangeFlagImplicit) && trailingParameter(function) == index;
}

/* The top line of a function's body that declares `name`: a let, state or
 * derived value; NULL when none does or the function has no body. */
RangeNode *functionLine(const RangeNode *function, const char *name)
{
    const RangeNode *body = function && function->kind == RangeNodeFunction
        && !(function->flags & (RangeFlagBuiltin | RangeFlagExtern)) ? function->a : NULL;
    for (size_t i = 0; body && name && i < body->itemCount; ++i)
        if (rangeNodeDeclaresValue(body->items[i]->kind) && body->items[i]->name && !strcmp(body->items[i]->name,name))
            return body->items[i];
    return NULL;
}

/* A top line `let name: value`: a default a call may replace. */
int filledLet(const RangeNode *function, const RangeNode *line)
{
    return line && line->kind == RangeNodeLet && (line->typeName || line->itemCount) && functionLine(function,line->name) == line;
}

/* The place of a filled let among its function's filled lets, in line order. */
size_t filledIndex(const RangeNode *function, const RangeNode *let)
{
    size_t index = 0;
    for (size_t i = 0; i < function->a->itemCount && function->a->items[i] != let; ++i)
        index += filledLet(function,function->a->items[i]);
    return index;
}

/* Whether line `a` stands before line `b` in the source. */
int lineBefore(const RangeNode *a, const RangeNode *b)
{
    return a->line < b->line || (a->line == b->line && a->column < b->column);
}

/* What each argument of a call fills, in the call's order: the filled let
 * its label names, which it replaces, or else the next open slot (NULL past
 * the last). Typing checked that the order is the order of the lines, and
 * refused a label naming a state or derived line, which is given here. */
void callInputs(const RangeNode *function, const RangeNode *call, RangeNode **inputs)
{
    size_t k = 0;
    for (size_t i = 0; i < call->itemCount; ++i) {
        const char *label = call->items[i]->name;
        int slot = 0;
        for (size_t j = 0; label && j < function->itemCount && !slot; ++j) slot = function->items[j]->name && !strcmp(function->items[j]->name,label);
        RangeNode *line = label && !slot ? functionLine(function,label) : NULL;
        if (filledLet(function,line) || (line && line->kind != RangeNodeLet)) inputs[i] = line; /* a state or derived line: refused */
        else inputs[i] = k < function->itemCount ? function->items[k++] : NULL;
    }
}

/* The function a construct or enum declares with @insertion, which C calls to
 * build a reflection list; *count is how many it declares. The role, not a
 * name, selects it. */
RangeNode *insertionFunction(const RangeNode *declaration, size_t *count)
{
    RangeNode *found = NULL;
    *count = 0;
    if (declaration && (declaration->kind == RangeNodeConstruct || declaration->kind == RangeNodeEnum))
        for (size_t i = 0; i < declaration->itemCount; ++i)
            if (declaration->items[i]->kind == RangeNodeFunction && appliesBuiltin(declaration->items[i],"insertion")) {
                found = declaration->items[i];
                ++*count;
            }
    return found;
}

void sourceDiagnostic(SourceReport *report, RangeNode *at, int warning,
                      const char *category, const char *format, ...)
{
    char text[768]; va_list args; va_start(args,format);
    vsnprintf(text,sizeof(text),format,args); va_end(args);
    /* Keep every distinct issue and its first location in each source file. */
    for (SourceDiagnostic *d = report->first; d; d = d->next)
        if (d->warning == warning && same(d->category,category) && same(d->message,text)
            && ((!at && !d->at) || (at && d->at && same(at->path,d->at->path)))) {
            ++d->uses;
            return;
        }
    SourceDiagnostic *d = rangeArenaAllocate(report->arena,sizeof(*d));
    *d = (SourceDiagnostic){.at=at,.category=category,.warning=warning,.uses=1,
        .message=rangeArenaIntern(report->arena,text,strlen(text))};
    if (report->last) report->last->next = d;
    else report->first = d;
    report->last = d;
    if (warning == 1) ++report->warnings;
    else if (!warning) ++report->errors;
}

static int sourceDeclaration(RangeNode *node)
{
    return node->kind == RangeNodeConstruct || node->kind == RangeNodeEnum
        || node->kind == RangeNodeFunction || node->kind == RangeNodeMacro
        || rangeNodeDeclaresValue(node->kind) || node->kind == RangeNodeParameter;
}

static int sourceMatches(RangeNode *node, const char *name, int kind)
{
    if (!sourceDeclaration(node) || !same(node->name,name)) return 0;
    if (kind == 1) return node->kind == RangeNodeMacro;
    if (kind == 2) return node->kind == RangeNodeConstruct || node->kind == RangeNodeEnum;
    return node->kind != RangeNodeMacro;
}

/* A method's receiver: an implicit let of the method, made on first use and
 * never found by name. Range has no `self`: members are reached by their bare
 * names, and inside an enum's own functions a case test reads it through the
 * enum's name. The type checker gives it the method's receiver
 * specialization. */
RangeNode *methodReceiver(SourceReport *report, RangeNode *function)
{
    if (!function->receiver) {
        function->receiver = rangeNodeCreate(report->arena,RangeNodeLet,function->path,function->line,function->column);
        function->receiver->name = function->typeName;
    }
    return function->receiver;
}

/* What a file's `import Math` brings in: a function of Math, found by its
 * own name when nothing declared in scope or at the top level has it. The
 * file is the one the name is written in. */
RangeNode *importedFunction(SourceReport *report, const char *path, const char *name)
{
    for (size_t u = 0; path && u < report->count; ++u) {
        RangeNode *unit = report->units[u], *imports = unit->annotations;
        if (!imports || !same(unit->path,path)) continue;
        for (size_t i = 0; i < imports->itemCount; ++i)
            for (size_t v = 0; v < report->count; ++v) for (size_t d = 0; d < report->units[v]->itemCount; ++d) {
                RangeNode *space = report->units[v]->items[d];
                if (space->kind != RangeNodeConstruct || !same(space->name,imports->items[i]->name)) continue;
                for (size_t f = 0; f < space->itemCount; ++f)
                    if (space->items[f]->kind == RangeNodeFunction && same(space->items[f]->name,name)) return space->items[f];
            }
    }
    return NULL;
}

RangeNode *sourceLookup(SourceReport *report, SourceScope *scope,
                        const char *name, int kind)
{
    for (; scope; scope = scope->parent) {
        RangeNode *owner = scope->owner;
        if (!owner) continue;
        // A nested declaration names itself inside its own body.
        if (kind != 1 && (owner->kind == RangeNodeConstruct || owner->kind == RangeNodeEnum) && same(owner->name,name)) return owner;
        if (kind != 1 && owner->generics && same(owner->generics->name,"genericMembers"))
            for (size_t i = 0; i < owner->generics->itemCount; ++i)
                if (same(owner->generics->items[i]->name,name)) return owner->generics->items[i];
        for (size_t i = 0; i < owner->itemCount; ++i) {
            RangeNode *node = owner->items[i];
            if (sourceMatches(node,name,kind)) return node;
        }
    }
    for (size_t u = 0; u < report->count; ++u) for (size_t i = 0; i < report->units[u]->itemCount; ++i) {
        RangeNode *node = report->units[u]->items[i];
        if (sourceMatches(node,name,kind)) return node;
    }
    return NULL;
}

/* A name read to the left of the case test that binds it: what it names
 * outside that condition's bindings. */
RangeNode *nameLookup(SourceReport *report, SourceScope *scope, const RangeNode *name)
{
    if (name->flags & RangeFlagEarlier)
        for (SourceScope *outer = scope; outer; outer = outer->parent)
            if (outer->owner && outer->owner->kind == RangeNodeBlock && same(outer->owner->name,"bindings")
                && bindingNamed(outer->owner,name->name))
                return sourceLookup(report,outer->parent,name->name,0);
    return sourceLookup(report,scope,name->name,0);
}

/* A declaration nested in a construct or an enum. */
RangeNode *nestedDeclaration(RangeNode *owner, const char *name, size_t length)
{
    for (size_t i = 0; owner && i < owner->itemCount; ++i) {
        RangeNode *item = owner->items[i];
        if ((item->kind == RangeNodeConstruct || item->kind == RangeNodeEnum) && item->name
            && !strncmp(item->name,name,length) && !item->name[length]) return item;
    }
    return NULL;
}

/* `Outer.Inner` names Inner through its owner; the first name resolves in scope. */
RangeNode *dottedLookup(SourceReport *report, SourceScope *scope, const char *name, int kind)
{
    const char *dot = strchr(name,'.');
    if (!dot) return sourceLookup(report,scope,name,kind);
    RangeNode *owner = sourceLookup(report,scope,rangeArenaIntern(report->arena,name,(size_t)(dot - name)),2);
    while (owner && dot) {
        const char *next = strchr(dot + 1,'.');
        owner = nestedDeclaration(owner,dot + 1,next ? (size_t)(next - dot - 1) : strlen(dot + 1));
        dot = next;
    }
    return owner;
}

/* A type path in an expression: Light, Outer.Inner. A value of the same name
 * shadows the type, as it does for a bare name. */
RangeNode *typePath(SourceReport *report, SourceScope *scope, RangeNode *expr)
{
    if (!expr) return NULL;
    if (expr->kind == RangeNodeName) {
        RangeNode *declaration = sourceLookup(report,scope,expr->name,0);
        return declaration && (declaration->kind == RangeNodeConstruct || declaration->kind == RangeNodeEnum) ? declaration : NULL;
    }
    if (expr->kind != RangeNodeMemberAccess || expr->generics) return NULL;
    RangeNode *owner = typePath(report,scope,expr->a);
    return owner ? nestedDeclaration(owner,expr->name,strlen(expr->name)) : NULL;
}

const char *typePathText(SourceReport *report, RangeNode *expr)
{
    if (expr->kind == RangeNodeName) return expr->name;
    const char *owner = typePathText(report,expr->a);
    size_t length = strlen(owner) + strlen(expr->name) + 2;
    char *text = rangeArenaAllocate(report->arena,length);
    snprintf(text,length,"%s.%s",owner,expr->name);
    return text;
}

/* `let inner: Outer.Inner` parses as an expression; a path that names a
 * nested type is that type in the type position: a requirement, not a value. */
int requiredPath(SourceReport *report, SourceScope *scope, RangeNode *node)
{
    return rangeNodeDeclaresValue(node->kind) && !node->typeName && node->itemCount == 1 && node->items[0]->a
        && node->items[0]->a->kind == RangeNodeMemberAccess && typePath(report,scope,node->items[0]->a);
}

static RangeNode *sourceReference(SourceReport *report, SourceScope *scope,
                                  RangeNode *at, const char *name, int kind)
{
    if (!name || !*name) return NULL;
    if (kind != 1 && strchr(name,'.')) {
        RangeNode *nested = dottedLookup(report,scope,name,kind);
        if (!nested) sourceDiagnostic(report,at,0,"undeclared","no declaration for '%s' in the loaded sources",name);
        return nested;
    }
    RangeNode *declaration = sourceLookup(report,scope,name,kind);
    if (!declaration && !kind) declaration = importedFunction(report,at->path,name);
    if (!declaration) {
        if (kind != 1 && rangeGraphType(report->arena,name))
            sourceDiagnostic(report,at,0,"undeclared","'%s' has a C graph shape but no Range declaration",name);
        else sourceDiagnostic(report,at,0,"undeclared","no declaration for %s'%s' in the loaded sources",kind == 1 ? "macro " : "",name);
    }
    return declaration;
}

/* Whether `name` is a list field of some reflection shape, such as cases. */
static int reflectionList(RangeArena *arena, const char *name)
{
    for (size_t i = 0; name && i < arena->graphTypes->itemCount; ++i) {
        RangeNode *field = rangeGraphField(arena->graphTypes->items[i],name);
        if (field && (field->flags & RangeFlagMany)) return 1;
    }
    return 0;
}

static void diagnoseType(SourceReport *report, SourceScope *scope, RangeNode *node)
{
    if (!node) return;
    if ((node->flags & RangeFlagFunction) && node->generics) {
        // (A, B) -> R names its parts; the function type itself is C's.
        sourceDiagnostic(report,node,1,"C-implementation","function types are C's: a parameter typed (A) -> R takes a closure, "
                         "which C compiles inline where the call it is passed to is made; it is never a value");
        for (size_t i = 0; i < node->generics->itemCount; ++i) diagnoseType(report,scope,node->generics->items[i]->a);
        diagnoseType(report,scope,node->generics->a);
        return;
    }
    (void)sourceReference(report,scope,node,node->name,node->flags & RangeFlagMacroType ? 1 : 2);
    diagnoseSourceNode(report,scope,node->generics,0);
    diagnoseType(report,scope,node->a); /* an explicit macro result type */
}

/* A type a constraint names is the same for every use, so no type parameter
 * is in it, alone or as an argument: `Array<A>`. */
static void diagnoseConstraintType(SourceReport *report, SourceScope *scope, RangeNode *type)
{
    if (!type || type->kind != RangeNodeName) return;
    RangeNode *named = sourceLookup(report,scope,type->name,2);
    if (named && named->kind == RangeNodeTypeParameter)
        sourceDiagnostic(report,type,0,"type","a constraint names macro types and declared types; %s is a type parameter",type->name);
    for (size_t i = 0; type->generics && i < type->generics->itemCount; ++i)
        diagnoseConstraintType(report,scope,type->generics->items[i]->a);
}

/* The macro types and declared types a type parameter's constraint names. */
static void diagnoseConstraint(SourceReport *report, SourceScope *scope, RangeNode *constraint)
{
    if (!constraint) return;
    if (constraint->kind == RangeNodeBinary) {
        diagnoseConstraint(report,scope,constraint->a);
        diagnoseConstraint(report,scope,constraint->b);
        return;
    }
    diagnoseType(report,scope,constraint);
    if (!(constraint->flags & RangeFlagMacroType)) diagnoseConstraintType(report,scope,constraint);
}

RangeNode *bindingNamed(const RangeNode *bindings, const char *name)
{
    for (size_t i = 0; bindings && i < bindings->itemCount; ++i)
        if (same(bindings->items[i]->name,name)) return bindings->items[i];
    return NULL;
}

/* Whether a name is read anywhere in the tree, quoted #graph code and
 * interpolations included. A read of a nested binding that shadows the name
 * counts too, so the check never warns about a name that is used. */
static int nameRead(const RangeNode *node, const char *name)
{
    if (!node) return 0;
    if (node->kind == RangeNodeName && same(node->name,name) && !(node->flags & RangeFlagEarlier)) return 1;
    // `let copy: xs` keeps a bare right-hand name in the type position.
    if (rangeNodeDeclaresValue(node->kind) && same(node->typeName,name)) return 1;
    if (nameRead(node->a,name) || nameRead(node->b,name) || nameRead(node->c,name)
        || nameRead(node->generics,name) || nameRead(node->annotations,name)) return 1;
    for (size_t i = 0; i < node->itemCount; ++i) if (nameRead(node->items[i],name)) return 1;
    return 0;
}

/* A name a pattern binds is read by some row's condition or by the arm's
 * body; every row of an arm binds the same names, so a read in any of them
 * uses the name. Native code and macros alike. */
static void diagnoseUnusedBindings(SourceReport *report, RangeNode *arm)
{
    for (size_t i = 0; i < arm->itemCount; ++i) {
        RangeNode *bindings = arm->items[i]->c;
        for (size_t k = 0; bindings && k < bindings->itemCount; ++k) {
            if (bindings->items[k]->flags & RangeFlagImplicit) continue;
            const char *name = bindings->items[k]->name;
            int seen = 0, used = nameRead(arm->a,name) || nameRead(arm->b,name);
            for (size_t j = 0; j < i && !seen; ++j) seen = bindingNamed(arm->items[j]->c,name) != NULL;
            for (size_t j = 0; j < arm->itemCount && !used; ++j) used = nameRead(arm->items[j]->b,name);
            if (!seen && !used)
                sourceDiagnostic(report,bindings->items[k],1,"unused",
                    "'%s' is bound but never used; write the pattern without 'let %s'",name,name);
        }
    }
}

static void diagnoseDuplicate(SourceReport *, RangeNode *, RangeNode *, const char *);

/* `import Math` names a top-level declaration that holds nothing, whose
 * functions the file then calls by their own names. */
static void diagnoseImport(SourceReport *report, RangeNode *imported)
{
    RangeNode *space = NULL;
    for (size_t u = 0; u < report->count && !space; ++u)
        for (size_t i = 0; i < report->units[u]->itemCount && !space; ++i) {
            RangeNode *item = report->units[u]->items[i];
            if (item->kind == RangeNodeConstruct && same(item->name,imported->name)) space = item;
        }
    if (!space) { sourceDiagnostic(report,imported,0,"undeclared","no declaration for '%s' to import",imported->name); return; }
    for (size_t i = 0; i < space->itemCount; ++i)
        if (rangeNodeDeclaresValue(space->items[i]->kind) || space->generics) {
            sourceDiagnostic(report,imported,0,"type","'%s' holds values; only a declaration that holds nothing is imported",imported->name);
            return;
        }
}

void diagnoseSourceNode(SourceReport *report, SourceScope *scope, RangeNode *node, int metadata)
{
    if (!node) return;
    switch (node->kind) {
    case RangeNodeUnit: case RangeNodeBlock: {
        for (size_t i = 0; node->kind == RangeNodeUnit && node->annotations && i < node->annotations->itemCount; ++i)
            diagnoseImport(report,node->annotations->items[i]);
        SourceScope block = {.owner=node,.parent=scope,.meta=scope && scope->meta};
        for (size_t i = 0; i < node->itemCount; ++i) {
            RangeNode *item = node->items[i];
            // A block declares a name once, as a construct does.
            for (size_t j = 0; node->kind == RangeNodeBlock && rangeNodeDeclaresValue(item->kind) && j < i; ++j)
                if (rangeNodeDeclaresValue(node->items[j]->kind) && same(node->items[j]->name,item->name)) {
                    diagnoseDuplicate(report,node->items[j],item,"this block");
                    break;
                }
            diagnoseSourceNode(report,&block,item,metadata);
        }
        return;
    }
    case RangeNodeConstruct: case RangeNodeEnum: case RangeNodeFunction: case RangeNodeMacro: {
        if (node->kind == RangeNodeMacro && (node->found & RangeFlagTyped)) return; /* diagnosed as it was typed, when first applied */
        SourceScope declaration = {.owner=node,.parent=scope,.meta=(scope && scope->meta) || node->kind == RangeNodeMacro};
        if (node->kind == RangeNodeFunction)
            (void)sourceReference(report,scope,node,node->typeName,2);
        if (node->kind == RangeNodeFunction || node->kind == RangeNodeMacro) diagnoseType(report,&declaration,node->b);
        // An @environment thing always exists, made with its defaults.
        for (size_t i = 0; node->kind == RangeNodeConstruct && (node->flags & RangeFlagEnvironment) && i < node->itemCount; ++i) {
            RangeNode *member = node->items[i];
            if ((member->kind == RangeNodeLet || member->kind == RangeNodeState || member->kind == RangeNodeBinding)
                && !member->a && !member->itemCount && !(member->flags & (RangeFlagApplication | RangeFlagOptional))) {
                sourceDiagnostic(report,member,0,"type","every member of the @environment thing '%s' needs a default",node->name);
                break;
            }
        }
        if (node->kind == RangeNodeConstruct && scalarDeclaration(node))
            sourceDiagnostic(report,node,1,"C-implementation","%s made from a value of another number type converts it in C, "
                             "trapping when the value does not fit or has no exact %s",node->name,node->name);
        if (macroBuiltin(node,"many"))
            sourceDiagnostic(report,node,1,"C-implementation","@many storage is a C heap block of copy-on-write slots, allocated through libSystem and freed when its last reference ends");
        else if (macroBuiltin(node,"optional")) {
            sourceDiagnostic(report,node,1,"C-implementation","'?' sugar resolves to the enum applying @optional, and 'for … in' unwraps its payload case, in C");
            sourceDiagnostic(report,node,1,"C-implementation","a value of T where T? is expected becomes the payload case holding it, in C");
        }
        else if (macroBuiltin(node,"iteration")) {
            sourceDiagnostic(report,node,1,"C-implementation","'for … in' calls the function applying @iteration at positions 0, 1, 2, … until it returns absence; C writes the loop");
            sourceDiagnostic(report,node,1,"C-implementation","the @iteration law (one per type, one Int parameter, an optional result) is checked in C");
        }
        else if (macroBuiltin(node,"insertion")) {
            sourceDiagnostic(report,node,1,"C-implementation","C builds each reflection list by calling the function applying @insertion on its collection once per declaration");
            sourceDiagnostic(report,node,1,"C-implementation","the @insertion law (at most one per type, one parameter of the element its @iteration function yields) is checked in C");
        }
        else if (macroBuiltin(node,"narrows"))
            sourceDiagnostic(report,node,1,"C-implementation","@narrows is checked and applied in C: at each call, C fills the type "
                             "parameter it names with what a true result of the closure written there narrows the closure's parameter to, "
                             "and a call of the parameter in a condition narrows its argument to that type");
        else if (macroBuiltin(node,"main"))
            sourceDiagnostic(report,node,1,"C-implementation","the block applying @main is the program's entry: C runs it at start and exits with the Int it returns, 0 when it returns nothing");
        else if (macroBuiltin(node,"default"))
            sourceDiagnostic(report,node,1,"C-implementation","C reads a literal as the construct applying @default when nothing gives it a type, "
                             "and as the expected type when that type applies a literal macro whose rule matches it");
        else if (gpuMacro(node))
            sourceDiagnostic(report,node,1,"C-implementation","@%s is read by C's pass that checks GPU code and writes it in the "
                             "Metal Shading Language",node->name);
        else if (macroBuiltin(node,"specializes"))
            sourceDiagnostic(report,node,1,"C-implementation","C copies a construct that a macro applying @specializes shapes, once for "
                             "each set of integers written for its value generics, before anything resolves; each copy runs its macros "
                             "as its own declaration");
        else if (macroBuiltin(node,"environment"))
            sourceDiagnostic(report,node,1,"C-implementation","C marks a construct applying @environment as it parses it, checks that "
                             "every member has a default, and marks each member of its type a provider");
        else if (macroBuiltin(node,"interval"))
            sourceDiagnostic(report,node,1,"C-implementation","'a..<b' resolves to the construct applying @interval, constructed with lower: a, upper: b, in C");
        else if (node->kind == RangeNodeMacro && node->c && !macroBuiltin(node,"literal"))
            for (size_t i = 0; i < node->c->itemCount; ++i)
                if (same(node->c->items[i]->name,"builtin"))
                    sourceDiagnostic(report,node,0,"not-implemented","no C primitive is implemented for builtin macro '%s'",node->name);
        /* A construct's imports name nothing C looks up: they are what the
         * macros applied to it read, as @project's name folders. One applying
         * no macro has nothing that reads them. */
        if (node->kind == RangeNodeConstruct && node->annotations && node->annotations->itemCount
            && (!node->c || !node->c->itemCount))
            sourceDiagnostic(report,node->annotations->items[0],0,"undeclared","%s imports '%s' and applies no macro "
                             "that reads it; a file imports at its top level",node->name,node->annotations->items[0]->name);
        diagnoseSourceNode(report,&declaration,node->generics,0);
        diagnoseSourceNode(report,scope,node->c,0);
        for (size_t i = 0; i < node->itemCount; ++i) diagnoseSourceNode(report,&declaration,node->items[i],0);
        diagnoseSourceNode(report,&declaration,node->a,0);
        return;
    }
    case RangeNodeParameter:
        // The parameter holds its written type's flags: `let type: @nominal` names a macro type.
        if ((node->flags & RangeFlagMacroType) && node->b) {
            (void)sourceReference(report,scope,node->b,node->b->name,1);
            diagnoseSourceNode(report,scope,node->b->generics,0);
        } else diagnoseType(report,scope,node->b);
        break;
    case RangeNodeLet: case RangeNodeState: case RangeNodeDerived: case RangeNodeBinding: {
        // `let xs: filled<size: 3>(value: 1)` calls a generic function; `let
        // xs: Array<Int>` names a type.
        RangeNode *typed = sourceReference(report,scope,node,node->typeName,
            node->flags & RangeFlagMacroType ? 1
            : node->environment ? 2
            : (node->flags & RangeFlagApplication) && !(node->flags & RangeFlagOptional) ? 0
            : node->generics || (node->flags & RangeFlagOptional) ? 2 : 0);
        // `@environment spacing: Spacing` reads a construct marked @environment.
        if (node->environment && typed && !(typed->kind == RangeNodeConstruct && (typed->flags & RangeFlagEnvironment)))
            sourceDiagnostic(report,node,0,"type","'%s' is not an @environment thing; mark it @environment",node->typeName);
        // A type path is a requirement, recorded beside the declaration; it is not read as a value.
        if (requiredPath(report,scope,node)) {
            node->found |= RangeFlagRequired;
            return;
        }
        break;
    }
    case RangeNodeName:
        if (node->flags & RangeFlagEarlier) {
            if (!nameLookup(report,scope,node))
                sourceDiagnostic(report,node,0,"undeclared","no declaration for '%s' here; the case test that binds it is to its right",node->name);
            break;
        }
        (void)sourceReference(report,scope,node,node->name,node->flags & RangeFlagMacroType ? 1 : 0);
        break;
    case RangeNodeMemberAccess:
        /* Runtime member access is typed later. */
        if (scope && scope->meta && reflectionList(report->arena,node->name))
            sourceDiagnostic(report,node,1,"C-implementation","'.%s' is a reflection list: C builds the collection its grammar field declares by calling that collection's @insertion function for each declaration",node->name);
        break;
    case RangeNodeAttribute: {
        if (same(node->name,"builtin") || same(node->name,"extern")) {
            metadata = 1; /* compiler metadata still contains source expressions */
            break;
        }
        if (node->name) {
            RangeNode *macro = sourceReference(report,scope,node,node->name,1);
            if (node->resolvedDeclaration) macro = node->resolvedDeclaration;
            metadata = macroBuiltin(macro,"literal");
        }
        break;
    }
    case RangeNodeInteger:
        if (!metadata) sourceDiagnostic(report,node,1,"C-implementation",
            "numeric literal values use C signed 64-bit storage; Range literal materialization is not implemented");
        break;
    case RangeNodeFloat:
        if (!metadata) sourceDiagnostic(report,node,1,"C-implementation",
            "float literal values are read by C as the nearest value of their width; Range literal materialization is not implemented");
        break;
    case RangeNodeString:
        if (!metadata) sourceDiagnostic(report,node,1,"C-implementation",
            "string literal values are supplied by C; Range literal materialization is not implemented");
        break;
    case RangeNodeUnary: case RangeNodeBinary:
        if (node->kind == RangeNodeBinary && same(node->name,"..<")) break; /* the @interval sugar */
        // An operator calls the function its operand's type declares, at run
        // time and at macro time alike; only the grammar of operators is C's.
        if (node->kind == RangeNodeBinary)
            sourceDiagnostic(report,node,1,"C-implementation",
                "operator precedence and associativity are fixed in the C parser: prefix '!' and '-', arithmetic, comparisons, '&', then '|'; Range does not declare them yet");
        break;
    case RangeNodeTypeParameter:
        diagnoseConstraint(report,scope,node->a);
        diagnoseType(report,scope,node->b);
        return;
    case RangeNodeEmission: case RangeNodeExtension:
        return; /* quoted and extension code is checked where it lands */
    case RangeNodeSwitchCase: {
        // A row's condition sees that row's bindings; the arm's body sees the
        // first row's, which every row binds.
        for (size_t i = 0; i < node->itemCount; ++i) {
            RangeNode *row = node->items[i];
            diagnoseSourceNode(report,scope,row,metadata);
            SourceScope own = {.owner=row->c ? row->c : node,.parent=scope,.meta=scope && scope->meta};
            diagnoseSourceNode(report,&own,row->b,metadata);
        }
        SourceScope bound = {.owner=node->c ? node->c : node,.parent=scope,.meta=scope && scope->meta};
        diagnoseSourceNode(report,&bound,node->a,metadata);
        diagnoseSourceNode(report,&bound,node->b,metadata);
        diagnoseUnusedBindings(report,node);
        return;
    }
    case RangeNodePattern:
        diagnoseSourceNode(report,scope,node->a,metadata);
        for (size_t i = 0; i < node->itemCount; ++i) diagnoseSourceNode(report,scope,node->items[i],metadata);
        return;
    case RangeNodeClosure: {
        // Its parameters name values in its body; it sees the names where it
        // is written. The body's switch read as an expression, its b, has the
        // same names, so the statements alone are checked.
        SourceScope own = {.owner=node,.parent=scope,.meta=scope && scope->meta};
        if (!(scope && scope->meta))
            sourceDiagnostic(report,node,1,"C-implementation","a closure is compiled by C inline, where the call it is passed to "
                             "is made, and runs only during that call");
        else sourceDiagnostic(report,node,1,"C-implementation","a compile-time closure is run by C's evaluator while the call it is passed to runs");
        diagnoseSourceNode(report,&own,node->a,metadata);
        return;
    }
    default: break;
    }
    diagnoseSourceNode(report,scope,node->a,metadata);
    if (node->kind != RangeNodeParameter) diagnoseSourceNode(report,scope,node->b,metadata);
    diagnoseSourceNode(report,scope,node->c,metadata);
    diagnoseSourceNode(report,scope,node->generics,0);
    diagnoseSourceNode(report,scope,node->annotations,0);
    for (size_t i = 0; i < node->itemCount; ++i) diagnoseSourceNode(report,scope,node->items[i],metadata);
    /* rhsReference aliases the already checked member/local type-position name. */
}

void writeSourceDiagnostics(SourceReport *report, FILE *output)
{
    for (SourceDiagnostic *d = report->first; d; d = d->next) {
        if (report->quiet && d->warning && !strcmp(d->category,"C-implementation")) continue;
        if (d->at) fprintf(output,"%s:%d:%d: ",d->at->path,d->at->line,d->at->column);
        else fputs("compiler: ",output);
        fprintf(output,"%s[%s]: %s",d->warning == 2 ? "note" : d->warning ? "warning" : "error",d->category,d->message);
        if (d->uses > 1) fprintf(output," (%zu uses in this source)",d->uses);
        fputc('\n',output);
    }
}

/* The ordinary rule: one declaration per name in a scope, however it arrived.
 * Functions and macros are exempt because they overload. */
static void diagnoseDuplicate(SourceReport *report, RangeNode *first, RangeNode *second, const char *scope)
{
    // Emitted declarations are reported at the application that produced them.
    char origin[512];
    RangeNode *source = first->emittedBy;
    if (source) snprintf(origin,sizeof(origin),"first emitted by @%s at %s:%d",source->name,source->path,source->line);
    else snprintf(origin,sizeof(origin),"first declared at %s:%d",first->path,first->line);
    source = second->emittedBy;
    if (source) sourceDiagnostic(report,source,0,"duplicate",
        "@%s emits '%s', which is declared more than once in %s; %s",
        source->name,second->name,scope,origin);
    else sourceDiagnostic(report,second,0,"duplicate",
        "'%s' is declared more than once in %s; %s",second->name,scope,origin);
}

static int scopeDeclaration(const RangeNode *node)
{
    return rangeNodeDeclaresValue(node->kind) || node->kind == RangeNodeConstruct || node->kind == RangeNodeEnum
        || node->kind == RangeNodeEnumCase;
}

static void diagnoseDuplicateMembers(SourceReport *report, RangeNode *construct)
{
    for (size_t i = 0; i < construct->itemCount; ++i) {
        RangeNode *item = construct->items[i];
        if (!scopeDeclaration(item) || !item->name) continue;
        for (size_t j = 0; j < i; ++j)
            if (scopeDeclaration(construct->items[j]) && same(construct->items[j]->name,item->name)) {
                diagnoseDuplicate(report,construct->items[j],item,construct->name);
                break;
            }
        if (item->kind == RangeNodeConstruct || item->kind == RangeNodeEnum || item->kind == RangeNodeEnumCase)
            diagnoseDuplicateMembers(report,item);
    }
}

/* Builtin functions are C primitives selected by name. resize, read and
 * write act on their construct's @many member, so that construct needs
 * exactly one. */
int slotPrimitive(const RangeNode *function)
{
    return same(function->name,"resize") || same(function->name,"read") || same(function->name,"write");
}

int appliesBuiltin(const RangeNode *node, const char *name)
{
    if (node->c) for (size_t i = 0; i < node->c->itemCount; ++i)
        if (macroBuiltin(node->c->items[i]->resolvedDeclaration,name)) return 1;
    return 0;
}

/* Builtin operators are C primitives selected by the operator and by the
 * owner's layout: integer arithmetic and comparison on a scalar,
 * joining on bytes, and on an enum without payloads (the
 * condition type, which the type checker confirms) negation and the
 * short-circuit `&` and `|`. */
static void diagnoseBuiltinOperator(SourceReport *report, RangeNode *owner, RangeNode *item, int bytes)
{
    const char *op = item->name;
    // A float has no remainder primitive: `%` is not one of its operators.
    int floating = floatDeclaration(owner), scalar = scalarDeclaration(owner) && !(floating && same(op,"%")), payloads = 0;
    for (size_t i = 0; i < owner->itemCount; ++i)
        if (owner->items[i]->kind == RangeNodeEnumCase && owner->items[i]->itemCount) payloads = 1;
    int binary = item->itemCount == 1, prefix = item->itemCount == 0;
    int arithmetic = same(op,"+") || same(op,"-") || same(op,"*") || same(op,"/") || same(op,"%");
    int comparison = same(op,"<") || same(op,">") || same(op,"<=") || same(op,">=");
    int tag = owner->kind == RangeNodeEnum && !payloads;
    if (floating && scalar && binary && arithmetic)
        sourceDiagnostic(report,item,1,"C-implementation","builtin function '%s' is float arithmetic on the scalar in C, trapping when the result is not a number%s",
            op,same(op,"/") ? " and on division by zero" : "");
    else if (floating && scalar && binary && comparison)
        sourceDiagnostic(report,item,1,"C-implementation","builtin function '%s' compares the float in C",op);
    else if (floating && scalar && prefix && same(op,"-"))
        sourceDiagnostic(report,item,1,"C-implementation","builtin prefix '-' negates the float in C");
    else if (scalar && binary && arithmetic)
        sourceDiagnostic(report,item,1,"C-implementation","builtin function '%s' is integer arithmetic on the scalar in C, trapping when the result does not fit%s",
            op,same(op,"/") || same(op,"%") ? " and on division by zero" : "");
    else if (scalar && binary && comparison)
        sourceDiagnostic(report,item,1,"C-implementation","builtin function '%s' compares the scalar in C, signed or not as the specialization declares",op);
    else if (scalar && prefix && same(op,"-"))
        sourceDiagnostic(report,item,1,"C-implementation","builtin prefix '-' negates the scalar in C, trapping when the result does not fit");
    else if (bytes && binary && same(op,"+"))
        sourceDiagnostic(report,item,1,"C-implementation","builtin function '+' joins two values' bytes into a new block in C");
    else if (tag && prefix && same(op,"!"))
        sourceDiagnostic(report,item,1,"C-implementation","builtin prefix '!' swaps the condition type's tags 0 and 1 in C");
    else if (tag && binary && (same(op,"&") || same(op,"|")))
        sourceDiagnostic(report,item,1,"C-implementation","builtin function '%s' is C control flow: the right operand is evaluated only when the left one does not decide the result",op);
    else sourceDiagnostic(report,item,0,"not-implemented","no C primitive is implemented for builtin function '%s' of %s",op,owner->name);
}

/* A builtin member of a grammar declaration that C reads through its field
 * adapter for that kind of node, such as Let's value. */
static int reflectionBuiltin(SourceReport *report, const RangeNode *owner, const RangeNode *member)
{
    RangeNode *shapes = report->arena->graphTypes;
    for (size_t i = 0; shapes && i < shapes->itemCount; ++i)
        if (shapes->items[i]->resolvedDeclaration == owner) return rangeGraphField(shapes->items[i],member->name) != NULL;
    return 0;
}

void diagnoseBuiltinFunctions(SourceReport *report, RangeNode *owner)
{
    size_t slots = 0;
    int bytes = owner->kind == RangeNodeConstruct && bytesDeclaration(owner);
    if (owner->kind == RangeNodeConstruct)
        for (size_t i = 0; i < owner->itemCount; ++i)
            if (rangeNodeDeclaresValue(owner->items[i]->kind) && appliesBuiltin(owner->items[i],"many")) ++slots;
    if (floatDeclaration(owner))
        sourceDiagnostic(report,owner,1,"C-implementation","%s is a float scalar in C, as wide as its generic 'bits' says in each specialization",owner->name);
    else if (scalarDeclaration(owner))
        sourceDiagnostic(report,owner,1,"C-implementation","%s is a scalar in C, as wide as its generic 'bits' and signed as its "
                         "generic 'signed' say in each specialization",owner->name);
    if (bytes)
        sourceDiagnostic(report,owner,1,"C-implementation","%s holds UTF-8 bytes in C: an address, a byte count, and the block "
                         "that owns them",owner->name);
    for (size_t i = 0; i < owner->itemCount; ++i) {
        RangeNode *item = owner->items[i];
        if (item->kind == RangeNodeConstruct || item->kind == RangeNodeEnum) diagnoseBuiltinFunctions(report,item);
        if (builtinMember(item) && reflectionBuiltin(report,owner,item))
            sourceDiagnostic(report,item,1,"C-implementation","builtin member '%s' of %s is C's reflection of the declaration: "
                             "a macro reading it gets what C provides, whose type is known only at macro time",item->name,owner->name);
        else if (builtinMember(item) && bytes && same(item->name,"count"))
            sourceDiagnostic(report,item,1,"C-implementation","builtin member 'count' is the byte count C holds, read in C");
        else if (builtinMember(item))
            sourceDiagnostic(report,item,0,"not-implemented","no C primitive is implemented for builtin member '%s'",item->name);
        if (item->kind != RangeNodeFunction || !(item->flags & RangeFlagBuiltin)) continue;
        if (builtinFunction(item,"print"))
            sourceDiagnostic(report,item,1,"C-implementation","builtin function 'print' writes through libSystem write in C, formatting "
                             "interpolated integers in C; at macro time it writes to the compiler's output");
        else if (builtinFunction(item,"diagnostic"))
            sourceDiagnostic(report,item,1,"C-implementation","builtin function 'diagnostic' writes its located message to standard error "
                             "and exits with status 134 in C; at macro time it fails the application");
        else if (builtinFunction(item,"warning"))
            sourceDiagnostic(report,item,1,"C-implementation","builtin function 'warning' reports a compile-time warning at the "
                             "application through C's diagnostics; in a program it writes its located message, marked a warning, "
                             "to standard error in C and continues");
        else if (builtinFunction(item,"argumentCount") || builtinFunction(item,"argument"))
            sourceDiagnostic(report,item,1,"C-implementation","builtin function '%s' reads what the program was started with "
                             "from libSystem in C; it has no value at macro time",item->name);
        else if (builtinFunction(item,"metalSource"))
            sourceDiagnostic(report,item,1,"C-implementation","builtin function 'metalSource' is the Metal Shading Language text C writes "
                             "for the program's GPU code, held in the executable");
        else if (appliesBuiltin(item,"metal"))
            sourceDiagnostic(report,item,1,"C-implementation","builtin function '%s' is Metal's own: it has a value only in GPU code, "
                             "and C refuses a call of it elsewhere",item->name);
        else if (same(item->name,"="))
            sourceDiagnostic(report,item,1,"C-implementation","builtin function '=' is C's structural comparison: every stored member, or the tag then the payload; it is emitted only for the types a program compares");
        else if (bytes && same(item->name,"byte"))
            sourceDiagnostic(report,item,1,"C-implementation","builtin function 'byte' reads one byte in C, checking the index");
        else if (operatorName(item->name)) diagnoseBuiltinOperator(report,owner,item,bytes);
        else if (!slotPrimitive(item) || owner->kind != RangeNodeConstruct)
            sourceDiagnostic(report,item,0,"not-implemented","no C primitive is implemented for builtin function '%s'",item->name);
        else if (slots != 1)
            sourceDiagnostic(report,item,0,"builtin","builtin function '%s' requires exactly one @many member in %s; found %zu",
                item->name,owner->name,slots);
        else sourceDiagnostic(report,item,1,"C-implementation","builtin function '%s' is implemented in C on @many storage",item->name);
    }
}

void diagnoseDuplicates(SourceReport *report)
{
    for (size_t u = 0; u < report->count; ++u) for (size_t i = 0; i < report->units[u]->itemCount; ++i) {
        RangeNode *item = report->units[u]->items[i];
        if (item->kind == RangeNodeConstruct || item->kind == RangeNodeEnum) diagnoseDuplicateMembers(report,item);
        if (item->kind != RangeNodeConstruct && item->kind != RangeNodeEnum) continue;
        int found = 0;
        for (size_t v = 0; v <= u && !found; ++v)
            for (size_t j = 0; j < (v == u ? i : report->units[v]->itemCount) && !found; ++j) {
                RangeNode *earlier = report->units[v]->items[j];
                if ((earlier->kind == RangeNodeConstruct || earlier->kind == RangeNodeEnum) && same(earlier->name,item->name)) {
                    diagnoseDuplicate(report,earlier,item,"the program");
                    found = 1;
                }
            }
    }
}
