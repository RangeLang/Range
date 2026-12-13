/* Inspect pointer identity, not just a matching printed name. */
#define main rangeCompilerMain
#include "../WholeCompiler.c"
#undef main
#include <assert.h>

int main(void)
{
    RangeArena arena;
    rangeArenaInit(&arena);
    char error[512];
    rangeGraphInitTypes(&arena);
    // Only a function C or a library implements writes a result type: its
    // output links to the declaration it names. One with a body gives what
    // its returns give, which typing finds, so it has no output here.
    const char *sources[] = {
        ("@builtin function made { let at: Int;  return Whole }; @builtin function deferred { return Missing }; "
         "function start { return 42 }; function throughCall { return start() }; function finish { return }; "
         "function take { let w: Whole;  let m: Missing;  return w }"),
        "@integer construct Whole<let bits: 64, let signed: true> { let value: 0;  function same { let other: Whole;  return other } }",
        "macro integer: Construct { let bits: #target.generics; let first: #target.generics.first { generic in generic.name = \"bits\" } }"
    };
    RangeNode *units[3];
    for (size_t i = 0; i < 3; ++i) {
        units[i] = rangeParseUnit(&arena,"output-links.range",sources[i],strlen(sources[i]),error,sizeof(error));
        assert(units[i]);
    }
    assert(resolveGraphApplications(&arena,units,3,error,sizeof(error)));
    RangeNode *function = units[0]->items[0], *construct = units[1]->items[0];
    assert(function->b->resolvedDeclaration == construct);
    assert(rangeGraphStoredField(&arena,function,"output").node == construct);
    assert(!units[0]->items[1]->b->resolvedDeclaration);
    assert(rangeGraphStoredField(&arena,units[0]->items[1],"output").kind == RangeGraphNone);
    RangeNode *start = units[0]->items[2];
    assert(!start->b && rangeGraphStoredField(&arena,start,"output").kind == RangeGraphNone);
    RangeMacroApplication *app = construct->c->items[0]->macroApplication;
    assert(app && app->target == construct && app->declaration == units[2]->items[0]);
    // #target.generics reads the construct's own generics; a generic's value is its literal.
    RangeGraphValue generics = rangeGraphStoredField(&arena,construct,"generics");
    assert(generics.kind == RangeGraphNodes && generics.nodes[0] == construct->generics->items[0]);
    assert(rangeNodeRHS(generics.nodes[0])->integer == 64);
    assert(start->a->items[0]->a->integer == 42);
    RangeNode *call = units[0]->items[3]->a->items[0]->a;
    assert(!units[0]->items[3]->b);
    assert(call->kind == RangeNodeCall && same(call->a->name,"start"));
    assert(units[0]->items[4]->a->items[0]->kind == RangeNodeReturn);
    assert(!units[0]->items[4]->a->items[0]->a);
    assert(rangeNodeRHS(construct->items[0])->integer == 0);
    // Parameter.type and Function.receiver are declarations, absent when unresolved.
    RangeNode *take = units[0]->items[5], *method = construct->items[1];
    assert(rangeGraphStoredField(&arena,take->items[0],"type").node == construct);
    assert(rangeGraphStoredField(&arena,take->items[1],"type").kind == RangeGraphNone);
    assert(rangeGraphStoredField(&arena,take,"receiver").kind == RangeGraphNone);
    assert(rangeGraphStoredField(&arena,method,"receiver").node == construct);
    assert(rangeGraphStoredField(&arena,method->items[0],"type").node == construct);
    rangeNodeAppend(&arena,units[1],rangeNodeCreate(&arena,RangeNodeConstruct,"duplicate.range",1,1));
    units[1]->items[1]->name = "Whole";
    assert(!resolveGraphApplications(&arena,units,3,error,sizeof(error)));
    assert(strstr(error,"ambiguous graph output 'Whole'"));
    rangeArenaDestroy(&arena);
    puts("graph output links: identity, macro, actual value, parameter types, receivers, ambiguity=pass");
    return 0;
}
