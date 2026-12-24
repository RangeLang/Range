# To-dos

Open work only. Each line was checked against the compiler and tests on
2026-12-21. What is built is in the source and tests, not here. The file
before that date is in git history.

## Being decided

- Stored closures. Today a closure runs only inside the call it is passed
  to, and `let pressed: () -> Void` is refused. Written by hand it works:

      macro action: Construct { #graph { extension #Construct.name { function run { perform() } } } }
      @action construct Add { binding total: Int; let by: Int; function perform { total: total + by } }
      construct Button { let pressed: @action }

      state total: 40
      let button: Button(pressed: Add(total: $total, by: 2))
      button.pressed.run()        // total is 42

  Proposed by Claude, not accepted: `Button(pressed: { total: total + 2 })`
  is that, written for you. `() -> Void` holds any closure written for it,
  as a tag and the captured values; a `state` is captured as a binding and
  a `let` as a copy. To decide: whether this is the model, and how a
  closure with no parameters is written, since `Shelf { … }` is also a block.
- Accepted, not built: holding is one fact read from both ends. A construct
  lists its `members`; a member has no way to name what holds it. `parent`
  is `members` read from the other end, on every kind of declaration
  (`#Let.parent.name`), absent at the top level. `#Let` stays the one thing
  the macro is attached to; nothing farther out is reached by `#`.
- A macro on a member stands before it by emitting a binding in its place,
  "like a property wrapper, but nicer" (George, 2026-12-21). Everyone who
  names the member goes through the binding; the stored state is reached only
  through it.

      macro cyclic: State {
          let period: Int
          #graph { binding #State.name: #State.value % #period }
      }
      construct Color { @cyclic(period: 360) state hue: Int }

  Built for a state of a construct (Stands.range). A write keeps the value as
  given and the read wraps it (George, 2026-12-23), so 370 in a hue of 360 is
  kept as 370 and read as 10, and equals a hue of 10. Missing: `$color.hue`,
  which is refused; a binding handed on should read 10 and write as given. So
  is a function that changes what it is called on, `color.hue.grow()`. No
  macro is run for a line of a function, which is refused too. The order in
  which macros are written says nothing, except for two that stand before one
  state: the nearest works first, so `@cyclic(period: 360) @doubled` is cyclic
  of doubled.
- A friend by a normal `binding friend: Person?` (George, 2026-12-23) works for
  a plain `state`: given, turned with `ada.friend: $cleo`, let go with
  `.absent` (Compiler/Loose.range). It is the place, as every binding is:
  `ben: Person(name: "Zoe")` gives Ada another friend. Open:
  - People in a list. A list moves them, so `$people[1]` is not written yet.
    Proposed by Claude: it is the person who is second now, by a mark that
    moves along with each, as a construct had an identity in Neat
    (Construct.Identity.md at 5979ef76), and only in a list that somebody binds
    into: 16 bytes for each, and of 100,000 the first is removed in 0.41 ms
    where it takes 0.30. One that is taken out reads as absent, a copy is
    somebody else. Then `for person in $people { person.name: "Zoe" }` changes
    them where they are.
  - `=` of a value with a binding is refused, and a text cannot hold a
    person: neither may go round for ever between two who are each other's
    friend. Proposed by Claude: two bindings are equal when they are bound to
    the same state, and in a text a friend is written one step deep, the
    friend's own as `$…`.
  - `ada.friend.name: "Benny"` is not written. A test gives a copy, which is
    put back whole:

        ada.friend = .present(let one) -> {
            state copy: one
            copy.name: "Benny"
            ada.friend: .present(copy)
        }

    Proposed by Claude: `.present(binding one) -> one.name: "Benny"`.
  - A binding a function is given, `binding who: Person?`, is not turned, nor
    let go: `who: .absent` is refused where `who` was given a Person.
  - A list of friends.
- What an enum says of a case: `way.name` and `way.value`, for
  `enum Way { case west = "w", … }`, in place of the `value()` that the compiler makes.
  Proposed by Claude. The list of the cases is decided, below.
- Modules and projects. Decided by George (2026-12-23), being built: what a
  module is, `@project` and its imports are there. Plain `Int` is the size the
  program's project says, in its libraries too, and a library that needs a size
  writes it, as the size of a file and a time in nanoseconds need 64 bits; a
  message writes `Int` for that one and the rest out. What a project says of
  itself are members that the macro reads, all but what differs left out:

      @project(imports: [View, Shapes])
      construct Notes {
          let icon: NotesIcon()
          let identifier: "com.example.notes"
          let int: Int<bits: 32>
      }

  What a module shows of itself is a macro, later;
  modules of others come last. Proposed by Claude, and built so: beside the
  project only a folder of the module's name is looked into. A library is read
  as far as it is used, but of View any `Text` or `Stack` still brings half:
  `Layout.range` names the drawing of letters, `Cut.holds`, and that the fonts
  and Metal. The app's project and the construct with `@app` are two, each
  with a name of its own; whether one construct is both is open, and whether
  `range build` makes the `.app`.
  The language's and the libraries' own files are checked for mistakes in each
  compile. Left out, `print("hello")` takes 19 ms in place of 23 and the Counter
  139 in place of 159: not worth a rule with exceptions (2026-12-24).
- Asking a type what it holds (George, 2026-12-23: to be weighed). Only a macro
  can, and what a program needs of it a macro writes in, for the types that
  apply it. Proposed by Claude: to stay with that; later perhaps ordinary code
  too, `for member in #Color.members`, which the compiler would write out, a
  `#` keeping it apart from the type's own names; never a program that carries
  the names of all its types.
- When the app's own file code, `Directory.range` and `Files.range`, moves to
  `Range/Files`. George reviews the library in depth then.
- Folders by subject in `Range/Compiler`, where 75 files stand side by side.
  Proposed by Claude: Graph, Reading, Meaning, Macros, Errors, Steps, Run and
  Machine. Counted by who calls whom, each asks only those before it, but for
  74 places where macros are run.
- The compiler, 35,262 lines of code, was read as a whole on 2026-12-24.
  Proposed by Claude, each tried on a copy that gave the same output: 233 loops
  written by hand become `for item in graph.items(of: call, .with)`, 448 lines
  fewer, and a check takes 3.5 in 100 longer once a function with @iteration of
  up to 60 steps is put in place of its call (`isShort`, Machine/Settle.range);
  `facts`, `holders`, `firsts` and `nexts` of the graph go, 15 MB less; a list
  begins with room for 4, and a build takes 3 in 100 less. Not worth it: macros
  as machine code, for a small program would take longer and tests need the
  runner; the routines of the machine code written in Range, five times slower.
- How UI is written: a discussion of its own, says George (2026-12-22). Until
  then View and the app change only where the language does. What he has said
  of it (2026-12-23): View is too big and says the same thing in many ways, and
  corners and color are modifiers of any view, not inputs of `Stack`:
  `Stack { … }.corners(12.0).color(blue)`. Both ways stand side by side today,
  `boundary:` and `color:` on `Stack`, `.shape(as:)` and `.fill(color:)` on any
  view. How modifiers work is to be talked about first.
Decided by George on 2026-12-23, being built:
- A program's `@vertex` or `@fragment` named as one of View's is not told apart
  from it: such an entry keeps its plain name in the text for the GPU. And one
  with an `easeTurn` of its own gives two functions of that name there; Metal's
  compiler, which would say whether that is right, was not at hand.
- `@…` in a call's error tells a program's own macro from a namesake by counting
  spellings (`ErrorCalls.range`), not by the one that is meant.
- Macros resolve as Datalog does. Built for what a macro asks of the
  declaration it is applied to; what it asks of another, `of.members`, is
  answered with what is there when its turn comes.
- `return` stays for now. Bits of an integer keep their functions,
  `flags.and(4)`, for `flags & 4 = 4` would read as `flags & (4 = 4)`; a shift
  by a negative number stops the program.
- To settle with `return`: the last line of a block given as a value gives it,
  `let a: { let b: 2;  b * 3 }`, where a function's needs `return b * 3`. And a
  call in a branch is only run in a function, `function f { let n: Int;
  n > 3 -> double(n: n);  return n }`, where in a block given as a value it is
  what the block gives, `{ n > 3 -> double(n: n);  n }`.

## Language and compiler

Wrong results or silence:
- A tree that is deep along a branch other than its last (300,000 forks to
  the left) is still released by one call per link, and ends the program
  with no message. A chain through the last member is released in a loop.
- In a program linked with C (`--object`), a function
  outside a type that is named as one of the C library's, such as `close`, is
  run in its place by all that C, and nothing is said.
- A compiled program whose calls go too deep ends with signal 11 and no
  message; `--now` says which call it was.

Refused, and should work:
- `keep(a: [1, 2], b: n)` of `function keep<T> { let a: Array<T>;  let b: T }`,
  where n is an Int<bits: 8>: "not compiled yet". T is taken from the list
  first, whose numbers could be of 8 bits.
- `{ Way.right }` given where `() -> Way` is asked for: it is read as a block
  with a value, not as a closure. It belongs to how a closure with no
  parameters is written.
- `state depth: deep`, "Not `let`", in Uses.range can be a
  `let` once the kept copy of range is newer than KeptMembers.range.
- A function for one type a generic is given, `extension File<Folder> { … }`:
  "extension requires a declaration name". So `write(value: Folder())` on a
  File<Folder> compiles, and answers `.isFolder` when it runs.
- `"\(problem)"` for a case without a payload, where another case has one.
- A generic argument is not found from the expected result (`nothing()`
  where `Int?` is wanted).
- A case's fixed value that is worked out, `case heavy: 10 + 1`, or is a
  list: "not compiled yet: the fixed value of 'heavy'".
- Between < >, a text, a list or a sum: `Grid<name: "a">()` of a
  `Grid<name: "b">`, and `Grid<width: 1 + 2>`. Numbers, true and false
  are compiled.
- The expected result does not choose among functions.
- A value that holds a binding, `let s: Stepper(quantity: $a.count)`, reads
  and writes `a` wherever it is used, so a call on `a` that is given `s`
  while it changes `a` is not refused.
- GPU code calls a function through its type's name, `Folder.home()`, only
  when the type holds nothing, as Math does.
- A Float that is not a number still comes in through a list C writes into, `memcpy(to: floats, …)`, and out of GPU code.
- `Int<signed: Bool.true>` is not `Int<signed: true>`; `Tagged<on: Bool.false>` is `Tagged<on: false>`.
- A method written in Range on Float cannot read its receiver.
- An enum method cannot give its receiver as a value.
- A constraint of declared types does not share their generic functions
  (`xs.map` on `T: Array<Int> | Array<Float>`).
- `first(named:)` on `#Construct.members`.
- A parenthesized condition at a line's start continues the line before.
- `1e-9`; a `"\r"` escape; `list[0]`; arrays joined with `+`; changing one
  member of an element in place (`xs.read(at: 0).x: 5` is refused).
- Values of a macro's types (`@fruit`): nested and generic types are not
  macro types, and a function that changes its receiver cannot be called
  through one. This is also why a `@scene` or a generic `@view` cannot be
  held, and why a held action has no state of its own.
- Calls with more than 8 arguments in some call forms (a plain call of 9
  Ints works; which form fails is not found).
- Not run at macro time: passing a state to a binding, and `.value` of a line
  that holds a calculation, `let payload: 3 + 4`, which is refused with "not
  run yet: what 'payload' holds".

Messages:
- A trap known before run (`15 / zero`) is reported only at run.
- A trap inside an interpolation reports the wrong column.
- `let v: Int | Bool` says "names a type, not a value".
- The unused-call warning misses calls that take a closure.

Macros:
- `#graph` in a macro applied to a function lands in the program, not the
  target; applied to a parameter it is refused.
- A macro applying another to its target needs the wrapper
  `extension #Construct.name { … }`.
- What a macro gives under a condition is not found through `T: @document`,
  also when every type has it, given or written. File reaches `opened` and
  `saved` through `fromFile` and `toFile` for this alone.
- In what a macro gives, `#Construct.name` is not taken as a generic argument
  or an optional in an expression: `Array<#Construct.name>()`,
  `Result<#Construct.name, FileProblem>.failed(problem)`,
  `#Construct.name?.absent`.
- `equatable` is written twice, for Construct and Enum: a macro cannot name
  two targets. A macro's slot has no default.
- `#Function.output` is absent for a function with a body.

Lifetimes of values holding bindings:
- `--now` does not run a function that puts a `$` of its receiver's own state
  into a place it is given.
- `state stepper: Stepper(quantity: $count)` beside `state count` is
  refused; `derived stepper: …` works.
- A kept derived result is not kept when it reads through a held binding.
- `h.at.x: 7` of a `derived h: H(at: $n)` is "not compiled yet: writing this";
  `h.at: …` works.
- The steps keep a derived of a construct, not one of an enum. What is written
  is told by the first field: `shop.cart.name: "b"` has shop work out again
  what reads `cart.count`. A type that an `@extern` or the GPU reads keeps
  none.
- Arrays, run-time strings and recursive enum fields are reference-counted.

Integer bit functions:
- No wrapping add, subtract or multiply; Sha256.range adds in an `Int` and
  masks, and holds a 32-bit word in an `Int`.
- Not in GPU code, and the runner in Range does not know them.

Test failing in check-compiler-native, which stops at the first:
`macro-grammar-field` expects `#Macro.target` on a Macro to be refused, and
Grammar/Macro.range declares `@builtin let target`. One of the two is out
of date; which is George's to say.

## What the compiler still holds

- Names of the language as texts: `bits`, `signed`, `lower`, `upper`, in the
  sizes of numbers and in `a..<b`. The macros it asks for are LanguageMacro.range,
  what it does itself is Primitive.range.
- Types known by their names: none. `check-compiler-run` holds it to that with a
  language whose types have other names. A message still
  says "GPU code holds Bool" (Metal.range).
- Floats are read and written through strtod and snprintf of the system.
- Two files of C are left, each built by clang: Server/Native/SecureListener.c,
  which speaks TLS for the server through the system's Network framework, and
  App/Live/Module.c, which hosts the app and takes in its new code (live reload).
  For the first Range needs a function of its own that the system may call:
  Network.framework calls blocks, on a thread of its own, and Range's counts of
  who holds a block of memory are made for one thread. The older TLS of
  Security (SSLHandshake, which Apple calls out of date) asks only for two plain
  functions, to read and to write, on the thread that calls it. For the second
  it needs to call a function by an address that `dlsym` gives, and a place
  that lasts as long as the program and that two loaded pieces share.

## The compiler in Range

- Range goes the whole way itself: from the graph to what names refer to, to
  steps, to a run (`--now`) and to machine instructions, with macros run by the
  same runner. No C is left in it. The last `range` with C in it is that of the
  commit before the one that took it out.
- `range run` runs a program from memory, but for one with a window, which is
  still written and started as a file and waits about 200 ms for macOS the
  first time. To try with George there: the same way for those. What may
  differ is their name in the menu bar and the Dock, `range`.
- What Range's machine code does not make yet, and says so at its place: a
  function of more than 16 MB of machine code, since each word of a large
  value is copied by itself; a
  value of a macro type (`@fruit`) that a generic type applies; a construct of
  more than 16 bytes that C gives back; a ninth input, or a list of texts, given
  to C. As a macro runs,
  `m.value = .present(1)` is not asked yet.
- A linked program has no names of its functions and no unwind tables, so `sample` and a crash report show numbers. An object
  made by Range names each function.
- Decided: a name is its spelling, where it is written and what holds it
  there. One graph says so (`Graph.range`), kept for the whole compile;
  there is no second one. In `macro m: Construct`, `#Construct` refers to
  the enclosing macro's target; each application supplies the declaration
  it stands for.
- `Means.range` says what each name means, asked of the graph. `Follow.range` follows what stands before
  a dot. Names that still wait: what a macro gives only
  when its body is run, `Vector(x: 1)`, and labels of an extern's slots.
  `arguments` in an `@app` means the function it hides for the same reason.
  Functions that call each other and give what holds itself,
  `function d { let n: Int;  return Box(item: d(n: n) + b(n: n)) }`, may be
  named or left to wait by which is asked first (13 of 18,000 made-up
  programs); no such value can be built. The
  text a macro builds is read into a graph of its own, which ends with it.
- The pair and separator checks skip `<` `>`, what follows a closer, and
  tokens inside `\( )`; reading refuses those. Neither sees text a macro
  builds: a `;` there can still separate nothing.
- As a value, a call's block that names no input cannot `return`:
  `p.go { return 1 }` is read, `let r: p.go { return 1 }` is refused with
  "values on one line are separated by ';'".
- The three token checks still read tokens.
- `fitsIn` says "does not fit" where `Float(n)`, `Byte("\n")` and
  `String("hi")` convert.
- A binding to the value a function is called on, `up(what: $Counter)` in a
  function of Counter, is "not compiled yet: a binding to this", and `--now`
  refuses it too.
- What a macro works out by a `derived`, `derived doubled: by * 2`, is "not run
  yet: '#doubled' here" where it writes `#doubled`; a `let` is written. So is
  `return macro`.
- The runner (`--now`) refuses a function given by its name, and a closure held
  in a construct or a case. What touches the place a call changes (`graph.overlap`) is not seen
  where a value holds the binding: `Stepper(quantity: $a.count)` given to
  `a.grow`; a compiled program goes on, and the runner stops where it is read.
- `value()` of an enum whose cases have fixed values, `case north: "N"`, is
  declared nowhere; the steps write it. The graph says
  what it gives (`fixedEnum`, `fixed`), and `--means` that `value` waits, for
  there is no line it could mean.
- `Crate(of: v)` for an `Int<bits: n>` or a `Vec<n: n>` of the function around
  it is not found: "'wide' requires generic n".
- `Crate(of: 5)` in the lines of Crate<T> itself is refused: that Crate is the
  one it stands in, and 5 is no T.
- Nothing is said of a slot and a line of one name, `function f { let a: Int;  let a: 3 }`.
- What Range's errors do not see yet: `#Parameter.type = .absent` asked twice;
  an application inside a `#graph` that fits two macros; `weight { mass() }`
  where one of two macros of a name gives `mass`.
- A `)` in a comment inside `\( )` closes the interpolation.

## Tests

`range test` runs the functions with `@test` (Testing/Core has the first).
Still in shell, in this order:

- The 605 refused programs of check-compiler-errors, -names and -validation,
  and Macros.txt: files beside what is said of them, all asked in one
  process. A trial took 1.9 seconds.
- Testing/Compiler/Native: a file with `@test` in place of a program whose
  output is compared, where it asks the system nothing.
- The parser, the listings and the language server, as tests that call the
  compiler's own functions. For that a test has to reach them: Range/Compiler
  is no library to import.
- What starts a process stays in shell: that range builds
  itself, the package, `range test` itself.
- A test cannot ask the system yet, for a file or the time: it says so and
  counts as not run. Made by Range's own machine code it could.
- A macro for an Expression can only be the language's `@expect`; one of a
  program is refused.
- Put off (George, 2026-12-23): laws, tests with inputs that Range fills
  with values, and says the smallest that fails.
- Asked of George: whether `"\(list)"` writes any value as a failing test
  shows it, `[1, 2]` and `Cart(items: ["apple"])`.

## Library

- No dictionary.
- Files (`Range/Files`): `move(to:)` to another disk answers
  `.other(18)`, "Cross-device link", where it should copy and then remove.
  `changed` is seconds since 1970: Range has no date. No FileSystem in memory
  for tests, and none for Linux. `@document` does not yet write `made` and
  `written` from a type's fields.
- Color: conversions as derived members (the externs are `@pure` now); hex
  with alpha and from text; Display P3; `sendColor` takes four floats.
- OKLCH hue, `sine` and `cosine` take floats, not an Angle. Length × Length
  is a Length, not an Area.
- Sine, cosine, power and root are 32-bit only. No checked float-to-integer
  conversion with stated rounding; `Int(f)` is refused.
- `@list` spells names a byte at a time; a value generic cannot hold names
  (`Space<axes: x, y>`), so spaces spell dimensions as text.
- `@extern` cannot return `String?` or take a construct over 16 bytes. A
  provided function missing from libSystem fails when the program starts.
- A program cannot declare an `@extern` that Core or View declares too, such
  as `arc4random` or `dlopen`: a call then fits two functions, though both
  are the same one in C.
- `range run` needs TMPDIR.

## GPU

- Not in GPU code: for loops, `let`, `state` and assignments in a block given
  as a value, derived locals, enums other than Bool, case tests, optionals;
  derived members only on `@metal` types.
- Metal's words are not checked (a local named `half` breaks the shaders),
  and Metal's error is not reported.
- Stages and Fragment shaders are named by text.
- Mandelbrot navigation samples on the CPU for lack of a GPU output buffer.

## View and app

- No view holds a binding or an action: views are known by hand-written ids.
- Differing view types meet as `@view` in a block's branches, a function's
  returns and a list's values. Not yet: a list begun with one type and
  appended with another (`state columns: [preview]`) must be made as
  `Array<@view>()`, and `Array<Stack>` is not taken where `Array<@view>` is
  wanted. `aView(of:)` remains at about ten places in View and its macros,
  where one concrete type must be read as `@view`: Range has no way to write
  a value's type beside it.
- The app passes `style` by hand (150 `style: style`): text does not read
  its font from the environment. Spacing is `gapOf`, a clear rectangle;
  there is no padding modifier.
- About 30 `send…`/`ask…` helpers name one Objective-C message call per
  argument shape; overloads by argument type can make them one name.
- `@scene(space: Plane())` does not work. No rotation, no min or max sizes.
- An alignment line is matched by a String and is a slot of Stack only.
- 87 `Rectangle(` remain where a stack can be the shape.
- No `@modifier<@view>` functions: `@view` emits the modifiers.
- The text editor lacks composed characters, IME and undo.
- The app keeps its own cameras (Scroll.range) beside View's lenses, and
  holds `Editable` states.
- Font edits are kept in a checkpoint file, not saved as a Range source.
- The introduction's graph layout is JavaScript at build time, and its code
  samples are read from `Website/src/lib/code-pieces.ts`, but for the four
  that only the app still shows, in `App/Introduction/code-pieces.ts`. The
  article's prose is written twice, in the app and on the website.

## Tooling, site and release

- `generate-code-roles.ts --view-only` asks for `--tree --names-all`.
  The compiler has neither, only `--outline`; the site keeps its previous graph.
- `range highlight` gives a `///` comment no role, and names inside a
  string's `\( )` none either.
- `range highlight` reads the language and the project a file is part of: 39
  milliseconds for a file of one line, 30 of them View, 86 for one that shows
  something and 227 for one of 3,600 lines. Nothing read is kept from one run to
  the next.
- `range lsp` answers colours, declarations, what a name is and what can be
  written at a place, and says what is wrong with the
  file being written, but not what a change does wrong to another open file. A folder that
  an `import` brought stays until another file is written in. After a change
  it lands what the macros of the whole program give anew; only what their
  bodies came to is kept (Bodies.range). It offers no keywords, and
  nothing after `import`. One expression of very many operators grows with the
  square: `a + a + …` of 4,000 terms takes 0.3 seconds to read and give its
  colours, one of 50,000 more than 30. Which folders make up Range's own sources
  is written in build-range and again in
  LanguageServer/OpenProgram.range.
- Website samples still show `macro name()`, `<let …>`, bare-name
  declarations and "RangeView".
- The introduction shows `@cyclic` as plain Range (`macro cyclic: State`
  emitting `binding #State.name: #State.value % period` through `#graph`).
  No macro stands before a member's value yet: the piece is only coloured by
  `--roles`, never compiled. George chose to show the design unmarked.
- The introduction no longer mounts `ViewGraph.svelte` (with its
  declaration map files) or `Processor.svelte`; they are left in place,
  unused, until the new ending is settled. Its sky closes to a point round
  the window's middle as Get Range comes up to it: still being tried.
- The introduction's Thing shows the name, then the three pairs of
  brackets on the returning line's two notes, over its sentence. Not heard yet, only seen:
  whether each pair sits on its notes is George's to judge.
- A downloaded `range` is signed ad hoc, not notarized. The repository has
  no README (George's decision). The release on GitHub is an older Range.
- Pico 2 firmware: RV32 lowering, target-width addresses, startup, UF2.
