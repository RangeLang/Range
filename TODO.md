# To-dos

Open work only. Each line was checked against the compiler and tests on
2026-12-21. What is built is in the source and tests, not here. The file
before that date is in git history.

## Being decided

- When a macro sees what another gives. Today a macro's code lands as soon as
  its body has run, so the next one that runs sees it. With `@one` and `@two`
  that each give a function `who` where there is none, returning 1 and 2, and
  `@sees` that asks whether there is a `who`:

      @one @two construct A { … }     // who() is 1
      @two @one construct B { … }     // who() is 2
      @sees @one construct C { … }    // sees none
      @one @sees construct D { … }    // sees it

  Between two files it depends on which is read first. If all that a round of
  macros gives landed together at its end, no order would matter: C and D
  would both see none, and A and B, given two functions of one name, would be
  errors. No program of ours depends on the order: with it reversed, every
  name in the compiler, the app and the tests means the same. To decide:
  whether that is the better rule.
- How a macro takes a list of names. Today `@children(of: Counter, names: x, y)`
  is written for `let names: Names`, a type no source declares: C knows it by
  its name and glues the names into the one String "x y", which
  `listNameCount` and `listName` take apart again letter by letter.
  `takesNames` in Reflection.range stands in for the same. Proposed by
  Claude, not accepted: an ordinary list, `let names: Array<String>` and
  `names: ["x", "y"]`.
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
- Accepted direction, not built: a macro on a member stands before it by
  emitting a binding in its place, "like a property wrapper, but nicer"
  (George, 2026-12-21). Everyone who names the member goes through the
  binding; the stored state is reached only through it.

      macro cyclic: State {
          let period: Int
          #graph { binding #State.name: #State.value % period }
      }
      construct Color { @cyclic(period: 360) state hue: Int }

  Missing for it: a `binding` emitted with a value of its own (today one is
  only received), an emitted member taking the name of the member the macro
  is on, and `#State.value` as the live stored value inside `#graph` (today
  `.value` is the initializer at macro time; proposed by Claude: name that
  `.initial`). Undecided: whether a write stores the value as given and the
  read wraps it, or the write wraps before storing.
- Dropping `return` fully, which George is thinking of (2026-12-22); to be
  talked about later, nothing is built until then. Much of it is there: `->`
  with a value leaves a function, in a branch, in a loop and as the last line.

      function age {
          let of: String
          for one in all { one.name = of -> one.age }
          -> 0
      }

  Of about 8,200 `return`s some 6,800 would need nothing new. Proposed by
  Claude, not accepted: `full -> grow()` leaves with what `grow` gives when it
  gives something (760 places; today it is done and the function goes on,
  which would be written `full -> { grow() }`, over 100 places); a last line without
  `->` gives nothing, so `items.remove(at: 3)` there only removes. Open: how to
  leave with nothing (640 places). A bare `list.count = 0 ->` was George's
  first idea, which he doubts; at the end of a line `->` says today that the
  action is on the next one. Claude proposed to keep the word for that alone.
- Whose name is meant where a program and a library both have one. Today
  `construct Point` in a program is refused, "declared more than once in the
  program", because View has a Point. A function of one's own changes what the
  library's code means: with

      function larger { let a: Int;  let b: Int;  a > b -> return a;  return b }

  View's calls of Math's `larger` run this one, and a program of these two
  lines is refused with 124 errors in 17 files of View. Proposed by Claude: as
  in Swift, a program's names are the program's alone. In it its own is meant,
  in a library the library's; a message that speaks of both says whose each is.
- Whether a program that shows something imports View, as it does JSON and
  Files. Today View comes with every program, also one that only prints: of
  the 8,596 lines read for a program of one line 6,655 are View's, and its
  names, Point and Size among them, are taken. `range build` of
  `@main { print(message: "hi") }` takes 350 ms, and 59 ms without View.
  Proposed by Claude: `import View`, in the file or in Project.range.
- Where a text ends. Today an open `"` runs on over the lines to the next
  `"`: the error stands lines further down, and in an editor what follows
  turns over while a text is being typed. Proposed by Claude: as in Swift, a
  text ends on the line it begins on, and a new line in it is written `\n`.
  No source has a text over several lines.
- Whether `print(message:)` and `append(value:)` hide their label, as in
  Swift: `print("hi")`, `list.append(3)`. About 2,000 calls.
- Where a name stands after its dot. Today `cat.` at the end of a line takes
  the first word of the next, so a half-written line is told as "Cat has no
  function 'print'". Proposed by Claude: a name stands on the line of its dot;
  a chain with the dot first on each line stays.
- Where a leading dot is enough. Today it is as an input of a call,
  `turn(way: .left)`, and in a test; `return .absent`, `now: .right` and
  `[Way.left, .right]` are refused. Proposed by Claude: it is enough wherever
  the type is known.
- Whether Range's own machine code comes into the project as an option,
  `range build --machine range Notes`, with C's as the default. It runs the
  native tests as C's does, and the app is 4.6 MB instead of 9.7. About 7,500
  lines of Range (`Range/Compiler/Machine`). Once it is the default, C's
  typing, code and evaluation, some 16,000 lines, can go. Proposed by Claude.
- Whether Zed starts `range lsp` in place of the Python server: a line in
  George's Zed settings and one in RangeZed's `scripts/build-zed-theme.sh`.
  Then `Editor/LanguageServer/range_lsp.py` and its test go.
- When the app's own file code, `Directory.range` and `Files.range`, moves to
  `Range/Files`. George reviews the library in depth then.
- Folders by subject in `Range/Compiler`, where 69 files stand side by side.
  Proposed by Claude.
- What an enum says of its cases: `Way.cases`, `way.name` and `way.value`,
  for `enum Way { case west = "w", … }`, in place of the `value()` that C
  makes and the `every()` a macro writes. Proposed by Claude, not answered.
- How UI is written: a discussion of its own, says George (2026-12-22). Until
  then View and the app change only where the language does.
- `&`, `|`, `!` and `^` on integers beside the named bit functions. On a
  Bool, xor is `!=`. Boolean.range says no other type may declare `&` or
  `|`, because C skips their right operand and joins case tests with them.
- A negative shift count traps; Swift shifts the other way. Chosen by
  Claude, not discussed.

## Language and compiler

Wrong results or silence:
- A tree that is deep along a branch other than its last (300,000 forks to
  the left) is still released by one call per link, and ends the program
  with no message. A chain through the last member is released in a loop.
- In a program linked with C (`--object`, as range itself is), a function
  outside a type that is named as one of the C library's, such as `close`, is
  run in its place by all that C, and nothing is said.
- A compiled program whose calls go too deep ends with signal 11 and no
  message; `--now` says which call it was.
- Compiling a loop that never ends and appends takes 734 MB before the
  100,000 steps tried at compile time run out, and 2.7 GB where several such
  calls are made. Probably each `append` copies the array and no copy is let
  go until the evaluation ends; not checked.
  `function f { state xs: Array<Int>();  state i: 0;  i < 5 { xs.append(value: i);  i: i + 0 };  return xs }`
  `@main { return f().count }`
- Every trap message is stored whole, with its source's full path: 17,109 of
  them are 1.9 MB of `range`, made of only 46 paths and 89 sentences. Stored
  once each they would take about 0.2 MB. Proposed by Claude, not discussed:
  a message names its file from the project's folder on, so a program does
  not hold the path of the computer it was built on, and the same sources
  give the same bytes everywhere.

Refused, and should work:
- `state depth: deep`, "Not `let`", in Uses.range can be a
  `let` once the kept copy of range is newer than KeptMembers.range.
- A function for one type a generic is given, `extension File<Folder> { … }`:
  "extension requires a declaration name". So `write(value: Folder())` on a
  File<Folder> compiles, and answers `.isFolder` when it runs.
- A case named by its dot in a payload without a name,
  `Result<Void, FileProblem>.failed(.missing)`; it is written
  `FileProblem.missing`.
- `"\(problem)"` for a case without a payload, where another case has one.
- A generic argument is not found from the expected result (`nothing()`
  where `Int?` is wanted).
- In a block given as a value: `let`, `state`, `for` and assignments, and a
  function calling itself.
- One rule finds the function a call or operator means (`calledFunction`,
  `operatorMeant` in typing.c), and it asks the rule every value is taken by
  (`accepts`). A literal's own rule is still written twice (`typeLiteral`,
  and `argumentAccepted` for choosing). The expected result does not choose
  among functions. Two top-level functions with one signature in two files
  are reported where they are called, not where they are declared.
- Names: the top-level declarations are listed once by name
  (`rangeGraphNamed` in graph.c) and a macro's applications are read from the
  macro (`rangeGraphApplying`). `sourceLookup` (typing) and `namedDeclaration`
  (resolution) still walk the enclosing scopes each in its own way, with
  their own words for undeclared and ambiguous. "Which argument fills which
  parameter" (`callInputs`) is worked out again at 11 places.
- The app's code was 72 MB and is 8 MB (2026-12-21): a copy, a retain and a
  zeroing were each written out in full where they stood, as long as the
  value, and a `@view` value is 2.3 KB. A value of 128 bytes or more is now
  copied and zeroed by a loop, a retain reaching more than two blocks is a
  subroutine per type as release is, and a call on a macro's values is one
  call to a subroutine per set of functions (`nativeFaceCall` in codegen.c).
  Still as before: the copy loop moves one word a turn where the code written
  out moved two instructions a word, unmeasured at run time; a member read on
  a macro's values (`fruit.name`) is still a switch that copies the value in
  each arm; `fit`, `place` and `resolve` in View/Layout.range are compiled 2
  to 4 times, once per set of defaults a call replaces (30 to 95 KB each);
  `append` is compiled in line at 1,218 places, 1.6 KB on average.
- A value that holds a binding, `let s: Stepper(quantity: $a.count)`, reads
  and writes `a` wherever it is used, so a call on `a` that is given `s`
  while it changes `a` is not refused.
- GPU code calls a function through its type's name, `Folder.home()`, only
  when the type holds nothing, as Math does.
- A Float that is not a number still comes in through a list C writes into, `memcpy(to: floats, …)`, and out of GPU code.
- `T: @boolean` cannot use `&`, `|`, `!`.
- `Tagged<on: Bool.false>` is not `Tagged<on: false>`; `Int<signed: Bool.true>`.
- A float as a value generic.
- A method written in Range on Float cannot read its receiver.
- An enum method cannot give its receiver as a value.
- `T.names` through a type parameter; `.names` names `Array` in C.
- A constraint of declared types does not share their generic functions
  (`xs.map` on `T: Array<Int> | Array<Float>`).
- A function declared inside a block that runs has no native code.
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
- One branch or statement over 1 MB of code.
- Not run at macro time: passing a state to a binding, and `.value` of a line
  that holds a calculation, `let payload: 3 + 4`, which is refused with "not
  run yet: what 'payload' holds".

Messages:
- A trap known before run (`15 / zero`) is reported only at run.
- A trap inside an interpolation reports the wrong column.
- An unnarrowed `state` optional reports the operator, not why it is not
  narrowed. `let v: Int | Bool` says "names a type, not a value".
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
- Range asks each call what it is given, and C's typing only the types: it
  still refuses what is right, `lend(into: $kept, n: $count)` with two states
  of one block, or a derived that only reads through a `$`.
- `--now` does not run a function that puts a `$` of its receiver's own state
  into a place it is given.
- `state stepper: Stepper(quantity: $count)` beside `state count` is
  refused; `derived stepper: …` works.
- A kept derived result is not kept when it reads through a held binding.
- The steps keep a derived of a construct, not one of an enum. What is written
  is told by the first field: `shop.cart.name: "b"` has shop work out again
  what reads `cart.count`. A type that an `@extern` or the GPU reads keeps
  none.
- C puts a derived in place wherever another reads it, so a chain doubles with
  each link and C refuses one of twelve, `derived b: a + a` and so on
  ("a function whose code reaches a trap or its data"). The steps call it.
- Arrays, run-time strings and recursive enum fields are reference-counted.

Integer bit functions:
- No wrapping add, subtract or multiply; Sha256.range adds in an `Int` and
  masks, and holds a 32-bit word in an `Int`.
- Not in GPU code, and the runner in Range does not know them.

Test failing in check-compiler-native, which stops at the first:
`macro-grammar-field` expects `#Macro.target` on a Macro to be refused, and
Grammar/Macro.range declares `@builtin let target`. One of the two is out
of date; which is George's to say.

## C that Range should say

- Names written in C: `many`, `environment`, `specializes`, `bits`,
  `signed`, `lower`, `upper`, `arguments`; `@narrows`.
- Types C knows by their names: `Array`, what `Direction.names` is
  (typing.c), and `String`, what a macro's `Names` holds (shapes.c). Range
  knows one, `Names` itself. `check-compiler-run` holds it to that with a
  language whose types have other names. Messages still say `Int<bits: 64,
  signed: true>` (Run.range) and "GPU code holds Bool" (Metal.range).
- `@literal` rules and literal words are registered by C; the condition
  type is found through `true`.
- Floats are read and written through strtof, strtod and snprintf.
- List literals: inference and insertion calls.
- setjmp and longjmp in the resolver and typer.
- `@many` storage grows by doubling from four; which derived results are
  kept; Array's `drop` reallocates twice per `remove`.
- The `ReturnCase` path in typing.c is dead.

## The compiler in Range

- Decided (George, 2026-12-21): the Range half's understanding of the program
  is the real one; C's is the duplicate to retire. A language change is made
  in Range first; unifying rules inside the C compiler is worth doing only
  where it shortens what has to be ported.
- Decided (George, 2026-12-22): Range goes the whole way itself, from the
  graph to what names refer to, to steps, to a run (`--now`), and later to
  machine instructions, with macros run by the same runner. C stays as it is
  and is what Range's results are compared with, until Range's own way covers
  the language; then C goes in a few large cuts.
- Decided: a name is its spelling, where it is written and what holds it
  there. One graph says so (`Graph.range`), kept for the whole compile;
  there is no second one. In `macro m: Construct`, `#Construct` refers to
  the enclosing macro's target; each application supplies the declaration
  it stands for.
- `Outline.range` and `Materialize.range` read files and macro-built text,
  write the arena nodes and say every refusal. C lowers loops, checks
  bindings and builds fixed enum values.
- C still resolves for compilation. Let `Means.range` take over, asking the
  graph every compile now keeps. `Follow.range` follows what stands before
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
- The runner (`--now`) refuses a function given by its name, and a closure held
  in a construct or a case. What touches the place a call changes (`graph.overlap`) is not seen
  where a value holds the binding: `Stepper(quantity: $a.count)` given to
  `a.grow`; a compiled program goes on, and the runner stops where it is read.
- `value()` of an enum whose cases have fixed values, `case north: "N"`, is
  written by C and declared nowhere; the steps write it again. The graph says
  what it gives (`fixedEnum`, `fixed`), and `--means` that `value` waits, for
  there is no line it could mean.
- What macros give lands in the graph, and the runner runs their bodies
  (`landMacros`). A compile takes it from there, says what `Errors.range` finds
  wrong with the program, and has C type only one where nothing is. C runs no
  macro, but still types the bodies of macros, which says why one does not
  run. Next: Range says what is wrong with a body, and C's typing of bodies
  goes (macros.c, shapes.c, and `validateTargetReferences` in resolution.c).
- evaluator.c is left only to work out what is known before a program runs, so
  that `let a: 2 + 3` is a 5 in it. `--as-written` compiles without it, but
  for generic values, cases and the names of an enum (`nativeLeaf`).
- `Crate(of: a.part)`, where a is a `T: Cat | Bird` and the part of a Cat is an
  Int and that of a Bird a String, runs with `--now`; a compile refuses it, for
  C has no way to write the T of that Crate. Nor does a compile know
  `Crate(of: v)` for an `Int<bits: n>` or a `Vec<n: n>` of the function around
  it, written with its T or not (Materialize.range, `found`), nor `made(of: 4)`
  where a `Crate<Int?>` is asked for and `function made<T> { let of: T; … }`, also
  written `made<Int?>(of: 4)`.
- `Crate(of: 5)` in the lines of Crate<T> itself is refused by a compile, for that
  Crate is the one it stands in and 5 is no T; `--now` runs it as a Crate<Int>.
- `Errors.range` says what is wrong with a program, asked of the graph before
  it runs (`--now`, `--means`), in C's words. Of the programs a compile
  refuses, `check-compiler-errors` counts how many Range does. Two types that differ
  only between `< >`, as in `Int<bits: 8> + Int`, are not compared yet, nor is
  what `@main` returns (`fitsIn`, `wanted`). Beside C it does not see that
  `Int` and `Int<bits: 64>` in two functions of one name are the same. C says nothing of a slot and a line of one name,
  `function f { let a: Int;  let a: 3 }`, and says of `let k: k` that k
  needs an initial value. `size = .present(let x)`, `!=` and `!(…)` tell Range
  that size is there, and not C.
- A `)` in a comment inside `\( )` closes the interpolation.
- Sources containing NUL are read from C a byte at a time; `nextafter` can
  go. The reserved spellings are rebuilt for each macro text.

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

- Not in GPU code: for loops, derived locals, enums other than Bool, case
  tests, optionals; derived members only on `@metal` types.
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
  samples are read from `Website/src/lib/code-pieces.ts`. The website's
  uncommitted edits removed `notes`, `phrase` and `roundTrip`, which
  `App/Introduction/introduction.ts` still asks for: `build-range-app` fails
  from the checkout until one side follows the other. The article's prose is
  written twice, in the app and on the website.

## Tooling, site and release

- `generate-code-roles.ts --view-only` asks for `--tree --names-all`.
  The compiler has no `--names-all`; the site keeps its previous graph.
- `range highlight` gives a `///` comment no role, and names inside a
  string's `\( )` none either.
- `range highlight` reads the language and the project a file is part of: 39
  milliseconds for a file of one line, 30 of them View, 86 for one that shows
  something and 227 for one of 3,600 lines. Nothing read is kept from one run to
  the next.
- `range lsp` answers colours and declarations, and says what is wrong with the
  file being written, as far as Range's own errors know it: not what only C
  refuses, and not what a change does wrong to another open file. A folder that
  an `import` brought stays until another file is written in. It does not
  say what a name is under the pointer. After a change it lands the macros of
  the whole program anew where a name needs one, as every `.count` of an Array
  does: 35 of the 155 milliseconds until 3,600 lines have their colours. Zed
  starts the Python server until its extension names `range lsp`. Which folders
  make up Range's own sources is written in build-range and again in
  LanguageServer/OpenProgram.range.
- Two samples in the website's `code-pieces.ts`, lines 69 and 90, still say
  `Float<bits: 32>(value: 1.0)`: write `Float<bits: 32>(1.0)`, the value has
  no label.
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
