/* Types: interned specializations, contextual literals, laws per
 * specialization, and checked calls, operators, and assignments. */
#define main rangeCompilerMain
#include "../WholeCompiler.c"
#undef main
#include <assert.h>
#include <unistd.h>

typedef struct {
    RangeArena arena;
    RangeNode **units;
    size_t count;
    RangeNode *project;
    SourceReport report;
    Typer *typer;
} Compiled;

/* Whether `node` is `from` or under it: through what was written, the
 * receiver a method made, or what typing lowered under `key`. */
static int within(RangeNode *key, RangeNode *from, RangeNode *node)
{
    if (!from) return 0;
    if (from == node || (from->kind == RangeNodeFunction && from->receiver == node)) return 1;
    RangeNode *children[] = {from->a,from->b,from->c,from->generics,from->annotations,from->rhsReference,found(key,from)->lowered};
    for (size_t i = 0; i < sizeof(children)/sizeof(*children); ++i) if (within(key,children[i],node)) return 1;
    for (size_t i = 0; i < from->itemCount; ++i) if (within(key,from->items[i],node)) return 1;
    return 0;
}

/* What typing found under a specialization is about its own declaration's
 * nodes only: a function's for its template, a construct's or enum's for
 * that declaration. */
static void ownRecords(RangeNode *specializations)
{
    for (size_t i = 0; i < specializations->itemCount; ++i) {
        RangeNode *key = specializations->items[i];
        struct RangeFactTable *table = key->keyed;
        for (size_t j = 0; table && j < table->capacity; ++j) assert(!table->nodes[j] || within(key,key->resolvedDeclaration,table->nodes[j]));
    }
}

/* The compiler's normal order over the real language sources plus a project. */
static void compile(Compiled *c, const char *project)
{
    rangeArenaInit(&c->arena); rangeGraphInitTypes(&c->arena);
    Sources sources = {0};
    const char *directories[] = {RANGE_LANGUAGE_DIR "/Functions", RANGE_LANGUAGE_DIR "/Grammar", RANGE_LANGUAGE_DIR "/Macros", RANGE_LANGUAGE_DIR "/Types"};
    for (size_t i = 0; i < 4; ++i) assert(collectSources(&c->arena,&sources,directories[i],0));
    c->units = rangeArenaAllocate(&c->arena,(sources.count + 1) * sizeof(*c->units));
    c->count = 0;
    char error[512];
    // Language identity is by repo-relative path, as the test build names it.
    char cwd[4096];
    assert(getcwd(cwd,sizeof(cwd)));
    size_t prefix = strlen(cwd);
    for (size_t i = 0; i < sources.count; ++i) {
        size_t size = 0;
        char *text = readFile(sources.paths[i],&size);
        assert(text);
        const char *path = sources.paths[i];
        assert(!strncmp(path,cwd,prefix) && path[prefix] == '/');
        path += prefix + 1;
        c->units[c->count] = rangeParseUnit(&c->arena,path,text,size,error,sizeof(error));
        free(text);
        if (!c->units[c->count]) fprintf(stderr,"%s\n",error);
        assert(c->units[c->count]);
        ++c->count;
    }
    free(sources.paths);
    c->project = rangeParseUnit(&c->arena,"Project.range",project,strlen(project),error,sizeof(error));
    if (!c->project) fprintf(stderr,"%s\n",error);
    assert(c->project);
    c->units[c->count++] = c->project;
    c->report = (SourceReport){.arena=&c->arena,.units=c->units,.count=c->count};
    int ok = resolveGraphApplications(&c->arena,c->units,c->count,error,sizeof(error));
    if (!ok) fprintf(stderr,"%s\n",error);
    assert(ok);
    c->typer = diagnoseMacroApplications(&c->report);
    for (size_t u = 0; u < c->count; ++u) diagnoseSourceNode(&c->report,NULL,c->units[u],0);
    diagnoseDuplicates(&c->report);
    for (size_t u = 0; u < c->count; ++u) diagnoseBuiltinFunctions(&c->report,c->units[u]);
    typeCheck(c->typer);
    assert(!writtenChanged(c->typer,NULL));
    ownRecords(c->typer->instances);
    ownRecords(c->typer->specializations);
}

static SourceDiagnostic *reported(Compiled *c, const char *category, const char *text)
{
    for (SourceDiagnostic *d = c->report.first; d; d = d->next)
        if (!d->warning && same(d->category,category) && strstr(d->message,text)) return d;
    return NULL;
}

static size_t errorsIn(Compiled *c, const char *category)
{
    size_t count = 0;
    for (SourceDiagnostic *d = c->report.first; d; d = d->next)
        if (!d->warning && same(d->category,category)) count += d->uses;
    return count;
}

static RangeNode *named(RangeNode *owner, const char *name)
{
    for (size_t i = 0; i < owner->itemCount; ++i) if (same(owner->items[i]->name,name)) return owner->items[i];
    return NULL;
}

static RangeNode *local(Compiled *c, const char *function, const char *name)
{
    RangeNode *body = named(c->project,function)->a;
    RangeNode *node = named(body,name);
    if (!node) fprintf(stderr,"no local '%s' in '%s'\n",name,function);
    assert(node);
    return node;
}

static void expectDescription(RangeNode *type, const char *text)
{
    char buffer[160];
    describeType(buffer,sizeof(buffer),type);
    if (!same(buffer,text)) fprintf(stderr,"expected %s; got %s\n",text,buffer);
    assert(same(buffer,text));
}

int main(void)
{
    Compiled c;

    // The language sources type-check; only runtime gaps and deferred forms remain.
    compile(&c,"function nothing { return }");
    assert(!errorsIn(&c,"type") && !errorsIn(&c,"law"));
    assert(!reported(&c,"not-implemented","optional"));
    assert(!reported(&c,"layout",""));
    RangeNode *append = NULL;
    for (size_t u = 0; u < c.count && !append; ++u) {
        RangeNode *array = named(c.units[u],"Array");
        if (array && array->kind == RangeNodeConstruct) append = named(array,"append");
    }
    // Array's methods are typed only per specialization, so its own nodes hold no types.
    assert(append && !append->items[0]->type);
    rangeArenaDestroy(&c.arena);

    // Literals take the type their context requires; the law runs on the supplied value.
    compile(&c,"function widths { let a: 0; let b: Int<bits: 64, signed: true>(0); "
        "state narrow: Int<bits: 8>(0); narrow: 100; narrow: 800; let same: (narrow + 1); let ok: true }");
    RangeNode *a = local(&c,"widths","a"), *b = local(&c,"widths","b"), *narrow = local(&c,"widths","narrow");
    assert(a->type && a->type->kind == RangeNodeSpecialization && a->type == b->type);
    expectDescription(a->type,"Int<bits: 64, signed: true>");
    expectDescription(narrow->type,"Int<bits: 8, signed: true>");
    assert(narrow->type != a->type && local(&c,"widths","same")->type == narrow->type);
    expectDescription(local(&c,"widths","ok")->type,"Bool");
    SourceDiagnostic *law = reported(&c,"law","Int<bits: 8, signed: true> does not satisfy @integer");
    assert(law && strstr(law->message,"Integer value does not fit") && law->uses == 1 && law->at->line == 1);
    assert(errorsIn(&c,"type") == 0);
    rangeArenaDestroy(&c.arena);

    // A generic construct's members and methods are typed per specialization.
    compile(&c,"function arrays { state xs: Array<Int>(); xs.append(value: 7); "
        "let n: (xs.count); let r: (xs.read(at: 0) + 1); let e: (xs.isEmpty()); "
        "state narrow: Array<Int<bits: 8>>(); narrow.append(value: 300) }");
    expectDescription(local(&c,"arrays","xs")->type,"Array<Element: Int<bits: 64, signed: true>>");
    assert(local(&c,"arrays","n")->type == local(&c,"arrays","r")->type);
    expectDescription(local(&c,"arrays","r")->type,"Int<bits: 64, signed: true>");
    expectDescription(local(&c,"arrays","e")->type,"Bool");
    assert(errorsIn(&c,"type") == 0);
    assert(reported(&c,"law","Int<bits: 8, signed: true> does not satisfy @integer"));
    rangeArenaDestroy(&c.arena);

    // A law reads the declaration itself as the specialization sees it: the
    // generics' values are the specialization's, and what its own
    // application emitted is not among the members it sees.
    compile(&c,"macro sized: Construct { "
        "let extra: #Construct.members.first(where: { member in member.name = \"extra\" }); "
        "let n: #Construct.generics.first(where: { generic in generic.name = \"n\" }); "
        "extra = .present -> diagnostic(message: \"sees what it emits\");  n = .present & n.value > 2 -> diagnostic(message: \"n is too big\"); "
        "let zero: 0; #graph { extension #Construct.name { let extra: #zero } } }; "
        "@sized construct Pair<T, n: 1> { let first: T }; "
        "function pairs { let small: Pair<Int, n: 2>(first: 1); let big: Pair<Bool, n: 3>(first: true); return small.extra + big.extra }");
    assert(!errorsIn(&c,"type"));
    SourceDiagnostic *big = reported(&c,"law","Pair<T: Bool, n: 3> does not satisfy @sized");
    assert(big && strstr(big->message,"n is too big"));
    assert(!reported(&c,"law","sees what it emits") && errorsIn(&c,"law") == 1);
    assert(named(named(c.project,"Pair"),"extra"));
    rangeArenaDestroy(&c.arena);

    // Refusals: mixed widths, non-Bool conditions, labels, members, generics, storage, immutability.
    compile(&c,"function refuse { let a: 0; state narrow: Int<bits: 8>; "
        "let mixed: (a + narrow); a {}; let neg: -true; let nope: (a.missing); "
        "state xs: Array<Int>; xs.append(value: true); xs.append(item: 7); xs.nothing(); let slots: (xs.elements); "
        "let bare: Array; let twice: Array<Int, Int>; let wide: Int<width: 8>; a: 5 }");
    assert(reported(&c,"type","operator '+' requires matching types; found Int<bits: 64, signed: true> and Int<bits: 8, signed: true>"));
    assert(reported(&c,"type","a value followed by a block runs the block while the value holds, so it is Bool; found Int<bits: 64, signed: true>. A closure passed to a call names its parameters first, as in { x in … }"));
    assert(reported(&c,"type","'-' is not declared on Bool"));
    assert(reported(&c,"type","Int<bits: 64, signed: true> has no member 'missing'"));
    assert(reported(&c,"type","argument 'value' of 'append' requires Int<bits: 64, signed: true>; found Bool"));
    assert(reported(&c,"type","argument 1 of 'append' requires label 'value'"));
    assert(reported(&c,"type","Array<Element: Int<bits: 64, signed: true>> has no function 'nothing'"));
    assert(reported(&c,"type","'elements' holds @many storage and is not a value"));
    assert(reported(&c,"type","'Array' requires generic Element"));
    assert(reported(&c,"type","'Array' takes 1 type arguments; 2 supplied"));
    assert(reported(&c,"type","'Int' has no generic named 'width'"));
    assert(reported(&c,"type","cannot assign to let 'a'"));
    // A local states its value; only construct members leave it to construction.
    assert(reported(&c,"type","'narrow' needs an initial value"));
    assert(!reported(&c,"type","'a' needs an initial value"));
    rangeArenaDestroy(&c.arena);

    // Layout: scalars from their bits, constructs from members in order.
    compile(&c,"construct Pair { let flag: Bool; let count: Int }; "
        "construct Bytes { let a: Int<bits: 8>; let b: Int<bits: 8>; let c: Int<bits: 12> }; "
        "construct Loop { let again: Loop }; "
        "function layouts { let a: 0; state b: Int<bits: 8>; state w: Int<bits: 12>; let t: true; "
        "state xs: Array<Int>; state p: Pair; state q: Bytes; let s: \"\"; state maybe: Int<bits: 8>?;  return }");
    struct { const char *name; size_t size, alignment; } expected[] = {
        {"a",8,8}, {"b",1,1}, {"w",2,2}, {"t",1,1}, {"xs",24,8}, {"p",16,8}, {"q",4,2}, {"maybe",2,1}};
    for (size_t i = 0; i < sizeof(expected)/sizeof(*expected); ++i) {
        RangeNode *type = local(&c,"layouts",expected[i].name)->type;
        assert(type && type->layout == 2);
        if (type->size != expected[i].size || type->alignment != expected[i].alignment)
            fprintf(stderr,"%s: size %zu alignment %zu\n",expected[i].name,type->size,type->alignment);
        assert(type->size == expected[i].size && type->alignment == expected[i].alignment);
    }
    // Bytes: an address, a byte count, and the owning block.
    assert(local(&c,"layouts","s")->type->size == 24 && local(&c,"layouts","s")->type->alignment == 8);
    expectDescription(local(&c,"layouts","maybe")->type,"Optional<Wrapped: Int<bits: 8, signed: true>>");
    assert(reported(&c,"layout","Loop has no layout: it contains itself"));
    // Only root causes are reported; types that merely contain them stay quiet.
    for (SourceDiagnostic *d = c.report.first; d; d = d->next)
        assert(!same(d->category,"layout") || strstr(d->message,"contains itself"));
    rangeArenaDestroy(&c.arena);

    // Written code is kept as it was read: a change to it is found.
    compile(&c,"function probe { let a: 0; let b: a;  return }");
    assert(!writtenChanged(c.typer,"Project.range"));
    RangeNode *read = local(&c,"probe","b")->rhsReference;
    assert(read && same(read->name,"a"));
    read->name = "c";
    assert(writtenChanged(c.typer,"Project.range") == named(c.project,"probe"));
    assert(!writtenChanged(c.typer,RANGE_LANGUAGE_DIR "/Types/Int.range"));
    rangeArenaDestroy(&c.arena);

    // A trailing closure fills the parameter it fits; its label stays as written.
    compile(&c,"function labels { let xs: Array<Int>;  let flags: xs.map { x in return x > 1 }; "
        "return xs.contains { x in return x > 1 } }");
    assert(!errorsIn(&c,"type"));
    expectDescription(local(&c,"labels","flags")->type,"Array<Element: Bool>");
    assert(!writtenChanged(c.typer,"Project.range"));
    rangeArenaDestroy(&c.arena);

    // An operator with a body and `..<` run as the calls typing lowers them to, beside the written code.
    compile(&c,"construct Money { let cents: Int; function + { let other: Money;  return Money(cents: cents + other.cents) } }; "
        "function sums { let a: Money;  let b: Money;  let r: 0..<3; let total: a + b; return total }");
    assert(!errorsIn(&c,"type"));
    RangeNode *sum = rangeNodeRHS(local(&c,"sums","total")), *span = rangeNodeRHS(local(&c,"sums","r"));
    assert(sum->kind == RangeNodeBinary && sum->lowered && sum->lowered->kind == RangeNodeCall);
    assert(span->kind == RangeNodeBinary && span->lowered && span->lowered->kind == RangeNodeCall && !span->itemCount);
    expectDescription(span->type,"Interval");
    assert(!writtenChanged(c.typer,"Project.range"));
    rangeArenaDestroy(&c.arena);

    // A case test runs as the test typing records beside the comparison.
    compile(&c,"enum Phase { case idle; case failed: { let reason: Int }; "
        "function quiet { return Phase = .idle | Phase = .failed(reason: 3) } }; "
        "function check { let p: Phase;  p = .failed(let r) & r > 0 -> return r;  p = .idle | p.quiet() -> return 0; return 1 }");
    assert(!errorsIn(&c,"type"));
    RangeNode *test = named(c.project,"check")->a->items[0]->items[0]->items[0]->b->a;
    assert(test->kind == RangeNodeBinary && test->lowered && test->lowered->kind == RangeNodeCaseTest);
    assert(!writtenChanged(c.typer,"Project.range"));
    rangeArenaDestroy(&c.arena);

    // A narrowed read keeps its written form; the present case it reads through is recorded beside it.
    compile(&c,"function sizes { let a: Int?;  let b: Int?;  a = .present & b = .present -> return a + b; return 0 }");
    assert(!errorsIn(&c,"type"));
    RangeNode *payload = named(c.project,"sizes")->a->items[0]->items[0]->b->items[0]->a->a;
    assert(payload->kind == RangeNodeName && same(payload->name,"a") && payload->narrowed && same(payload->narrowed->name,"present"));
    expectDescription(payload->type,"Int<bits: 64, signed: true>");
    assert(!writtenChanged(c.typer,"Project.range"));
    rangeArenaDestroy(&c.arena);

    // A promoted value keeps its written form and type; the optional it is promoted to is recorded beside it.
    compile(&c,"function wrap { let n: Int;  let flag: Bool;  flag -> return Int?.absent;  return n }; "
        "function pick { let flag: Bool;  let v: { flag -> 1;  wrap(n: 2, flag: false) };  return v }; "
        "function equal { let a: Int?;  return a = 5 | a = -5 }");
    assert(!errorsIn(&c,"type") && !errorsIn(&c,"law"));
    RangeNode *wrapped = named(c.project,"wrap")->a->items[1]->a;
    assert(wrapped->kind == RangeNodeName && wrapped->promoted);
    expectDescription(wrapped->type,"Int<bits: 64, signed: true>");
    expectDescription(wrapped->promoted,"Optional<Wrapped: Int<bits: 64, signed: true>>");
    RangeNode *first = rangeNodeRHS(local(&c,"pick","v"))->items[0]->a;
    assert(first->kind == RangeNodeInteger && first->promoted);
    RangeNode *five = named(c.project,"equal")->a->items[0]->a->a->b;
    assert(five->kind == RangeNodeInteger && five->promoted);
    assert(!writtenChanged(c.typer,"Project.range"));
    rangeArenaDestroy(&c.arena);

    // `let v: T?` keeps its written form; the absent case it starts as is recorded beside it.
    compile(&c,"construct Box { let size: Int?; let label: Int }; "
        "function boxes { let box: Box?;  state empty: Int?; let made: Box(label: 1); "
        "box = .present & box.size = .present -> 1;  box = .present & box.size = .absent -> 2;  box = .absent -> 3;  return 0 }; "
        "macro probe: Construct { let first: #Construct.members.first(); "
        "first = .present(let m) & m.value = .absent -> warning(message: \"starts absent\") }; "
        "@probe construct Starts { let size: Int? }");
    assert(errorsIn(&c,"type") == 1);
    assert(reported(&c,"type","the last line is never reached: the branches above match every value"));
    RangeNode *empty = local(&c,"boxes","empty");
    assert(same(empty->typeName,"Int") && empty->lowered && empty->lowered->kind == RangeNodeCase && same(empty->lowered->name,"absent"));
    expectDescription(empty->type,"Optional<Wrapped: Int<bits: 64, signed: true>>");
    assert(named(named(c.project,"Box"),"size")->lowered);
    int starts = 0;
    for (SourceDiagnostic *d = c.report.first; d; d = d->next) starts |= d->warning && same(d->message,"starts absent");
    assert(starts);
    assert(!writtenChanged(c.typer,"Project.range"));
    rangeArenaDestroy(&c.arena);

    // `let r: step(x: 1)` keeps its written form; the call it makes is recorded beside it.
    compile(&c,"function step { let x: Int;  return x + 1 }; function calls { let r: step(x: 1); return r }");
    assert(!errorsIn(&c,"type"));
    RangeNode *called = local(&c,"calls","r");
    assert(same(called->typeName,"step") && called->itemCount == 1 && !called->a);
    assert(called->lowered && called->lowered->kind == RangeNodeCall && called->lowered->items[0] == called->items[0]);
    expectDescription(called->type,"Int<bits: 64, signed: true>");
    assert(!writtenChanged(c.typer,"Project.range"));
    rangeArenaDestroy(&c.arena);

    // A type path is a requirement recorded beside the declaration, the same in
    // code typed in order and in code a macro runs first.
    compile(&c,"enum Outer { case a; enum Inner { case x } }; construct Keeps { let inner: Outer.Inner }; "
        "function later { state i: Outer.Inner; return 0 }; function early { state j: Outer.Inner; return 0 }; "
        "macro calls: Construct { let n: early() }; @calls construct Applied {}");
    RangeNode *inner = named(named(c.project,"Keeps"),"inner");
    assert((inner->found & RangeFlagRequired) && !inner->typeName && inner->itemCount == 1);
    expectDescription(inner->type,"Inner");
    assert(reported(&c,"type","'i' needs an initial value") && reported(&c,"type","'j' needs an initial value"));
    assert(errorsIn(&c,"type") == 2);
    assert(!writtenChanged(c.typer,"Project.range"));
    rangeArenaDestroy(&c.arena);

    // `for … in` writes the case it unwraps without a name; typing resolves it beside the pattern.
    compile(&c,"function total { let xs: Array<Int>;  state sum: 0; for x in xs { x > 1 -> { sum: sum + x } }; "
        "for i in 0..<3 { sum: sum + i }; return sum }");
    assert(!errorsIn(&c,"type"));
    RangeNode *loop = named(c.project,"total")->a->items[1]->a;
    RangeNode *unwrap = loop->items[2]->b->items[0]->items[0]->items[0];
    assert(unwrap->integer == RangePatternCase && !unwrap->name && unwrap->itemCount == 1);
    assert(unwrap->resolvedDeclaration && same(unwrap->resolvedDeclaration->name,"present"));
    assert(!writtenChanged(c.typer,"Project.range"));
    rangeArenaDestroy(&c.arena);

    // A closure whose body is one expression yields it; typing does not store it in the closure.
    compile(&c,"function anyBig { let xs: Array<Int>;  return xs.contains { x in x > 9 } }");
    assert(!errorsIn(&c,"type"));
    RangeNode *closure = named(c.project,"anyBig")->a->items[0]->a->items[0]->a;
    assert(closure->kind == RangeNodeClosure && !closure->c);
    RangeNode *yields = closureResult(c.typer,NULL,closure);
    assert(yields && yields->kind == RangeNodeBinary && same(yields->name,">"));
    assert(!writtenChanged(c.typer,"Project.range"));
    rangeArenaDestroy(&c.arena);

    // A generic function is checked once, with T its face, and typed into
    // each specialization: its own nodes keep nothing from any of them, and
    // each specialization finds its own types.
    compile(&c,"function sum<T: @integer> { let a: T;  let b: T;  return a + b }; "
        "function sums { let small: Int<bits: 8>(1); let narrow: sum(a: small, b: small); return sum(a: 1, b: 2) }");
    assert(!errorsIn(&c,"type"));
    RangeNode *generic = named(c.project,"sum"), *plus = generic->a->items[0]->a, *specializations[2], *once = NULL;
    size_t count = 0;
    for (size_t i = 0; i < c.typer->instances->itemCount; ++i) {
        RangeNode *instance = c.typer->instances->items[i];
        if (instance->resolvedDeclaration != generic) continue;
        if (abstractType(instance)) once = instance;
        else if (count < 2) specializations[count++] = instance;
    }
    assert(count == 2 && once && !generic->type && !plus->type && !plus->resolvedDeclaration);
    expectDescription(once,"sum<T>");
    expectDescription(found(once,plus)->type,"T");
    expectDescription(specializations[0],"sum<T: Int<bits: 8, signed: true>>");
    expectDescription(specializations[1],"sum<T: Int<bits: 64, signed: true>>");
    expectDescription(found(specializations[0],plus)->type,"Int<bits: 8, signed: true>");
    expectDescription(found(specializations[1],plus)->type,"Int<bits: 64, signed: true>");
    assert(found(specializations[0],generic)->type == found(specializations[0],plus)->type);
    assert(found(specializations[0],plus)->resolvedDeclaration && same(found(specializations[0],plus)->resolvedDeclaration->name,"+"));
    RangeNode *narrowed = local(&c,"sums","narrow")->lowered;
    assert(narrowed->kind == RangeNodeCall && narrowed->a->resolvedDeclaration == generic && narrowed->a->specialization == specializations[0]);
    assert(!writtenChanged(c.typer,"Project.range"));
    rangeArenaDestroy(&c.arena);

    // A generic construct's method is typed per specialization it is called
    // on, under that specialization's key: its own nodes keep nothing, and a
    // call records the specialization its callee runs in.
    compile(&c,"construct Box<T: @integer> { let a: T;  let b: T;  function total { return a + b } }; "
        "function totals { let narrow: Box<Int<bits: 8>>(a: 1, b: 2).total(); let wide: Box<Int>(a: 1, b: 2); return wide.total() }");
    assert(!errorsIn(&c,"type"));
    RangeNode *method = named(named(c.project,"Box"),"total"), *added = method->a->items[0]->a;
    RangeNode *narrowBox = rangeNodeRHS(local(&c,"totals","narrow"))->a->specialization, *wideBox = local(&c,"totals","wide")->type;
    assert(!method->type && !added->type && !added->resolvedDeclaration);
    expectDescription(narrowBox,"Box<T: Int<bits: 8, signed: true>>");
    expectDescription(found(narrowBox,added)->type,"Int<bits: 8, signed: true>");
    expectDescription(found(wideBox,added)->type,"Int<bits: 64, signed: true>");
    assert(!writtenChanged(c.typer,"Project.range"));
    rangeArenaDestroy(&c.arena);

    // A generic construct's member is typed per specialization it is read in:
    // each keeps the absent case its optional starts as.
    compile(&c,"construct Box<T> { let v: T? }; "
        "function boxes { let a: Box<Int>;  let b: Box<Bool>;  let x: a.v; let y: b.v; return x = .absent & y = .absent }");
    assert(!errorsIn(&c,"type"));
    RangeNode *boxes = named(c.project,"boxes"), *v = named(named(c.project,"Box"),"v");
    RangeNode *ints = boxes->items[0]->type, *bools = boxes->items[1]->type;
    expectDescription(ints,"Box<T: Int<bits: 64, signed: true>>");
    expectDescription(bools,"Box<T: Bool>");
    assert(!v->lowered); /* a generic construct's own nodes are typed only per specialization */
    expectDescription(found(ints,v)->lowered->type,"Optional<Wrapped: Int<bits: 64, signed: true>>");
    expectDescription(found(bools,v)->lowered->type,"Optional<Wrapped: Bool>");
    assert(!writtenChanged(c.typer,"Project.range"));
    rangeArenaDestroy(&c.arena);

    // A specialization holds one value per generic, in declaration order: a
    // value generic's literal, which a negative literal writes as one value.
    compile(&c,"construct Grid<T, width: Int> { let cells: 0 }; "
        "function grids { let a: Grid<Bool, width: 3>(); let b: Grid<Int, width: -1>(); let d: Grid<Int, width: -1>(); return 0 }");
    assert(!errorsIn(&c,"type"));
    RangeNode *grid = named(c.project,"Grid"), *wide = local(&c,"grids","a")->type, *negative = local(&c,"grids","b")->type;
    expectDescription(wide,"Grid<T: Bool, width: 3>");
    expectDescription(negative,"Grid<T: Int<bits: 64, signed: true>, width: -1>");
    assert(local(&c,"grids","d")->type == negative && wide->values[0] == c.typer->booleanType);
    assert(genericSlot(wide,grid->generics->items[1]) == &wide->values[1] && wide->values[1]->integer == 3);
    assert(!ownSpecialization(c.typer,grid)); /* its bodies have no specialization of their own */
    assert(!writtenChanged(c.typer,"Project.range"));
    rangeArenaDestroy(&c.arena);

    puts("types: language sources, contextual literals, laws per specialization, generic bodies, refusals, layout, written code=pass");
    return 0;
}
