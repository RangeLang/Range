/* Inspect pointer identity, not just a matching printed name. */
#include "../WholeCompiler.c"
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
        "@integer construct Whole<bits: 64, signed: true> { let value: 0;  function same { let other: Whole;  return other } }",
        "macro integer: Construct { let bits: #Construct.generics; let first: #Construct.generics.first { generic in generic.name = \"bits\" } }"
    };
    RangeNode *units[3];
    for (size_t i = 0; i < 3; ++i) {
        units[i] = compilerParseText(&arena,"output-links.range",sources[i],strlen(sources[i]),error,sizeof(error));
        assert(units[i]);
    }
    assert(resolveGraphApplications(&arena,units,3,error,sizeof(error)));
    RangeNode *function = units[0]->items[0], *construct = units[1]->items[0];
    assert(function->b->resolvedDeclaration == construct);
    assert(!units[0]->items[1]->b->resolvedDeclaration);
    RangeNode *start = units[0]->items[2];
    assert(!start->b);
    RangeMacroApplication *app = construct->c->items[0]->macroApplication;
    assert(app && app->target == construct && app->declaration == units[2]->items[0]);
    assert(rangeNodeRHS(construct->generics->items[0])->integer == 64);
    assert(start->a->items[0]->a->integer == 42);
    RangeNode *call = units[0]->items[3]->a->items[0]->a;
    assert(!units[0]->items[3]->b);
    assert(call->kind == RangeNodeCall && same(call->a->name,"start"));
    assert(units[0]->items[4]->a->items[0]->kind == RangeNodeReturn);
    assert(!units[0]->items[4]->a->items[0]->a);
    assert(rangeNodeRHS(construct->items[0])->integer == 0);
    rangeNodeAppend(&arena,units[1],rangeNodeCreate(&arena,RangeNodeConstruct,"duplicate.range",1,1));
    units[1]->items[1]->name = "Whole";
    assert(!resolveGraphApplications(&arena,units,3,error,sizeof(error)));
    assert(strstr(error,"ambiguous graph output 'Whole'"));
    rangeArenaDestroy(&arena);
    puts("graph output links: identity, macro, actual value, ambiguity=pass");
    return 0;
}
