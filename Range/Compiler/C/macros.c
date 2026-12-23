/* Range ran the macros: what they gave is among the sources, each line in
 * what it extends (Landing.range). What a macro says, and what it is given
 * where it is applied, is typed here. */
#define _XOPEN_SOURCE 700
#include "compiler.h"
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

int compilerAttribute(RangeNode *target, RangeNode *attribute)
{
    return same(attribute->name,"builtin")
        || (target->kind == RangeNodeFunction && same(attribute->name,"extern"))
        || isBuiltin(attribute->resolvedDeclaration,BuiltinLiteral)
        || isBuiltin(attribute->resolvedDeclaration,BuiltinDefault);
}

/* Whether a macro writes the whole block it is applied to: `root: #Block`,
 * and not `#Block.fileStem`. */
static int writesBlock(const RangeNode *node)
{
    if (!node) return 0;
    if (node->kind == RangeNodeEnvironment) return same(node->name,"target");
    if ((node->kind != RangeNodeMemberAccess && writesBlock(node->a)) || writesBlock(node->b) || writesBlock(node->c)) return 1;
    for (size_t i = 0; i < node->itemCount; ++i) if (writesBlock(node->items[i])) return 1;
    return 0;
}

/* What is wrong at one application is said, and the others are still read. */
static void guarded(Resolver *vm, void (*step)(Resolver *, RangeNode *), RangeNode *node)
{
    jmp_buf outer;
    memcpy(outer,vm->failure,sizeof(outer));
    if (setjmp(vm->failure) == 0) step(vm,node);
    else sourceDiagnostic(vm->report,NULL,0,"macro-validation","%s",vm->error);
    memcpy(vm->failure,outer,sizeof(outer));
}

/* Range ran it: what is wrong with its body and with what it is given is
 * still said here. */
static void typeApplication(Resolver *vm, RangeNode *attribute)
{
    RangeMacroApplication *app = attribute->macroApplication;
    if (builtinMacro(app->declaration)) return;
    app->splicedBody = writesBlock(app->declaration->a);
    if (typeMacroOnDemand(vm->typer,app)) (void)typeApplicationOnDemand(vm->typer,app);
}

/* @narrows is part of a function's signature: read before any code is typed. */
static void readNarrows(Resolver *vm, RangeNode *attribute)
{
    RangeMacroApplication *app = attribute->macroApplication;
    if (isBuiltin(app->declaration,BuiltinNarrows) && typeApplicationOnDemand(vm->typer,app)) checkNarrows(vm->typer,app);
}

/* Every application on `target` and what is in it. */
static void eachApplication(Resolver *vm, RangeNode *target, void (*step)(Resolver *, RangeNode *))
{
    if (!target->graphType) return;
    for (size_t i = 0; target->c && i < target->c->itemCount; ++i)
        if (!compilerAttribute(target,target->c->items[i]) && target->c->items[i]->macroApplication)
            guarded(vm,step,target->c->items[i]);
    // A function's items are its parameters.
    if (target->kind == RangeNodeConstruct || target->kind == RangeNodeEnum || target->kind == RangeNodeFunction)
        for (size_t i = 0; i < target->itemCount; ++i) eachApplication(vm,target->items[i],step);
}

static void applyMacros(Resolver *vm)
{
    void (*steps[])(Resolver *, RangeNode *) = {readNarrows,typeApplication};
    for (size_t k = 0; k < 2; ++k)
        for (size_t u = 0; u < vm->count; ++u)
            for (size_t i = 0; i < vm->units[u]->itemCount; ++i) eachApplication(vm,vm->units[u]->items[i],steps[k]);
    settleShapes(vm->units,vm->count);
}

/* Types what macros say. The typer returned finishes in typeCheck. */
Typer *diagnoseMacroApplications(SourceReport *report)
{
    Resolver *vm = rangeArenaAllocate(report->arena,sizeof(*vm));
    *vm = (Resolver){.arena=report->arena,.units=report->units,.count=report->count,
        .error=rangeArenaAllocate(report->arena,512),.errorSize=512,.report=report};
    vm->typer = newTyper(report,vm);
    for (size_t u = 0; u < report->count; ++u) noteWritten(vm->typer,report->units[u]);
    if (setjmp(vm->failure) == 0) {
        typerLanguage(vm->typer);
        applyMacros(vm);
    } else sourceDiagnostic(report,NULL,0,"macro-validation","%s",vm->error);
    return vm->typer;
}
