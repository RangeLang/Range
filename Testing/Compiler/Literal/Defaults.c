#define main rangeCompilerMain
#include "../WholeCompiler.c"
#undef main
#include <assert.h>

int main(void)
{
    RangeArena arena; rangeArenaInit(&arena);
    char error[512];
    rangeGraphInitTypes(&arena);
    const char *core =
        "@builtin macro literal: Macro { let pattern: String }; "
        "@literal(pattern: \"[0-9]+\") macro number: Construct {}; "
        "@number construct Whole<let bits: 64> { let value: 0 }; "
        "@literal(pattern: \"true|false\") macro truth: Enum {}; "
        "@truth enum Logical { case false; case true }; "
        "@literal(pattern: \"\\\".*\\\"\") macro quoted: Construct {}; "
        "@quoted construct Text { let value: \"\" }";
    const char *project =
        "@number construct ProjectNumber { let value: 9 }; "
        "function start { return 42 }; function flag { return true }; "
        "function label { let count: 3; return \"count \\(count)\" }";
    RangeNode *units[3];
    units[0] = rangeParseUnit(&arena,RANGE_LANGUAGE_DIR "/Macros/Defaults.range",core,strlen(core),error,sizeof(error));
    units[1] = rangeParseUnit(&arena,"Project.range",project,strlen(project),error,sizeof(error));
    assert(units[0] && units[1]);
    assert(resolveGraphApplications(&arena,units,2,error,sizeof(error)));
    RangeNode *number=units[0]->items[1], *whole=units[0]->items[2], *logical=units[0]->items[4];
    assert(number->literalDefault == whole);
    assert(units[1]->items[1]->a->items[0]->a->resolvedType == whole);
    assert(units[1]->items[1]->a->items[0]->a->resolvedDeclaration == number);
    assert(units[1]->items[2]->a->items[0]->a->resolvedType == logical);
    // A string literal resolves by its quoted spelling, interpolation included.
    RangeNode *text=units[0]->items[6], *quoted=units[0]->items[5];
    RangeNode *interpolated=units[1]->items[3]->a->items[1]->a;
    assert(interpolated->kind == RangeNodeString && interpolated->itemCount == 2);
    assert(interpolated->resolvedType == text && interpolated->resolvedDeclaration == quoted);
    assert(rangeNodeRHS(text->items[0])->resolvedType == text);
    assert(rangeNodeRHS(whole->generics->items[0])->resolvedType == whole);
    assert(rangeNodeRHS(whole->generics->items[0])->integer == 64);
    assert(rangeNodeRHS(whole->items[0])->resolvedType == whole);
    assert(rangeNodeRHS(whole->items[0])->integer == 0);
    assert(whole->c->items[0]->macroApplication->declaration == number);
    const char *duplicate="@number construct Other {}";
    units[2]=rangeParseUnit(&arena,RANGE_LANGUAGE_DIR "/Macros/Other.range",duplicate,strlen(duplicate),error,sizeof(error));
    assert(units[2]);
    assert(!resolveGraphApplications(&arena,units,3,error,sizeof(error)));
    assert(strstr(error,"multiple Core constructs"));
    // A project attachment cannot substitute for the missing Core default.
    whole->path="OutsideCore.range";
    assert(!resolveGraphApplications(&arena,units,2,error,sizeof(error)));
    assert(strstr(error,"requires one Core construct"));
    whole->path=RANGE_LANGUAGE_DIR "/Macros/Defaults.range";
    const char *overlap="@literal(pattern: \"[0-9]+\") macro other: Construct {}; @other construct Other {}";
    units[2]=rangeParseUnit(&arena,RANGE_LANGUAGE_DIR "/Macros/Overlap.range",overlap,strlen(overlap),error,sizeof(error));
    assert(units[2]);
    assert(!resolveGraphApplications(&arena,units,3,error,sizeof(error)));
    assert(strstr(error,"ambiguous Core literal"));
    rangeArenaDestroy(&arena);
    // Constructs share a literal macro, and rules overlap: @default picks what
    // a literal is where nothing gives it a type, and one spelling has one.
    const char *shared[] = {
        /* two constructs, one default: resolves, and the default takes it */
        "@builtin macro literal: Macro { let pattern: String }; @builtin macro default: Construct; "
        "@literal(pattern: \"[0-9]+\") macro number: Construct {}; "
        "@number construct Small { let value: 0 }; @number @default construct Whole { let value: 0 }; function take { return 7 }",
        /* two defaults for one macro */
        "@builtin macro literal: Macro { let pattern: String }; @builtin macro default: Construct; "
        "@literal(pattern: \"[0-9]+\") macro number: Construct {}; "
        "@number @default construct Small { let value: 0 }; @number @default construct Whole { let value: 0 }",
        /* overlapping rules, each selecting a default */
        "@builtin macro literal: Macro { let pattern: String }; @builtin macro default: Construct; "
        "@literal(pattern: \"[0-9]+\") macro number: Construct {}; @literal(pattern: \"[0-9]\") macro digit: Construct {}; "
        "@number @default construct Whole { let value: 0 }; @digit @default construct Digit { let value: 0 }; function take { return 7 }",
        /* overlapping rules, one default */
        "@builtin macro literal: Macro { let pattern: String }; @builtin macro default: Construct; "
        "@literal(pattern: \"[0-9]+\") macro number: Construct {}; @literal(pattern: \"[0-9]\") macro digit: Construct {}; "
        "@number @default construct Whole { let value: 0 }; @digit construct Digit { let value: 0 }; function take { return 7 }",
    };
    const char *expected[] = {NULL, "has two defaults: 'Small' and 'Whole' both apply @default",
        "more than one of the rules it matches selects a construct applying @default", NULL};
    for (size_t i = 0; i < sizeof(shared) / sizeof(*shared); ++i) {
        rangeArenaInit(&arena);
        rangeGraphInitTypes(&arena);
        units[0]=rangeParseUnit(&arena,RANGE_LANGUAGE_DIR "/Macros/Shared.range",shared[i],strlen(shared[i]),error,sizeof(error));
        assert(units[0]);
        int resolved = resolveGraphApplications(&arena,units,1,error,sizeof(error));
        if (expected[i]) { if (resolved || !strstr(error,expected[i])) fprintf(stderr,"case %zu: %s\n",i,resolved ? "resolved" : error); assert(!resolved && strstr(error,expected[i])); }
        else {
            assert(resolved);
            RangeNode *seven = units[0]->items[units[0]->itemCount - 1]->a->items[0]->a;
            assert(seven->resolvedType && same(seven->resolvedType->name,"Whole"));
        }
        rangeArenaDestroy(&arena);
    }
    // A word names a case: a rule that selects one for a construct has no meaning.
    rangeArenaInit(&arena);
    rangeGraphInitTypes(&arena);
    const char *word="@builtin macro literal: Macro { let pattern: String }; "
        "@literal(pattern: \"yes\") macro answer: Construct {}; "
        "@answer construct Answer {}; function ask { return yes }";
    units[0]=rangeParseUnit(&arena,RANGE_LANGUAGE_DIR "/Macros/Word.range",word,strlen(word),error,sizeof(error));
    assert(units[0]);
    assert(!resolveGraphApplications(&arena,units,1,error,sizeof(error)));
    assert(strstr(error,"the literal 'yes' names a case, and macro 'answer' selects Answer, which is not an enum"));
    rangeArenaDestroy(&arena);
    puts("literal defaults: shared constructs, overlapping rules, one default per spelling, Core uniqueness, project isolation, number/word/string links, self literals, missing and ambiguous, words of constructs=pass");
    return 0;
}
