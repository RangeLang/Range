#define main rangeCompilerMain
#include "../WholeCompiler.c"
#undef main
#include <assert.h>
#include <dirent.h>

/* Textual edits, pairs of from and to ending in NULL, applied to every
 * language source as it loads, so a test can vary the language itself. */
static const char *const *languageEdits;

static char *editOnce(char *text, size_t *size, const char *languageFrom, const char *languageTo)
{
    size_t from = strlen(languageFrom), to = strlen(languageTo), count = 0;
    for (char *at = strstr(text,languageFrom); at; at = strstr(at + from,languageFrom)) ++count;
    if (!count) return text;
    char *edited = malloc(*size + count * to + 1), *out = edited, *in = text;
    assert(edited);
    for (char *at; (at = strstr(in,languageFrom)); in = at + from) {
        memcpy(out,in,(size_t)(at - in)); out += at - in;
        memcpy(out,languageTo,to); out += to;
    }
    strcpy(out,in);
    *size = strlen(edited);
    free(text);
    return edited;
}

static char *editLanguage(char *text, size_t *size)
{
    for (size_t i = 0; languageEdits && languageEdits[i]; i += 2) text = editOnce(text,size,languageEdits[i],languageEdits[i + 1]);
    return text;
}

/* The language sources, as relative paths so their declarations are the
 * language's. Reflection lists are Array values and `first` returns an
 * Optional, so macros that reflect need them. */
static size_t loadLanguage(RangeArena *arena, RangeNode **units, size_t capacity)
{
    static const char *const directories[] = {"Language/Functions", "Language/Grammar", "Language/Macros", "Language/Types"};
    size_t count = 0;
    char error[512];
    for (size_t d = 0; d < 4; ++d) {
        DIR *directory = opendir(directories[d]);
        assert(directory);
        for (struct dirent *entry; (entry = readdir(directory));) {
            size_t length = strlen(entry->d_name);
            if (length < 7 || strcmp(entry->d_name + length - 6,".range")) continue;
            char path[512]; snprintf(path,sizeof(path),"%s/%s",directories[d],entry->d_name);
            size_t size; char *text = readFile(path,&size);
            assert(text && count < capacity);
            text = editLanguage(text,&size);
            units[count] = rangeParseUnit(arena,rangeArenaIntern(arena,path,strlen(path)),text,size,error,sizeof(error));
            free(text);
            if (!units[count]) fprintf(stderr,"%s\n",error);
            assert(units[count]);
            ++count;
        }
        closedir(directory);
    }
    return count;
}

/* As validate, with the language loaded; count is the applications beyond
 * the language's own. */
static void validateLanguage(const char *source, const char *expected, size_t count)
{
    static size_t baseline = SIZE_MAX;
    for (int pass = baseline == SIZE_MAX ? 0 : 1; pass < 2; ++pass) {
        RangeArena arena; rangeArenaInit(&arena); rangeGraphInitTypes(&arena);
        RangeNode *units[64]; char error[512];
        size_t n = loadLanguage(&arena,units,63);
        if (pass) {
            units[n] = rangeParseUnit(&arena,"Project.range",source,strlen(source),error,sizeof(error));
            if (!units[n]) fprintf(stderr,"%s\n",error);
            assert(units[n]);
            ++n;
        }
        int ok = resolveGraphApplications(&arena,units,n,error,sizeof(error));
        if (!ok) fprintf(stderr,"%s\n",error);
        assert(ok);
        size_t checked = 999;
        ok = validateMacroApplications(&arena,units,n,&checked,error,sizeof(error));
        if (!pass) { if (!ok) fprintf(stderr,"%s\n",error); assert(ok); baseline = checked; }
        else if (expected) {
            if (ok || !strstr(error,expected)) fprintf(stderr,"expected %s; got %s\n",expected,ok ? "success" : error);
            assert(!ok && strstr(error,expected) && strstr(error,".range:"));
        } else {
            if (!ok) fprintf(stderr,"%s\n",error);
            if (ok && checked != baseline + count) fprintf(stderr,"checked %zu, expected %zu\n",checked - baseline,count);
            assert(ok && checked == baseline + count);
        }
        rangeArenaDestroy(&arena);
    }
}

#define POLICY \
    "macro assess(): Construct { " \
    "let payload: #target.members.first(where: { m in m.name = \"payload\" }); " \
    "let ceiling: #target.generics.first(where: { g in g.name = \"ceiling\" }); " \
    "switch { payload = .absent: diagnostic(message: \"missing payload\"), " \
    "ceiling = .absent: diagnostic(message: \"missing ceiling\"), " \
    "payload = .present & ceiling = .present & !accepts(candidate: payload.value, limit: ceiling.value): " \
    "diagnostic(message: \"source policy rejected\"), " \
    "payload = .present & ceiling = .present: {} } }; " \
    "construct accepts: Bool { let candidate: Int;  let limit: Int;  " \
    "state remaining: candidate; state consumed: 0; " \
    "while remaining > 0 { remaining: remaining - 1; consumed: consumed + 1 }; " \
    "return consumed <= limit }; "

static void validateInteger(const char *source, int accepted)
{
    if (accepted) validateLanguage(source,NULL,1);
    else validateLanguage(source,"Integer value does not fit the declared bits and signedness",0);
}

int main(void)
{
    // Exercise the actual Range rule independently of unfinished compilation.
    validateInteger("@integer construct Wide<let bits: 128, let signed: true> { let value: 0 }",1);
    validateInteger("@integer construct Narrow<let bits: 8, let signed: true> { let value: 128 }",0);
    validateInteger("@integer construct Negative<let bits: 8, let signed: true> { let value: -128 }",1);
    validateLanguage("@integer construct Empty<let bits: 0, let signed: true> { let value: 0 }","Integer bits must be positive",0);
    validateLanguage("@integer construct Unsized<let signed: true> { let value: 0 }","Construct must specify value, bits and signed",0);
    validateInteger("@integer construct Unsigned<let bits: 8, let signed: false> { let value: -1 }",0);
    validateLanguage(POLICY "@assess construct Parcel<let ceiling: 7> { let payload: 7 }",NULL,1);
    validateLanguage(POLICY "@assess construct Parcel<let ceiling: 7> { let payload: 8 }","source policy rejected",0);
    validateLanguage(POLICY "@assess construct Parcel<let ceiling: 8> { let payload: 8 }",NULL,1);
    validateLanguage(POLICY "@assess construct Parcel<let ceiling: 7> { let payload: 3 + 4 }",NULL,1);
    validateLanguage(POLICY "@assess construct Parcel<let ceiling: 7> {}","missing payload",0);
    validateLanguage(POLICY "@assess construct Parcel { let payload: 1 }","missing ceiling",0);
    validateLanguage(POLICY "@assess construct First<let ceiling: 7> { let payload: 7 }; "
                    "@assess construct Second<let ceiling: 2> { let payload: 2 }",NULL,2);
    validateLanguage(POLICY "@assess construct First<let ceiling: 7> { let payload: 7 }; "
                    "@assess construct Second<let ceiling: 2> { let payload: 3 }","source policy rejected",0);
    validateLanguage("macro assess(): Construct { switch { #target.members.first() = .present(let m) & m.value < 0: diagnostic(message: \"negative\"), default: {} } }; "
                     "macro assess(): Function { let input: #target.parameters.first(); switch { input = .absent: diagnostic(message: \"missing input\"), input = .present: {} } }; "
                     "@assess construct Parcel { let payload: 8 }; @assess construct start: Int { let input: Int;  return input }",NULL,2);
    // A call of diagnostic is the builtin function, never a macro of that name.
    validateLanguage("macro diagnostic(): Construct {}; macro assess(): Function { diagnostic(message: \"selected effect\") }; "
                     "@assess construct start { return }","selected effect",0);
    // Whole rule bodies are executed. Reversing the source condition changes validity.
#define FIRST_VALUE "let first: #target.members.first(); switch { first = .absent: {}, first = .present(let m): { "
    validateLanguage("macro assess(): Construct { " FIRST_VALUE "switch { m.value < 10: diagnostic(message: \"too small\"), default: {} } } } }; "
                     "@assess construct Parcel { let payload: 8 }","too small",0);
    validateLanguage("macro assess(): Construct { " FIRST_VALUE "switch { m.value > 10: diagnostic(message: \"too large\"), default: {} } } } }; "
                     "@assess construct Parcel { let payload: 8 }",NULL,1);
    // No concrete type, helper, or parameter spelling is an intrinsic;
    // builtin macros and functions are selected by their own names.
    languageEdits = (const char *const[]){"String","Text","Bool","Truth","diagnostic(message:","diagnostic(text:",
                                          "construct diagnostic: Never { let message:","construct diagnostic: Never { let text:",NULL};
    validateLanguage("@literal(pattern: \"[0-9]+\") macro decimalRule(): Construct { "
                     "switch { !small(text: #target.name): diagnostic(text: \"too big\"), default: {} } }; "
                     "construct small: Truth { let text: Text;  return text = \"Quantity\" }; "
                     "@decimalRule construct Quantity { let storage: 3 }",NULL,1);
    languageEdits = NULL;
    // `&` and `|` evaluate their right operand only when the left does not decide.
    validateLanguage("macro assess(): Construct { switch { false & 1 / 0 = 0: diagnostic(message: \"bad\"), default: {} }; "
                     "switch { true | 1 / 0 = 0: { let ok: true }, default: {} } }; @assess construct Parcel {}",NULL,1);
    validateLanguage("macro assess(): Construct { let fixed: 0; fixed: 1 }; @assess construct Parcel {}","cannot assign to let 'fixed'",0);
    validateLanguage("macro assess(): Construct { let result: 1 / 0 }; @assess construct Parcel {}","division by zero",0);
    validateLanguage("macro assess(): Construct { let result: 9223372036854775807 + 1 }; @assess construct Parcel {}","result of '+' does not fit Int<bits: 64, signed: true>",0);
    validateLanguage("macro assess(): Construct { while true {} }; @assess construct Parcel {}","step limit",0);
    validateLanguage("construct recurse: Int { return recurse() }; "
                     "macro assess(): Construct { let result: recurse() }; @assess construct Parcel {}","call depth",0);
    validateLanguage("construct helper: Int { #graph {}; return 0 }; "
                     "macro assess(): Construct { let value: helper() }; @assess construct Parcel {}","#graph is written only in a macro's body",0);
    validateLanguage("macro assess(): Construct { @unknown(\"bad\") let marked: 1 }; @assess construct Parcel {}","no declaration for macro 'unknown' in the loaded sources",0);
    validateLanguage("construct f: Int { let a: Int;  let b: Int;  return a }; "
                     "macro assess(): Construct { let result: f(a: 1, a: 2) }; @assess construct Parcel {}","argument 2 of 'f' requires label 'b'",0);
    validateLanguage("macro assess(): Construct { let n: 1; switch { n = .true: {}, default: {} } }; @assess construct Parcel {}",
                     "'.true' matches an enum case, but the subject is Int<bits: 64, signed: true>",0);
    // switch runs at compile time: conditions joined by `|`, comparisons,
    // default, text, and switch expressions.
#define SIZES "macro assess(): Construct { " FIRST_VALUE "let n: m.value; " \
    "switch { n = 1 | n = 2: diagnostic(message: \"small\"), n < 0: diagnostic(message: \"negative\"), " \
    "n > 100: diagnostic(message: \"big \\(n)\"), n = 7: diagnostic(message: \"seven\"), default: {} } } } }; "
    validateLanguage(SIZES "@assess construct Parcel { let payload: 500 }","big 500",0);
    validateLanguage(SIZES "@assess construct Parcel { let payload: 2 }","small",0);
    validateLanguage(SIZES "@assess construct Parcel { let payload: -3 }","negative",0);
    validateLanguage(SIZES "@assess construct Parcel { let payload: 7 }","seven",0);
    validateLanguage(SIZES "@assess construct Parcel { let payload: 50 }",NULL,1);
    validateLanguage("macro assess(): Construct { let first: #target.members.first(); let kind: switch { first = .present: \"filled\", first = .absent: \"empty\" }; "
                     "diagnostic(message: \"\\(#target.name) is \\(kind)\") }; @assess construct Parcel {}","Parcel is empty",0);
    validateLanguage("macro assess(): Construct { let first: #target.members.first(); let size: switch { first = .present(let m): switch { m.value = 3: 30, default: 0 }, first = .absent: 0 }; "
                     "switch { size = 30: diagnostic(message: \"thirty\"), default: {} } }; @assess construct Parcel { let payload: 3 }","thirty",0);
    validateLanguage("macro assess(): Construct { switch { #target.name = \"Parcel\": diagnostic(message: \"named\"), default: {} } }; "
                     "@assess construct Parcel {}","named",0);
    validateLanguage("macro assess(): Construct { let b: true; switch { b = .true: {} } }; @assess construct Parcel {}","'b = .false' is not handled",0);
    validateLanguage("macro assess(): Construct { let n: 1; switch { n = 1: {} } }; @assess construct Parcel {}","must be exhaustive; add a default",0);
    validateLanguage("macro assess(): Construct { let n: 1; switch { default: {}, n = 1: {} } }; @assess construct Parcel {}","'default' must be the last arm",0);
    validateLanguage("macro assess(): Construct { let b: true; switch { b = .true: {}, b = .false: {}, default: {} } }; @assess construct Parcel {}",
                     "'default' is never reached",0);
    // Compile-time values include enum values with payloads. The optional is
    // the enum applying @optional, whatever its cases are named.
    languageEdits = (const char *const[]){"absent","nothing","present","just",NULL};
#define CASES "enum Shape { case circle: { let radius: Int }; case square: Int; case empty }; " \
    "construct half: Int? { let n: Int;  switch { n < 0: return .nothing, default: {} }; return n / 2 }; " \
    "construct shape: Shape { let n: Int;  switch { n = 0: return .empty, n = 1: return Shape.circle(radius: 5), default: return .square(n) } }; "
    validateLanguage(CASES "macro assess(): Construct { let h: half(n: 8); switch { h = .nothing: diagnostic(message: \"none\"), "
                     "h = .just(let v) & v > 10: diagnostic(message: \"big\"), h = .just(4): diagnostic(message: \"four\"), h = .just: {} } }; "
                     "@assess construct Parcel {}","four",0);
    validateLanguage(CASES "macro assess(): Construct { let h: half(n: -1); switch { h = .nothing: diagnostic(message: \"none\"), h = .just: {} } }; "
                     "@assess construct Parcel {}","none",0);
    validateLanguage(CASES "macro assess(): Construct { let s: shape(n: 9); let w: switch { s = .square(let w) | s = .circle(radius: let w): w, s = .empty: 0 }; "
                     "switch { w = 9: {}, default: diagnostic(message: \"wrong payload\") }; "
                     "switch { shape(n: 1) = Shape.circle(radius: 5): {}, default: diagnostic(message: \"unequal\") }; "
                     "switch { half(n: 6) = 3: {}, default: diagnostic(message: \"not promoted\") }; "
                     "switch { half(n: -2) = .nothing: {}, default: diagnostic(message: \"not absent\") }; "
                     "let held: Int?.just(5); switch { held = .just(5): {}, default: diagnostic(message: \"not held\") } }; "
                     "@assess construct Parcel {}",NULL,1);
    validateLanguage(CASES "macro assess(): Construct { let h: half(n: 2); switch { h = .nothing: {} } }; @assess construct Parcel {}",
                     "switch must be exhaustive: 'h = .just' is not handled; add an arm for it or a default",0);
    validateLanguage(CASES "macro assess(): Construct { let s: shape(n: 2); switch { s = .circle: {}, s = .square: {}, s = .empty: {}, default: {} } }; "
                     "@assess construct Parcel {}","'default' is never reached",0);
    validateLanguage(CASES "macro assess(): Construct { let s: shape(n: 2); switch { s = .square: {}, s = .square(let k): {}, default: {} } }; "
                     "@assess construct Parcel {}","this condition is already handled by earlier arms",0);
    validateLanguage(CASES "macro assess(): Construct { let s: shape(n: 2); switch { s = .round: {}, default: {} } }; @assess construct Parcel {}",
                     "Shape has no case 'round'",0);
    validateLanguage(CASES "macro assess(): Construct { let s: shape(n: 2); switch { s = .empty(let x): {}, default: {} } }; @assess construct Parcel {}",
                     "case 'empty' has no payload to match",0);
    validateLanguage(CASES "macro assess(): Construct { let v: .empty }; @assess construct Parcel {}","needs a context that names its enum",0);
    // Case tests on several subjects: bindings joined by `&`, alternatives
    // grouped in parentheses, and guards on one alternative or on the whole.
    validateLanguage(CASES "macro assess(): Construct { let h: half(n: 8); let s: shape(n: 2); switch { "
                     "h = .just(let v) & s = .square(let w) & v = w * 2: diagnostic(message: \"rows \\(v) \\(w)\"), default: {} } }; "
                     "@assess construct Parcel {}","rows 4 2",0);
    validateLanguage(CASES "macro assess(): Construct { let h: half(n: -1); let s: shape(n: 0); switch { "
                     "(h = .nothing | h = .just) & s = .empty: diagnostic(message: \"grouped\"), default: {} } }; @assess construct Parcel {}","grouped",0);
    validateLanguage(CASES "macro assess(): Construct { let h: half(n: 8); let s: shape(n: 0); switch { "
                     "(h = .just & s = .empty | h = .nothing & s = .square) & false: diagnostic(message: \"guarded\"), "
                     "h = .nothing & s = .empty | h = .just & s = .empty & true: diagnostic(message: \"second row\"), default: {} } }; "
                     "@assess construct Parcel {}","second row",0);
    validateLanguage(CASES "macro assess(): Construct { let h: half(n: 2); let s: shape(n: 0); switch { h = .nothing: {}, h = .just & s = .empty: {} } }; "
                     "@assess construct Parcel {}",
                     "switch must be exhaustive: 'h = .just & s = .circle', 'h = .just & s = .square' are not handled; add arms for them or a default",0);
    validateLanguage(CASES "macro assess(): Construct { let h: half(n: 2); let s: shape(n: 0); switch { s = .empty: {}, h = .just & s = .empty: {}, default: {} } }; "
                     "@assess construct Parcel {}","this condition is already handled by earlier arms",0);
    validateLanguage(CASES "macro assess(): Construct { let h: half(n: 2); let s: shape(n: 0); switch { h = .nothing: {}, h = .just & true: {} } }; "
                     "@assess construct Parcel {}","must be exhaustive",0);
    languageEdits = NULL;
    validateLanguage("macro assess(): Construct { let b: true; let v: switch { b = .true: { let x: 1 }, b = .false: 1 } }; @assess construct Parcel {}",
                     "an arm of a switch expression yields a value or diverges",0);
    validateLanguage("@builtin macro assess(): Construct; @assess construct Parcel {}","no C primitive is implemented for builtin macro 'assess'",0);
    validateLanguage("macro assess(): Construct { let leaked: 7; " FIRST_VALUE
                     "switch { m.value = 7: {}, default: {} } } } }; @assess construct Parcel { let payload: leaked }",
                     "the value of 'leaked' is not known at macro time",0);
    // Reflection lists are Array values: count is its member, and first,
    // first(where:), filter(where:), and map(transform:) are the Range
    // functions @collection emits, run here with the closures a macro writes.
    // Any function Array declares runs the same way.
#define LIGHT "enum Light { case red; case green: Int; case blue }; " \
    "extension Array { construct last: Element? { switch { count > 0: return read(at: count - 1), default: {} }; return .absent } }; "
    validateLanguage(LIGHT "macro probe(): Enum { "
                     "switch { #target.cases.count = 3: {}, default: diagnostic(message: \"count\") }; "
                     "switch { #target.cases.first() = .present(let c) & c.name = \"red\": {}, default: diagnostic(message: \"first\") }; "
                     "switch { #target.cases.last() = .present(let c) & c.name = \"blue\": {}, default: diagnostic(message: \"last\") }; "
                     "let green: #target.cases.first(where: { c in c.name = \"green\" }); "
                     "switch { green = .present(let c): switch { c.name = \"green\": {}, default: diagnostic(message: \"named\") }, "
                     "green = .absent: diagnostic(message: \"missing green\") }; "
                     "switch { #target.cases.first(where: { c in c.name = \"purple\" }) = .absent: {}, default: diagnostic(message: \"purple\") }; "
                     "switch { #target.cases.filter(where: { c in c.name = \"blue\" }).count = 1: {}, default: diagnostic(message: \"filter\") }; "
                     "switch { #target.cases.map(transform: { c in c.name }).last() = .present(let n) & n = \"blue\": {}, default: diagnostic(message: \"map\") } }; "
                     "@probe extension Light {}",NULL,1);
    validateLanguage(LIGHT "macro probe(): Enum { let none: #target.cases.second() }; @probe extension Light {}",
                     "Array<Element: EnumCase> has no function 'second'",0);
    validateLanguage(LIGHT "macro probe(): Enum { let none: #target.cases.first.name }; @probe extension Light {}",
                     "'Array.first' is a function; call it",0);
    // An optional is tested by its cases; it has no isTarget, or any member.
    validateLanguage(LIGHT "macro probe(): Enum { let none: #target.cases.first().isTarget }; @probe extension Light {}",
                     "Optional<Wrapped: EnumCase> has no member 'isTarget'",0);
    // Bodies are Block values, absent for a builtin; a block lists the
    // declarations written in it.
    validateLanguage("macro probe(): Function { let body: #target.body; switch { body = .present(let b): switch { b.members.count = 2: {}, "
                     "default: diagnostic(message: \"members\") }, body = .absent: diagnostic(message: \"no body\") } }; "
                     "@probe construct work: Int { let a: 1; let b: 2; return a + b }; "
                     "construct Holder { @probe @builtin construct read: Int }",
                     "no body",0);
    validateLanguage("macro probe(): Function { let body: #target.body; switch { body = .present(let b): switch { b.members.count = 2: {}, "
                     "default: diagnostic(message: \"members\") }, body = .absent: {} } }; "
                     "@probe construct work: Int { let a: 1; let b: 2; return a + b }",NULL,1);
    // C builds reflection lists through the collection's @insertion function,
    // found by that role: renamed, it still builds them, under its own label.
    languageEdits = (const char *const[]){"construct append {\n                let value: Element","construct add {\n                let element: Element",
                                          "result.append(value:","result.add(element:",
                                          "write(at: count, value: value)","write(at: count, value: element)",NULL};
    validateLanguage(LIGHT "macro probe(): Enum { "
                     "switch { #target.cases.count = 3: {}, default: diagnostic(message: \"count\") }; "
                     "switch { #target.cases.first(where: { c in c.name = \"green\" }) = .present: {}, default: diagnostic(message: \"missing green\") } }; "
                     "@probe extension Light {}",NULL,1);
    // Without the role, C has no function to build them with.
    languageEdits = (const char *const[]){"@insertion\n","",NULL};
    validateLanguage(LIGHT "macro probe(): Enum { let none: #target.cases.first() }; @probe extension Light {}",
                     "which declares no @insertion function to build it with",0);
    // A reflection list is also read: its collection declares @iteration too.
    languageEdits = (const char *const[]){"@iteration\n","",NULL};
    validateLanguage(LIGHT "macro probe(): Enum { let none: #target.cases.first() }; @probe extension Light {}",
                     "which declares no @iteration function; a reflection list's collection declares both @iteration and @insertion",0);
    // Without a grammar member for the field, it has no Range type: typing the macro says so.
    languageEdits = (const char *const[]){"    let members: Array<@member>\n","",NULL};
    validateLanguage("macro assess(): Construct { let none: #target.members.first() }; @assess construct Parcel {}",
                     "Construct has no member 'members'",0);
    languageEdits = NULL;
    puts("macro validation: source policies, renamed declarations, diagnostics, scopes, control flow, limits=pass");
    return 0;
}
