/* #graph emission: macros add ordinary code, which is checked where it lands. */
#define main rangeCompilerMain
#include "../WholeCompiler.c"
#undef main
#include <assert.h>

typedef struct {
    RangeArena arena;
    RangeNode *units[2], *unit;
    SourceReport report;
} Compiled;

/* The text type: the construct string literals select, which holds bytes.
 * Only the language's own sources declare literal rules, so it is read from
 * a path inside Language. */
static const char *const text =
    "@builtin macro literal: Macro { let pattern: Text }; "
    "@literal(pattern: \"\\\".*\\\"\") macro text: Construct {}; "
    "@text construct Text { let value: \"\" }";

/* The compiler's normal order: build the graph, apply macros, resolve names. */
static void compile(Compiled *compiled, const char *source)
{
    rangeArenaInit(&compiled->arena); rangeGraphInitTypes(&compiled->arena);
    char error[512];
    compiled->units[0] = rangeParseUnit(&compiled->arena,RANGE_LANGUAGE_DIR "/Types/Text.range",text,strlen(text),error,sizeof(error));
    compiled->unit = compiled->units[1] = rangeParseUnit(&compiled->arena,"Emission.range",source,strlen(source),error,sizeof(error));
    if (!compiled->units[0] || !compiled->unit) fprintf(stderr,"%s\n",error);
    assert(compiled->units[0] && compiled->unit);
    compiled->report = (SourceReport){.arena=&compiled->arena,.units=compiled->units,.count=2};
    int ok = resolveGraphApplications(&compiled->arena,compiled->units,2,error,sizeof(error));
    if (!ok) fprintf(stderr,"%s\n",error);
    assert(ok);
    diagnoseMacroApplications(&compiled->report);
    for (size_t u = 0; u < 2; ++u) diagnoseSourceNode(&compiled->report,NULL,compiled->units[u],0);
    diagnoseDuplicates(&compiled->report);
    for (size_t u = 0; u < 2; ++u) diagnoseBuiltinFunctions(&compiled->report,compiled->units[u]);
}

static int reported(Compiled *compiled, const char *category, const char *text)
{
    for (SourceDiagnostic *d = compiled->report.first; d; d = d->next)
        if (!d->warning && same(d->category,category) && strstr(d->message,text)) return 1;
    return 0;
}

static RangeNode *declaration(RangeNode *owner, const char *name)
{
    for (size_t i = 0; i < owner->itemCount; ++i)
        if (same(owner->items[i]->name,name)) return owner->items[i];
    return NULL;
}

#define CORE "construct Construct {}; construct Macro {}; construct Truth {}; " \
    "@builtin function diagnostic { let message: Text }; "

int main(void)
{
    Compiled c;

    // What #graph holds lands in the macro's target; bare names resolve there.
    compile(&c,CORE
        "macro collection: Construct { "
        "#graph { "
        "state count: 0; state capacity: 0; state elements: Element; "
        "function isEmpty { return count = 0 } } }; "
        "@collection construct Array<Element> {}; "
        "extension Array { let written: capacity }");
    RangeNode *array = declaration(c.unit,"Array");
    assert(array && array->itemCount == 5);
    RangeNode *elements = declaration(array,"elements");
    assert(elements && same(elements->typeName,"Element"));
    assert(elements->emittedBy == array->c->items[0]);
    RangeNode *isEmpty = declaration(array,"isEmpty");
    assert(isEmpty && isEmpty->kind == RangeNodeFunction && same(isEmpty->typeName,"Array"));
    assert(declaration(array,"written") && !declaration(array,"written")->emittedBy);
    assert(!reported(&c,"undeclared","") && !reported(&c,"macro-validation",""));
    assert(!reported(&c,"duplicate",""));
    rangeArenaDestroy(&c.arena);

    // Splices take literal values and field text; an emitted type lands in the target too.
    compile(&c,CORE
        "macro label: Construct { let width: 8; "
        "#graph { construct Label { let size: #width; let owner: #Construct.name } } }; "
        "construct Owner {}; @label construct Box {}");
    RangeNode *label = declaration(declaration(c.unit,"Box"),"Label");
    assert(label && label->emittedBy && !declaration(c.unit,"Label"));
    RangeNode *size = declaration(label,"size");
    assert(size && size->itemCount == 1 && size->items[0]->a->kind == RangeNodeInteger
        && size->items[0]->a->integer == 8);
    RangeNode *owner = declaration(label,"owner");
    assert(owner && same(owner->typeName,"Box"));
    assert(!reported(&c,"undeclared","") && !reported(&c,"macro-validation",""));
    rangeArenaDestroy(&c.arena);

    // Duplicates follow the ordinary per-scope rule, however they arrive: each
    // target has its own Hello, and Tally has two counts.
    compile(&c,CORE
        "macro greeter: Construct { #graph { construct Hello {} } }; "
        "macro counted: Construct { #graph { let count: 0 } }; "
        "@greeter construct A {}; @greeter construct B {}; "
        "@counted construct Tally { let count: 1 }");
    assert(declaration(declaration(c.unit,"A"),"Hello") && declaration(declaration(c.unit,"B"),"Hello"));
    assert(!reported(&c,"duplicate","'Hello'"));
    assert(reported(&c,"duplicate","@counted emits 'count', which is declared more than once in Tally"));
    rangeArenaDestroy(&c.arena);

    // Emitted code may apply macros; they run in a later round.
    compile(&c,CORE
        "macro mark: Construct { #graph { extension #Construct.name { let marked: 1 } } }; "
        "macro build: Construct { #graph { @mark construct Built {} } }; "
        "@build construct Seed {}");
    RangeNode *built = declaration(declaration(c.unit,"Seed"),"Built");
    assert(built && declaration(built,"marked"));
    assert(!reported(&c,"macro-validation",""));
    rangeArenaDestroy(&c.arena);

    // Missing extension subjects, unknown splices, and failed applications.
    compile(&c,CORE "extension Missing { let value: 1 }");
    assert(reported(&c,"resolution","extension of undeclared 'Missing'"));
    rangeArenaDestroy(&c.arena);
    compile(&c,CORE
        "macro clash: Construct { let name: 1; #graph { construct Clash { let value: #names } } }; "
        "@clash construct Box {}");
    assert(reported(&c,"type","#names names no macro local declared before this #graph block"));
    assert(!declaration(declaration(c.unit,"Box"),"Clash"));
    rangeArenaDestroy(&c.arena);
    // A failed application emits nothing from its body. A shape-only block,
    // which splices only the target's shape, landed before the body ran.
    compile(&c,CORE
        "macro partial: Construct { let size: 1; #graph { construct Partial { let value: #size } }; "
        "#graph { construct Shaped { let owner: #Construct.name } }; diagnostic(message: \"stop\") }; "
        "@partial construct Box {}");
    assert(reported(&c,"macro-validation","stop") && !declaration(declaration(c.unit,"Box"),"Partial"));
    RangeNode *shaped = declaration(declaration(c.unit,"Box"),"Shaped");
    assert(shaped && shaped->emittedBy && same(declaration(shaped,"owner")->typeName,"Box"));
    rangeArenaDestroy(&c.arena);

    // Emission that keeps producing new applications is reported, not looped.
    compile(&c,CORE
        "macro grow: Construct { #graph { @grow construct Again {} } }; "
        "@grow construct Seed {}");
    assert(reported(&c,"macro-validation","macro emission did not settle after 16 rounds"));
    rangeArenaDestroy(&c.arena);

    // Slot primitives act on the construct's single @many member.
#define MANY "@builtin macro many: State; construct State {}; construct Int {}; "
    compile(&c,CORE MANY
        "construct Store { @many state slots: Int; @builtin function read { let at: Int;  return Int } }; "
        "construct Twice { @many state a: Int; @many state b: Int; @builtin function write { let at: Int;  let value: Int } }; "
        "construct Plain { @builtin function resize { let to: Int } }; "
        "@builtin function helper {}");
    assert(!reported(&c,"macro-validation",""));
    // C provides @many storage and its slot builtins; both are reported as C-implemented.
    assert(!reported(&c,"not-implemented","'many'") && !reported(&c,"not-implemented","'read'"));
    int warned = 0;
    for (SourceDiagnostic *d = c.report.first; d; d = d->next)
        if (d->warning && same(d->category,"C-implementation")
            && (strstr(d->message,"@many storage is a C heap block") || strstr(d->message,"builtin function 'read' is implemented in C"))) ++warned;
    assert(warned == 2);
    assert(reported(&c,"builtin","builtin function 'write' requires exactly one @many member in Twice; found 2"));
    assert(reported(&c,"builtin","builtin function 'resize' requires exactly one @many member in Plain; found 0"));
    assert(reported(&c,"not-implemented","no C primitive is implemented for builtin function 'helper'"));
    rangeArenaDestroy(&c.arena);

    puts("macro emission: extensions, splices, landing scope, duplicates, rounds, failures, shape first, slot builtins=pass");
    return 0;
}
