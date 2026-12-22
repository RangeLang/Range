#include "../WholeCompiler.c"
#include <assert.h>
#include <dirent.h>

/* Runs macro applications as compiling does: the number run, or the first
 * error, located. */
static int validateMacroApplications(RangeArena *arena, RangeNode **units, size_t count,
    size_t *checked, char *error, size_t errorSize)
{
    SourceReport report = {.arena=arena,.units=units,.count=count};
    Typer *typer = diagnoseMacroApplications(&report);
    diagnoseWritten(typer);
    *checked = typer->vm->checked;
    for (SourceDiagnostic *d = report.first; d; d = d->next) {
        if (d->warning) continue;
        if (d->at) snprintf(error,errorSize,"%s:%d:%d: %s",d->at->path,d->at->line,d->at->column,d->message);
        else snprintf(error,errorSize,"%s",d->message);
        *checked = 0;
        return 0;
    }
    return 1;
}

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
    static const char *const directories[] = {RANGE_LANGUAGE_DIR "/Functions", RANGE_LANGUAGE_DIR "/Grammar", RANGE_LANGUAGE_DIR "/Macros", RANGE_LANGUAGE_DIR "/Types"};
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
            units[count] = compilerParseText(arena,rangeArenaIntern(arena,path,strlen(path)),text,size,error,sizeof(error));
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
            units[n] = compilerParseText(&arena,"Project.range",source,strlen(source),error,sizeof(error));
            if (!units[n]) fprintf(stderr,"%s\n",error);
            assert(units[n]);
            ++n;
        }
        int ok = resolveGraphApplications(&arena,units,n,error,sizeof(error));
        size_t checked = 999;
        if (ok) ok = validateMacroApplications(&arena,units,n,&checked,error,sizeof(error));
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
    "macro assess: Construct { " \
    "let payload: #Construct.members.first(where: { m in m.name = \"payload\" }); " \
    "let ceiling: #Construct.generics.first(where: { g in g.name = \"ceiling\" }); " \
    "payload = .absent -> diagnostic(message: \"missing payload\"); " \
    "ceiling = .absent -> diagnostic(message: \"missing ceiling\"); " \
    "!accepts(candidate: payload.value, limit: ceiling.value) -> diagnostic(message: \"source policy rejected\") }; " \
    "function accepts { let candidate: Int;  let limit: Int;  " \
    "state remaining: candidate; state consumed: 0; " \
    "remaining > 0 { remaining: remaining - 1; consumed: consumed + 1 }; " \
    "return consumed <= limit }; "

static void validateInteger(const char *source, int accepted)
{
    if (accepted) validateLanguage(source,NULL,1);
    else validateLanguage(source,"Integer value does not fit the declared bits and signedness",0);
}

int main(void)
{
    // Exercise the actual Range rule independently of unfinished compilation.
    validateInteger("@integer construct Wide<bits: 128, signed: true> { let value: 0 }",1);
    validateInteger("@integer construct Narrow<bits: 8, signed: true> { let value: 128 }",0);
    validateInteger("@integer construct Negative<bits: 8, signed: true> { let value: -128 }",1);
    validateLanguage("@integer construct Empty<bits: 0, signed: true> { let value: 0 }","Integer bits must be positive",0);
    validateLanguage("@integer construct Unsized<signed: true> { let value: 0 }","Construct must specify value, bits and signed",0);
    validateInteger("@integer construct Unsigned<bits: 8, signed: false> { let value: -1 }",0);
    validateLanguage(POLICY "@assess construct Parcel<ceiling: 7> { let payload: 7 }",NULL,1);
    validateLanguage(POLICY "@assess construct Parcel<ceiling: 7> { let payload: 8 }","source policy rejected",0);
    validateLanguage(POLICY "@assess construct Parcel<ceiling: 8> { let payload: 8 }",NULL,1);
    validateLanguage(POLICY "@assess construct Parcel<ceiling: 7> { let payload: 3 + 4 }",NULL,1);
    validateLanguage(POLICY "@assess construct Parcel<ceiling: 7> {}","missing payload",0);
    validateLanguage(POLICY "@assess construct Parcel { let payload: 1 }","missing ceiling",0);
    validateLanguage(POLICY "@assess construct First<ceiling: 7> { let payload: 7 }; "
                    "@assess construct Second<ceiling: 2> { let payload: 2 }",NULL,2);
    validateLanguage(POLICY "@assess construct First<ceiling: 7> { let payload: 7 }; "
                    "@assess construct Second<ceiling: 2> { let payload: 3 }","source policy rejected",0);
    validateLanguage("macro assess: Construct { #Construct.members.first() = .present(let m) & m.value < 0 -> diagnostic(message: \"negative\") }; "
                     "macro assess: Function { let input: #Function.parameters.first(); input = .absent -> diagnostic(message: \"missing input\") }; "
                     "@assess construct Parcel { let payload: 8 }; @assess function start { let input: Int;  return input }",NULL,2);
    // A call of diagnostic is the builtin function, never a macro of that name.
    validateLanguage("macro diagnostic: Construct {}; macro assess: Function { diagnostic(message: \"selected effect\") }; "
                     "@assess function start { return }","selected effect",0);
    // Whole rule bodies are executed. Reversing the source condition changes validity.
#define FIRST_VALUE "let first: #Construct.members.first(); first = .present(let m) -> { "
    validateLanguage("macro assess: Construct { " FIRST_VALUE "m.value < 10 -> diagnostic(message: \"too small\") } }; "
                     "@assess construct Parcel { let payload: 8 }","too small",0);
    validateLanguage("macro assess: Construct { " FIRST_VALUE "m.value > 10 -> diagnostic(message: \"too large\") } }; "
                     "@assess construct Parcel { let payload: 8 }",NULL,1);
    // No concrete type, helper, or parameter spelling is an intrinsic;
    // builtin macros and functions are selected by their own names.
    languageEdits = (const char *const[]){"String","Text","Bool","Truth","diagnostic(message:","diagnostic(text:",
                                          "diagnostic { let message:","diagnostic { let text:",NULL};
    validateLanguage("@literal(pattern: \"[0-9]+\") macro decimalRule: Construct { "
                     "!small(text: #Construct.name) -> diagnostic(text: \"too big\") }; "
                     "function small { let text: Text;  return text = \"Quantity\" }; "
                     "@decimalRule construct Quantity { let storage: 3 }",NULL,1);
    languageEdits = NULL;
    // `&` and `|` evaluate their right operand only when the left does not decide.
    validateLanguage("macro assess: Construct { false & 1 / 0 = 0 -> diagnostic(message: \"bad\"); "
                     "true | 1 / 0 = 0 -> { let ok: true } }; @assess construct Parcel {}",NULL,1);
    validateLanguage("macro assess: Construct { let fixed: 0; fixed: 1 }; @assess construct Parcel {}","cannot assign to let 'fixed'",0);
    validateLanguage("macro assess: Construct { let result: 1 / 0 }; @assess construct Parcel {}","division by zero",0);
    validateLanguage("macro assess: Construct { let result: 9223372036854775807 + 1 }; @assess construct Parcel {}","result of '+' does not fit Int<bits: 64, signed: true>",0);
    validateLanguage("macro assess: Construct { true {} }; @assess construct Parcel {}","step limit",0);
    validateLanguage("function recurse { let n: Int;  n < 0 -> return 0;  return recurse(n: n + 1) }; "
                     "macro assess: Construct { let result: recurse(n: 0) }; @assess construct Parcel {}","call depth",0);
    validateLanguage("function helper { #graph {}; return 0 }; "
                     "macro assess: Construct { let value: helper() }; @assess construct Parcel {}","#graph is written only in a macro's body",0);
    validateLanguage("macro assess: Construct { @unknown(\"bad\") let marked: 1 }; @assess construct Parcel {}","no declaration for macro 'unknown' in the loaded sources",0);
    validateLanguage("function f { let a: Int;  let b: Int;  return a }; "
                     "macro assess: Construct { let result: f(a: 1, a: 2) }; @assess construct Parcel {}","argument 2 of 'f' requires label 'b'",0);
    validateLanguage("macro assess: Construct { let n: 1; n = .true -> {} }; @assess construct Parcel {}",
                     "'.true' matches an enum case, but the subject is Int<bits: 64, signed: true>",0);
    // Branches run at compile time: conditions joined by `|`, comparisons,
    // text, and blocks given as values.
#define SIZES "macro assess: Construct { " FIRST_VALUE "let n: m.value; " \
    "n = 1 | n = 2 -> diagnostic(message: \"small\");  n < 0 -> diagnostic(message: \"negative\");  " \
    "n > 100 -> diagnostic(message: \"big \\(n)\");  n = 7 -> diagnostic(message: \"seven\") } }; "
    validateLanguage(SIZES "@assess construct Parcel { let payload: 500 }","big 500",0);
    validateLanguage(SIZES "@assess construct Parcel { let payload: 2 }","small",0);
    validateLanguage(SIZES "@assess construct Parcel { let payload: -3 }","negative",0);
    validateLanguage(SIZES "@assess construct Parcel { let payload: 7 }","seven",0);
    validateLanguage(SIZES "@assess construct Parcel { let payload: 50 }",NULL,1);
    validateLanguage("macro assess: Construct { let first: #Construct.members.first(); let kind: { first = .present -> \"filled\";  \"empty\" }; "
                     "diagnostic(message: \"\\(#Construct.name) is \\(kind)\") }; @assess construct Parcel {}","Parcel is empty",0);
    validateLanguage("macro assess: Construct { let first: #Construct.members.first(); let size: { first = .present(let m) -> { m.value = 3 -> 30;  0 };  0 }; "
                     "size = 30 -> diagnostic(message: \"thirty\") }; @assess construct Parcel { let payload: 3 }","thirty",0);
    validateLanguage("macro assess: Construct { #Construct.name = \"Parcel\" -> diagnostic(message: \"named\") }; "
                     "@assess construct Parcel {}","named",0);
    validateLanguage("macro assess: Construct { let b: true; let v: { b = .true -> 1;  b = .false -> 2;  3 } }; @assess construct Parcel {}",
                     "the last line is never reached",0);
    // Compile-time values include enum values with payloads. The optional is
    // the enum applying @optional, whatever its cases are named.
    languageEdits = (const char *const[]){"absent","nothing","present","just",NULL};
#define CASES "enum Shape { case circle: { let radius: Int }; case square: Int; case empty }; " \
    "function half { let n: Int;  n < 0 -> return Int?.nothing; return n / 2 }; " \
    "function shape { let n: Int;  n = 0 -> return Shape.empty;  n = 1 -> return Shape.circle(radius: 5);  return Shape.square(n) }; "
    validateLanguage(CASES "macro assess: Construct { let h: half(n: 8); h = .just(let v) & v > 10 -> diagnostic(message: \"big\");  "
                     "h = .just(4) -> diagnostic(message: \"four\");  h = .nothing -> diagnostic(message: \"none\") }; "
                     "@assess construct Parcel {}","four",0);
    validateLanguage(CASES "macro assess: Construct { let h: half(n: -1); h = .nothing -> diagnostic(message: \"none\") }; "
                     "@assess construct Parcel {}","none",0);
    validateLanguage(CASES "macro assess: Construct { let s: shape(n: 9); let w: { s = .square(let w) | s = .circle(radius: let w) -> w;  0 }; "
                     "w != 9 -> diagnostic(message: \"wrong payload\"); "
                     "shape(n: 1) != Shape.circle(radius: 5) -> diagnostic(message: \"unequal\"); "
                     "half(n: 6) != 3 -> diagnostic(message: \"not promoted\"); "
                     "half(n: -2) != .nothing -> diagnostic(message: \"not absent\"); "
                     "let held: Int?.just(5); held != .just(5) -> diagnostic(message: \"not held\") }; "
                     "@assess construct Parcel {}",NULL,1);
    validateLanguage(CASES "macro assess: Construct { let s: shape(n: 2); let v: { s = .circle -> 1;  s = .square -> 2;  s = .empty -> 3;  4 } }; "
                     "@assess construct Parcel {}","the last line is never reached",0);
    validateLanguage(CASES "macro assess: Construct { let s: shape(n: 2); let v: { s = .square -> 1;  s = .square(let k) -> 2;  3 } }; "
                     "@assess construct Parcel {}","this condition is already handled by earlier branches",0);
    validateLanguage(CASES "macro assess: Construct { let s: shape(n: 2); s = .round -> {} }; @assess construct Parcel {}",
                     "Shape has no case 'round'",0);
    validateLanguage(CASES "macro assess: Construct { let s: shape(n: 2); s = .empty(let x) -> {} }; @assess construct Parcel {}",
                     "case 'empty' has no payload to match",0);
    // Case tests on several subjects: bindings joined by `&`, alternatives
    // grouped in parentheses, and guards on one alternative or on the whole.
    validateLanguage(CASES "macro assess: Construct { let h: half(n: 8); let s: shape(n: 2); "
                     "h = .just(let v) & s = .square(let w) & v = w * 2 -> diagnostic(message: \"rows \\(v) \\(w)\") }; "
                     "@assess construct Parcel {}","rows 4 2",0);
    validateLanguage(CASES "macro assess: Construct { let h: half(n: -1); let s: shape(n: 0); "
                     "(h = .nothing | h = .just) & s = .empty -> diagnostic(message: \"grouped\") }; @assess construct Parcel {}","grouped",0);
    validateLanguage(CASES "macro assess: Construct { let h: half(n: 8); let s: shape(n: 0); "
                     "(h = .just & s = .empty | h = .nothing & s = .square) & false -> diagnostic(message: \"guarded\");  "
                     "h = .nothing & s = .empty | h = .just & s = .empty & true -> diagnostic(message: \"second row\") }; "
                     "@assess construct Parcel {}","second row",0);
    validateLanguage(CASES "macro assess: Construct { let h: half(n: 2); let s: shape(n: 0); let v: { s = .empty -> 1;  h = .just & s = .empty -> 2;  3 } }; "
                     "@assess construct Parcel {}","this condition is already handled by earlier branches",0);
    languageEdits = NULL;
    validateLanguage("macro assess: Construct { let b: true; let v: { b = .true -> { let x: 1 };  1 } }; @assess construct Parcel {}",
                     "a branch of a block given as a value yields a value or diverges",0);
    validateLanguage("@builtin macro assess: Construct; @assess construct Parcel {}","no C primitive is implemented for builtin macro 'assess'",0);
    validateLanguage("macro assess: Construct { let leaked: 7; " FIRST_VALUE
                     "m.value = 7 -> {} } }; @assess construct Parcel { let payload: leaked }",
                     "the value of 'leaked' is not known at macro time",0);
    validateLanguage("@pure @extern function external { return Int }",
                     "@pure is reserved for primitive functions in the language library",0);
    validateLanguage("@pure function noisy { print(message: \"side effect\") }",
                     "@pure is reserved for primitive functions in the language library",0);
    // Reflection lists are Array values: count is its member, and first,
    // first(where:), filter(where:), and map(transform:) are the Range
    // functions @collection emits, run here with the closures a macro writes.
    // Any function Array declares runs the same way.
#define LIGHT "enum Light { case red; case green: Int; case blue }; " \
    "extension Array { function last { count > 0 -> return read(at: count - 1); return Element?.absent } }; "
    validateLanguage(LIGHT "macro probe: Enum { "
                     "#Enum.cases.count != 3 -> diagnostic(message: \"count\"); "
                     "let first: { #Enum.cases.first() = .present(let c) & c.name = \"red\" -> c;  -> diagnostic(message: \"first\") }; "
                     "let last: { #Enum.cases.last() = .present(let c) & c.name = \"blue\" -> c;  -> diagnostic(message: \"last\") }; "
                     "let green: #Enum.cases.first(where: { c in c.name = \"green\" }); "
                     "green = .absent -> diagnostic(message: \"missing green\");  green.name != \"green\" -> diagnostic(message: \"named\"); "
                     "#Enum.cases.first(where: { c in c.name = \"purple\" }) != .absent -> diagnostic(message: \"purple\"); "
                     "#Enum.cases.filter(where: { c in c.name = \"blue\" }).count != 1 -> diagnostic(message: \"filter\"); "
                     "let mapped: { #Enum.cases.map(transform: { c in c.name }).last() = .present(let n) & n = \"blue\" -> n;  -> diagnostic(message: \"map\") } }; "
                     "@probe extension Light {}",NULL,1);
    validateLanguage(LIGHT "macro probe: Enum { let none: #Enum.cases.second() }; @probe extension Light {}",
                     "Array<Element: EnumCase> has no function 'second'",0);
    validateLanguage(LIGHT "macro probe: Enum { let none: #Enum.cases.first.name }; @probe extension Light {}",
                     "'Array.first' is a function; call it",0);
    // An optional is tested by its cases; it has no isTarget, or any member.
    validateLanguage(LIGHT "macro probe: Enum { let none: #Enum.cases.first().isTarget }; @probe extension Light {}",
                     "Optional<Wrapped: EnumCase> has no member 'isTarget'",0);
    // Bodies are Block values, absent for a builtin; a block lists the
    // declarations written in it.
    validateLanguage("macro probe: Function { let body: #Function.body; body = .absent -> diagnostic(message: \"no body\");  "
                     "body.members.count != 2 -> diagnostic(message: \"members\") }; "
                     "@probe function work { let a: 1; let b: 2; return a + b }; "
                     "construct Holder { @probe @builtin function read { return Int } }",
                     "no body",0);
    validateLanguage("macro probe: Function { let body: #Function.body; "
                     "body = .present(let b) & b.members.count != 2 -> diagnostic(message: \"members\") }; "
                     "@probe function work { let a: 1; let b: 2; return a + b }",NULL,1);
    validateLanguage("macro probe: Function { "
                     "#Function.macros.count != 1 -> diagnostic(message: \"macros\"); "
                     "#Function.generics.count != 1 -> diagnostic(message: \"generics\") }; "
                     "@probe function identity<T> { let input: T; return input }",NULL,1);
    // Optionality is not emptiness: a list of reads exists even when a
    // construct reads nothing. A singleton remains a list.
    languageEdits = (const char *const[]){"let readNames: Array<String>","let readNames: Array<String>?",NULL};
    validateLanguage("macro probe: Construct { let inputs: #Construct.readNames; "
                     "inputs = .absent -> diagnostic(message: \"missing list\"); "
                     "#Construct.name = \"Empty\" & inputs.count != 0 -> diagnostic(message: \"not empty\"); "
                     "#Construct.name = \"One\" & inputs.count != 1 -> diagnostic(message: \"not one\") }; "
                     "@probe construct Empty {}; @probe construct One { let x: 1; function read { return x } }",NULL,2);
    // Reflection lists are built through the collection's @insertion function,
    // found by that role: renamed, it still builds them, under its own label.
    languageEdits = (const char *const[]){"append {\n                let value: Element","add {\n                let element: Element",
                                          "result.append(value:","result.add(element:",
                                          "write(at: count - 1, value: value)","write(at: count - 1, value: element)",NULL};
    validateLanguage(LIGHT "macro probe: Enum { "
                     "#Enum.cases.count != 3 -> diagnostic(message: \"count\"); "
                     "#Enum.cases.first(where: { c in c.name = \"green\" }) != .present -> diagnostic(message: \"missing green\") }; "
                     "@probe extension Light {}",NULL,1);
    // Without the role, C has no function to build them with.
    languageEdits = (const char *const[]){"@insertion\n","",NULL};
    validateLanguage(LIGHT "macro probe: Enum { let none: #Enum.cases.first() }; @probe extension Light {}",
                     "which declares no @insertion function to build it with",0);
    // A reflection list is also read: its collection declares @iteration too.
    languageEdits = (const char *const[]){"@iteration\n","",NULL};
    validateLanguage(LIGHT "macro probe: Enum { let none: #Enum.cases.first() }; @probe extension Light {}",
                     "which declares no @iteration function; a reflection list's collection declares both @iteration and @insertion",0);
    // An adapter alone does not expose a field, even during target resolution.
    languageEdits = (const char *const[]){"    let members: Array<@member>\n","",NULL};
    validateLanguage("macro assess: Construct { let none: #Construct.members.first() }; @assess construct Parcel {}",
                     "field 'members' is not declared by @type Construct",0);
    languageEdits = NULL;
    puts("macro validation: source policies, renamed declarations, diagnostics, scopes, control flow, limits=pass");
    return 0;
}
