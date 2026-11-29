#define main rangeCompilerMain
#include "../WholeCompiler.c"
#undef main
#include <assert.h>

static SourceDiagnostic *diagnostic(SourceReport *report, const char *category, const char *text)
{
    for (SourceDiagnostic *d = report->first; d; d = d->next)
        if (same(d->category,category) && strstr(d->message,text)) return d;
    return NULL;
}

static SourceReport collect(RangeArena *arena, const char *source, const char *definitions)
{
    rangeArenaInit(arena); rangeGraphInitTypes(arena);
    RangeNode **units = rangeArenaAllocate(arena,2*sizeof(*units));
    const char *sources[] = {source,definitions};
    const char *paths[] = {"Source.range","Definitions.range"};
    size_t count = definitions ? 2 : 1;
    char error[512];
    for (size_t i = 0; i < count; ++i) {
        units[i] = rangeParseUnit(arena,paths[i],sources[i],strlen(sources[i]),error,sizeof(error));
        if (!units[i]) fprintf(stderr,"%s\n",error);
        assert(units[i]);
    }
    SourceReport report = {.arena=arena,.units=units,.count=count};
    for (size_t i = 0; i < count; ++i) diagnoseSourceNode(&report,NULL,units[i],0);
    return report;
}

int main(void)
{
    RangeArena arena;
    const char *source = "construct Packet { let words: Array<Word>; let label: Label }; "
        "construct send: Output { let input: Input;  let copy: input; return copy }";
    SourceReport report = collect(&arena,source,NULL);
    assert(report.errors == 5);
    const char *missing[] = {"'Array'","'Word'","'Label'","'Input'","'Output'"};
    for (size_t i = 0; i < 5; ++i) {
        SourceDiagnostic *d = diagnostic(&report,"undeclared",missing[i]);
        assert(d && same(d->at->path,"Source.range") && d->at->column > 0);
    }
    assert(!diagnostic(&report,"undeclared","'input'"));
    assert(!diagnostic(&report,"undeclared","'copy'"));
    rangeArenaDestroy(&arena);
    report = collect(&arena,source,"construct Array<let Element: Word> {}; construct Word {}; "
        "construct Label {}; construct Input {}; construct Output {}");
    assert(!report.errors && !report.warnings);
    rangeArenaDestroy(&arena);

    report = collect(&arena,"construct Number {}; construct f: Bool { let Bool: Number;  return Bool }",NULL);
    assert(report.errors == 1 && diagnostic(&report,"undeclared","'Bool'"));
    rangeArenaDestroy(&arena);
    report = collect(&arena,"construct Kind {}; construct echo<let Element: Kind>: Element "
        "{ let value: Element;  let copy: value; return copy }",NULL);
    assert(!report.errors);
    rangeArenaDestroy(&arena);
    report = collect(&arena,"construct Box { let earlier: later; let later: 1 }",NULL);
    assert(!report.errors); /* dependency checking owns ordering; this name exists */
    rangeArenaDestroy(&arena);

    report = collect(&arena,"macro inspect(): Macro {}",NULL);
    assert(report.errors == 1 && diagnostic(&report,"undeclared","C graph shape but no Range declaration"));
    rangeArenaDestroy(&arena);
    report = collect(&arena,"construct Box { let a: Missing; let b: Missing }",NULL);
    assert(report.errors == 1 && diagnostic(&report,"undeclared","'Missing'")->uses == 2);
    rangeArenaDestroy(&arena);

    // first and filter are Range functions on the reflection list's
    // collection; C builds that collection, and reports so.
    source = "construct Construct {}; macro inspect(): Construct { "
        "let payload: #target.members.first(where: { member in member.name = \"payload\" }); switch { payload = .present: {}, payload = .absent: {} } }";
    report = collect(&arena,source,"construct Bag { construct filter: Bag { let named: Bag;  return named }; "
        "construct first: Bag { return Bag }; construct isTarget: Bag { return Bag } }");
    assert(!report.errors);
    assert(diagnostic(&report,"C-implementation","'.members' is a reflection list: C builds"));
    assert(!diagnostic(&report,"C-implementation","'.first'"));
    assert(!diagnostic(&report,"C-implementation","filter(named:)"));
    assert(!diagnostic(&report,"C-implementation","hard-coded"));
    rangeArenaDestroy(&arena);

    report = collect(&arena,"// .first filter(named:)\nconstruct text { return \".first filter(named:) .isTarget\" }",NULL);
    assert(!report.errors && report.warnings == 1);
    assert(!diagnostic(&report,"C-implementation","hard-coded"));
    rangeArenaDestroy(&arena);
    report = collect(&arena,"@builtin construct diagnostic { let message: Text }; "
        "@builtin macro literal(regex: Text): Macro; "
        "@literal(regex: \"[0-9]+\") macro inspect(): Construct { diagnostic(message: \"a diagnostic\") }",
        "construct Text {}; construct Macro {}; construct Construct {}");
    // The literal rule's pattern is explicit primitive metadata; the message
    // diagnostic is called with is an ordinary argument, a C string literal.
    assert(!report.errors && report.warnings == 1);
    assert(diagnostic(&report,"C-implementation","string literal values are supplied by C"));
    rangeArenaDestroy(&arena);
    report = collect(&arena,"@builtin macro example()",NULL);
    assert(diagnostic(&report,"not-implemented","no C primitive is implemented for builtin macro 'example'"));
    rangeArenaDestroy(&arena);

    report = collect(&arena,"construct Packet {}; construct make { let packet: Packet();  return }",NULL);
    // Construction is typed, not reported as missing.
    assert(!diagnostic(&report,"not-implemented","construction"));
    rangeArenaDestroy(&arena);
    puts("source diagnostics: all references, scopes, late definitions, C shortcuts, metadata, construction=pass");
    return 0;
}
