# To-dos

Open work only. Each line was checked against the compiler and tests on
2026-12-24, those on the website, the introduction, tooling and the release on
2026-12-21. Read in the source only, not tried: the 16 MB function, the file
of C, the names that wait, what is timed or counted, what a window does. What is built is in the source and tests, not here. The file
before that date is in git history.

## Being decided

- A row of a list is known by the thing the loop was given it for, and the loop asks for no
  key (George, 2026-12-25). Still by their place: rows that a function or a held closure
  makes, things without a text in them, and what stands behind a `@fruit` in a thing is not
  looked into. It costs 2 in 100 of a layout and 19 KB in each program with a window.
- A loop lends the elements of its list, `todos.each { $todo in TodoRow(todo: $todo) }`
  (George, 2026-12-25), after `filter`, `sort`, `reversed` and `slice` too. Missing: to take
  the thing out of its list by what was lent; the list that a test found; a list in a place that
  may change as the loop runs, `rows[i].each { $one in … }`. A row that changes its thing still
  has to be handed a closure where the list is kept in a file, as in Examples/Todo.
- Of a list of more than 50 rows only those near the window are laid out (View/Lists.range). All
  are still made: a click among 10,000 takes 38 ms, and what is known of each takes memory,
  227 MB in all for so many. What says whether a view is still the same is a function for each
  type, 24 KB of a small program and 115 of the introduction; one for all, with a table for each
  type, would be smaller. What a `@layout` of one's own puts more than 100 points outside of its
  row is not seen while the row is out of sight.
- Range on Linux, for a server and for what others run (Convex runs WebAssembly or a Linux
  program): the file form ELF and some fourteen small things a program asks of the Mac are
  missing. Later, says George (2026-12-25), once what one writes is settled; and then a Raspberry
  Pi Pico 2, whose chip is a RISC-V, to play with.
- Before anything deeper George reads the compiler, to see how it fits what Range is
  (2026-12-25). Built so far (2026-12-27): a type is one thing in the graph, what it is and what fills its names, `Array<Int>`
  once however often it is written, and following a thing gives its type (Compiler/Meaning/Kinds.range, Follow.range). What is
  known of a type still stands beside it, in lists: which fields it has (`fieldKinds`, Compiler/Steps/Steps.range) could stand
  with the type; how large it is and whether a binding is in it (`strides`, `spotsFrom`, `haveBindings`, `holding`,
  Compiler/Machine) goes by a second list of types, the machine's own, `Kind_`, which also has what is no type, as an address.
  To be talked over: things are numbers in it, `word(of: held(holder:
  line, fact: .value))` some 1,600 times, where `line.value.word` could stand; the 404 loops written by
  hand; words known by their letters, `"bits"`, `"upper"`; what a program does is said
  three times, for the machine, for macros and tests, and for the graphics chip.
- What a function, a construct or a line is stands three times: in Grammar for macros, `let output: @nominal?`; in the graph as
  `enum Fact` (Compiler/Graph/Graph.range); and in Compiler/Macros/Reflection.range, which turns one into the other by letters.
  Grammar alone should say it, and the compiler ask `function.output` as a macro does. In the same way it knows 25 macros by
  their letters (Compiler/Graph/LanguageMacro.range), asked in some 200 places.
- For later, says George (2026-12-26): arguments with names, `./hello name: Ann`, which the program reads by them. The `body` of
  an `@app` cannot call `arguments()`, for it is derived; the app has a line `let words: arguments()` and reads that.
- The compiler is written in Range, but not in Range's way. George, 2026-12-26, calls what Range does semantic compression, and
  wants no tables and no caches in the core: each thing said once, and what follows from it follows by itself. Today the parts of
  the compiler keep some 620 lists, 100 of them in the graph (Compiler/Graph/Graph.range), most of these an answer kept by hand, the
  type of a thing or what a name means; it has 15 `derived`, 11 of them fixed numbers, and one macro, `@caseIterable`. Wanted: a
  thing is a construct as Grammar has it, what follows from it is a `derived`, and the language remembers that. What it needs for that
  is there since 2026-12-27: things that are one and know each other from both ends (`@relationship`), and a `derived` that is remembered
  wherever its value stands. A small model of the graph, 150,000 things that have each other, costs twice as much so as with tables (243
  against 123 million instructions, 40 against 21 MB): a list's `each` counts every thing it shows, every answer has a number of writes
  beside it where one for the thing would do, and a thing takes 260 bytes. No `derived` with inputs: that is a function (George, 2026-12-26).
  Tried outside the repository (2026-12-28): a small compiler of a name, a line and a value that know each other from both ends, 1,059 lines
  that read a file and ask what a name means, of which type a value is and what is wanted of it, without a list beside the things. Of the
  236,866 names of the compiler itself 99.6 in 100 mean the same to both, of those of View 98.1; it runs no macros and tells no mistakes. It
  takes 48 ms for View where today's takes 54, 279 against 215 for the compiler, and 298 MB against 240 there. It grows beside today's in a
  folder of its own until both say the same of all files and tests, and then today's goes (George, 2026-12-28). In this order: it reads a
  program and loses nothing; it runs one; what macros give; what is wrong in one; the steps that today's machine half is given. What is new
  in the language meanwhile has to be said in both. The first four are done (2026-12-29), outside the repository, in 5,140 lines: of 565
  programs of the tests 510 come out right and none wrong, the others take too long or need what it does not run yet, mostly functions of
  C; of 1,138 programs with a mistake it points at the same place as today's in 572 and says nothing of some 500. It is too slow, half a
  second for the macros and mistakes of Examples/Todo, which today's builds in 0.2: a macro's body is walked through value by value, and each
  is some 8,000 instructions. The fifth is being tried: the code that runs a program writes down as steps what is known only when the
  program runs, so that running and compiling are one description. 409 of the 565 come out the same so. Missing: a closure or a binding
  that a thing keeps, and running the steps, which would make macros fast. Asked: whether each line knows who reads, sets and holds it.
- Things that refer to each other (built 2026-12-27). `@one construct Page { … }` is one thing wherever it is handed on: it is not copied,
  whoever has it changes it, and `=` asks whether two are the same one (Range/Language/Macros/One.range). A relationship is a
  macro on a member of each side that names the other, as SwiftData has it (George, 2026-12-27): `@relationship(with: Book.authors) state
  books: Array<Book>()` in an Author and `@relationship(with: Author.books) state authors: Array<Author>()` in a Book; who adds on one side
  has added on the other, and both are one thing each (Macros/Relationship.range, an ordinary macro). Settled with it (George, 2026-12-26
  and 27): something has something, and no word for a relation is added to the four kinds of members; a book can be without an author. That
  two lists are one fact is never guessed: `Person.favourites` and `Book.readers` have the same shape and are two. Who may change a state
  is no rule of the language but a macro's, "well that's why macros exist then" (George, 2026-12-27): `@access(.locked) state balance: 0` and
  the two lists of a relationship ask `#State.uses`, which places of the program use it and which of them change it, and say what is wrong
  there.
  - `@access` takes the kind of access (George, 2026-12-27: "you pass in access type like .locked .public etc"): `.locked`, which
    everybody reads and its own type alone changes; `.private`, which its own type alone uses; `.project`, which the project uses that it
    is written in, and not who imports that. The last two stand before a function, a construct and an enum too ("this seems okay, if
    anything we can add later", George, 2026-12-28). An extension is the type itself there, and so is a type that stands in it. What is
    private is printed all the same, and `ann.marks.append(1)` on a private list is refused also where `function marks.append` is for all.
    No `.public`, which everything is without a line, and no `fileprivate`: a program can be cut into files in any way.
  - `with:` is always written, on both ends: "you need with cause what exactly are you linking to" (George, 2026-12-27). Left out at one end
    it is said twice, once at each.
  - The side with one at most is set, `bread.shelf: attic` and `bread.shelf: .absent`, and the macro asks the member's type which of the
    two sides it is on (George, 2026-12-28). A construct says so of any state of its own, `function mark: { let _ new: Int;  mark: new }`,
    which `ann.mark: 5` runs. A part of a state that is changed, `ann.address.city: "Wien"`, does not run `function address:`, and nothing
    says so. Where a T may be of several types, one of which has such a function, it is "not compiled yet".
  - Two that have each other stay until the program ends, for a thing goes when nobody has it any more. So does one that a remembered
    `derived` gives itself, `derived top: { parent = .present(up) -> up.top;  Node }`: a million of those that live shortly take 65 MB.
  - What is to be gone for good is taken off each side by hand; SwiftData has a `delete` for that. A whole list that is given where both
    ends are lists, `mort.authors: [ann, ben]`, is looked through once for each thing in it.
  - `--now` does not run them, "not run yet: a construct that is one".
  - A binding that is kept leads into such a thing too, `Checkbox(checked: $chore.done)`, and whoever has the binding has the chore. Not
    yet: one to all of such a thing; one of an `Int?` that is given what is always there, `Maybe(n: $page.n)`; and one that a plain value
    in it gives of itself, `let c: page.row.count()`, "what this value binds here cannot be told, so it cannot be kept".
  - "Not compiled yet": one that holds nothing, a list or an enum that is one; a call that is lent an element of a list in one and may reach
    that same thing. A relationship with a type that has a T, `Array<Node<T>>`, is refused.
  - `remove` looks through the whole list. `p.row.text: p.row.text + "a"` copies the text each time.
- A plain construct's `binding`, kept in a thing, leads to a place and not to the one who stands there: after a sort or a `remove(at:)` it
  is somebody else. `$people.add($Person)`, in a function of Person, where the other keeps what it is given, is refused, "not compiled yet: a
  binding to all of this that is kept": the one at hand stands apart in its function, each field for itself. Still wrong: where `people`
  has a link to Ann already, a function that is given `$people` and `$Person` and changes her both ways loses one of the two changes.
- Of the graph's lists that repeat what its `things` say `wordsAt` and `spellsAt` are left: a build without them takes 3 in 200
  longer (tried 2026-12-26). They can go once a thing says its word itself.
- `Int("42")` is a function that is called like a type (Core/Int.range, and Core/Digits.range for Float), and no other type has
  one. How a number is read out of a text belongs to what says how one is written, `@literal` of `@integer`, or to decoding.
  George, 2026-12-26: it might be too early. It is settled with encoding and decoding, and no more functions like it are written
  until then.
- Of a closure that is held, missing: one that takes or gives a `T` of the type it
  stands in, `construct Row<T> { let row: (T) -> Int }`; and what a condition around
  it found, `p.f = .present { … }`, is not known in it. `Rule { true }` for a
  `let _ run: (Int) -> Bool` says "Rule has no other input without a label". A `derived` that
  calls a kept closure is worked out at each read once a closure of that kind writes a state, and
  one that comes out of a type with names between < >, `r.give().act()`, is not refused in it.
  A function may keep a closure it is given, but View and Sound do not say
  `TextField(…).onSubmit { … }`, `.click { … }` on any view and `Pad().below { time in … }`
  yet. After `.map(.name)` nothing may be called: `.map(.twice())` is refused
  with how it is written, and `.contains(.age > 3)` with "nothing here says which enum".
- A macro on a member stands before it by emitting a binding in its place,
  "like a property wrapper, but nicer" (George, 2026-12-21). Everyone who
  names the member goes through the binding; the stored state is reached only
  through it.

      macro cyclic: State {
          let period: Int
          #graph { binding #State.name: #State.value % #period }
      }
      construct Color { @cyclic(period: 360) state hue: Int }

  Built for a state of a construct (Compiler/Macros/Stands.range). A write keeps
  the value as given and the read wraps it (George, 2026-12-23), so 370 in a hue
  of 360 is kept as 370 and read as 10, and equals a hue of 10. Missing:
  `$color.hue`, which is refused; a binding handed on should read 10 and write
  as given. So is a function that changes what it is called on,
  `color.hue.grow()`. No macro is run for a line of a function, which is refused
  too. The order in which macros are written says nothing, except for two that
  stand before one state: the nearest works first, so
  `@cyclic(period: 360) @doubled` is cyclic of doubled.
- A friend by a normal `binding friend: Person?` (George, 2026-12-23) works for
  a plain `state`: given, turned with `ada.friend: $cleo`, let go with
  `.absent` (Compiler/Steps/Loose.range). It is the place, as every binding is:
  `ben: Person(name: "Zoe")` gives Ada another friend. Open:
  - People in a list. A list moves them, so `$people[1]` is refused for a friend. A relationship does it, `@relationship(with:
    Person.friends) state friends: Array<Person>()`, and makes a person one thing wherever they are.
  - `=` of a value with a binding is refused, for it may go round for ever between
    two who are each other's friend; a text of those two does, and stops with "calls
    go too deep". Proposed: two bindings are equal when they are bound to the same
    state, and in a text a friend is written one step deep, the friend's own as `$…`.
  - What a binding is given is written into what it leads to, so nothing says the friend of
    one who is reached through a binding: `who.friend: .absent` is refused, and
    a function of Person does it, `who.leaves()`.
  - What a test found in an element of a list is not handed on, `rows[0] =
    .circle(n) -> grow(n: $n)`, nor written in a function that stands in the branch:
    "not compiled yet: writing 'n'".
  - `all.count: 7` where `all` is a `T` that turns out to be a list says "not compiled yet:
    writing 'count' of this value", and not that a list's count is derived.
  - A binding a function is given, `binding who: Person?`, is not turned, nor
    let go: `who: .absent` is refused where `who` was given a Person.
  - Of `binding chosen: Int?` in a construct `$chosen: .absent` empties the state it is bound to and `chosen: .absent` lets go of it, the only
    `$` left before what is changed. By George's rule (2026-12-30: a binding is changed as a state is) the plain one should empty it, and to let
    go wants a way of its own to be written. To be settled.
- `Person` in a function of Person is the one it is called on, where a value stands, and the type where a type does (George, 2026-12-27);
  `#` is for macros. In a line that declares it needs brackets, `let before: (Person)`, for `let before: Person` says what one is.
  Missing: all of `Person` in a closure that is held, which says to name it before the closure; and `Int.twice()` in an extension of Int,
  "not compiled yet", as `b.twice()` is.
- What an enum says of a case: `way.name` and `way.value`, for
  `enum Way { case west: "w";  … }`, in place of the `value()` that the compiler makes.
  Proposed. The list of the cases is decided, below.
- Modules and projects. Decided by George (2026-12-23), being built: what a
  module is, `@project` and its imports are there. Plain `Int` is the size the
  program's project says, in its libraries too, and a library that needs a size
  writes it, as the size of a file and a time in nanoseconds need 64 bits; a
  message writes `Int` for that one and the rest out. An `Array<Int<bits: 64>>` given to an `Array<Int>` in a program whose Int has
  32 bits is told as "not compiled yet" and not as a mistake. What a project says of
  itself are members that the macro reads, all but what differs left out:

      @project(
          imports: [View, Shapes],
          types: [Int<bits: 32>, Float<bits: 32>]
      )
      construct Notes {
          let icon: NotesIcon()
          let identifier: "com.example.notes"
      }

  `types` of a module that a program imports count for nothing in that program, and nobody says so. A type that is not there,
  `types: [Nope<n: 3>]`, is told as "the argument 'types' of @project is not known at macro time".
  What a module shows of itself is a macro, later;
  modules of others come last. Proposed, and built so: beside the
  project only a folder of the module's name is looked into. A library is read
  as far as it is used, but of View any `Text` or `Stack` still brings half:
  `Layout.range` names the drawing of letters, `Cut.holds`, and that the fonts
  and Metal. The app's project and the construct with `@app` are two, each
  with a name of its own; whether one construct is both is open. An app of the Mac made of a
  project, `range build Notes -o Notes.app`, that lies in the project's own folder brings along
  what links lead to, and the next build looks for sources there. That Range.app was built without
  the command in Examples/RangeApp/Toolchain is told by nobody. A project and a type in it cannot
  have the same name.
- Asking a type what it holds (George, 2026-12-23: to be weighed). Only a macro
  can, and what a program needs of it a macro writes in, for the types that
  apply it. Proposed: to stay with that; later perhaps ordinary code
  too, `#Color.members.each { member in … }`, which the compiler would write out, a
  `#` keeping it apart from the type's own names; never a program that carries
  the names of all its types.
- George reviews `Range/Files` in depth when it is used more.
- A formatter: nothing breaks a long line up by itself, so that each input of `@project(…)` stands on a line of its own.
- The compiler, 35,262 lines of code, was read as a whole on 2026-12-24.
  Proposed, each tried on a copy that gave the same output: 233 loops
  written by hand become `graph.items(of: call, .with).each { item in … }`, 448 lines
  fewer, and a check takes 3.5 in 100 longer once a function with @iteration of
  up to 60 steps is put in place of its call (`isShort`,
  Compiler/Machine/Settle.range); `facts`, `holders`, `firsts` and `nexts` of
  the graph go, 15 MB less. Not worth it: macros as machine code, for a small program would
  take longer and tests need the runner; the routines of the machine code
  written in Range, five times slower.
- `fruits.each { fruit in … }` is the loop, and `for` is gone (George, 2026-12-24). What
  is left of it: a line in an `each` cannot give the value of the block it stands in, `let at:
  { list.each { one, i in one = 5 -> i };  -1 }` ("the result of this closure requires Void;
  found Int"); a program's own `each` on Array clashes with the language's; `map`,
  `filter` and `count` of a span make the list first; Zed's grammar does not know `...`. A
  loop that writes the list it goes through counts, `[0..<all.count].each { at in … }`.
- A program that is changed while it runs, "like how Svelte HMR works" (George,
  2026-12-24). `range run` does it for one with a window: the next program takes the
  place of the one that runs and finds its windows open and each state with its value,
  by the names of the views and the states (Range/Next); the web waits. The same is
  still to come for the music, which has a way of its own (Examples/Live), and for a
  server. An edited `state count: 5` does not
  show in the window's own view, which keeps what it has, and of two windows one that
  was closed opens again. Of the 0.37 s from saving to the new program nearly all is
  the compile, which makes everything anew; the program grows by 0.7 MB with each save.
  A window looks for the next program ten times a second only.
  Talked about and put off (George, 2026-12-30): a change with a mistake in it should take nothing away. The one that runs goes on
  and says the mistake in its window, where only the Terminal says it now; and where the next one stops by a mistake of its own, the one before it
  goes on with the states it had, where the program ends now. The music is to use the same, and then Examples/Live can go.
- A small app is built out of View's library, not of its own lines: of Examples/Find.range, 15 lines, the build reads 153
  sources of 13,600 lines anew each time. Measured on 2026-12-26, in millions of instructions: reading them 390, landing
  their macros and written numbers 610, all else, the program with what it uses of them, 660; of the smallest program 92, 57
  and 69. By names nearly every function of View is used (only 5 % are not), so reading less of it gives little. What would:
  the library read and landed once, and kept.
- Sound (George, 2026-12-24): a modifier of the view it belongs to, louder as
  that scrolls into the window, with something that sets it off and maths of
  one's own; then a place in the app where a changed line changes what is
  playing, as in Strudel; and something around it, such as a scale, for every
  note. A sound is a function of time, as a
  picture is one of a point, `function wave { let time: Float;  … }`, and larger
  sounds are made of smaller ones, as views are. `Waterfall().sound(Water())`,
  `Button("Save").sound(Click(), on: .press)` are there, `import Sound`, with `Loop`,
  `Beats`, `tone` and `Scale`. `.below(900)` and
  `.above(1800)` take from a sound what is higher or lower. `.reverb(0.3)`, with rooms of one's
  own, `.echo(every: 0.3)`, `.chorus(0.5)` and `.drive(0.5)` are there, all worked out in Range
  (George, 2026-12-25). An amount that changes stands around the sound, `Filtered(Pad()) { time
  in … }` and `Bent(Pad()) { value, time, ear in … }`. An echo costs the whole sound once more
  for each time it comes back; a drive makes a quiet sound louder and a loud one softer. A room
  that takes only the low tones, or that swells, cannot be said. Missing: `Ball().sound(Rolling()) {
  ball in ball.speed / 10.0 }`; `Space { … }.reverb(0.3)`; how a modifier is written outside of View, not as
  `extension @view { function sound { … } }`, says George, who thinks of another system
  for modifiers and will tell it. The player ends where nothing is heard, so the first
  click after that may ring late; headphones that are taken out while it plays were not tried.
- A space under everything (George, 2026-12-24): `Space` in place of `Stack`,
  `Scroll` and `Lens`, of three dimensions, in which a page is a plane. What can
  be seen or touched goes inside, what cannot comes after it with a dot: the
  layout, which says where things go and is how a page is flat; a sound;
  reverb, which is the room. A space that holds more than it
  has room for scrolls, with nothing to write. What scrolls is the place one
  looks from, `Walk().camera($camera)`; a maze is many things
  with places, and of four dimensions a cut is shown. Decided (George,
  2026-12-24): a space holds things, and `Field { point in … }` gives each point a
  colour. George wants one thing behind views, shaders, Blender's nodes and Gaussian
  splats. Settled as the direction (George, 2026-12-24), to be tried on whole
  programs, the file browser and the font app first: everything one sees is a Space, filled
  with things or with a colour for each point, and each thing in it is a Space
  again. Very many points are things in an `each`, `[0..<60000].each { n in
  Dot(star(n)).position(orbit(n)) }`, a splat is a small Space whose colour fades from
  its middle, a node is a line of code. What there is (George, 2026-12-25): `Space { … }` for
  things with places of their own, `Stack(.x, gap: 16) { … }` for things in a line, which is a
  Space with that rule and whose axis may change as it runs, `Grid(columns: 4) { … }`, `Wrap { … }`, `FirstFit { … }` and
  a rule of one's own, `Space(things, by: { one in Position(…) })`, for any other, and
  `Field { point, size in Color(…) }` for a colour at each point, worked
  out by the graphics chip. A Space scrolls where it has less room than it takes, and is looked at
  through a camera where a state is to say from where, `Walk().camera($camera)`; with `zooms: true` two fingers zoom.
  Not yet: a depth and a direction. Not tried: a real pinch in a window, and whether `range run` hands the camera on to the
  next program. Zoomed out it stands at the top left and not in the middle. What a space cannot take of a
  scroll goes on to the one around it at once; it
  should stay with the one it began in until the fingers leave. Where all fits again, the place
  one was scrolled to is forgotten. What is wider than its Space's frame scrolls and does not stand out of it;
  the introduction lets it, with a room less than none (`look.beside`). A thing moved by its own position makes its Space larger, so one that
  the camera itself moves, `Sky().position(y: camera.position.y * 0.5)`, moves the end too. A camera says where it was told
  to look and not where it looks: after `camera.position: Position(y: 1000000)` the end is seen, and `camera.position:
  camera.position - Position(y: 300)` moves nothing; so too when what it shows gets shorter. What stands left of 0 or above
  it is not measured and cannot be scrolled to, so a ring around `Position()` stands over the title above it.
- How things stand in a space. George (2026-12-26) wanted one word for `Space`, `Stack` and `Field` first, and then asked
  whether they are that bad: a layout is to be more structural, a rule that is said of what stands beside each other.
  Settled: what nothing lays out stands at the same place, one over the other, and the three words stay (George, 2026-12-26:
  "we can always change it later, I just want to get to somewhere stable"),
  each one such rule and only with what belongs to it. In a `Space` each thing says where it is; in a `Stack` each begins
  where the one before it ends, and a gap, with the sizes added along its axis and the largest taken across it, in as
  many dimensions as there are; in a `Field` each point says what is there. That is built: `.layout` is gone,
  `Stack({ wide -> .x;  .y }, gap: 8) { … }` turns a row into a column. A layout of one's own is a construct and no function, and there
  is no other way (George, 2026-12-27): a view whose body is a Space with one closure, `@view construct Ring { let radius: Length;
  let _ things: Array<@view>;  derived body: Space(things, by: { one in Position(…) }) }`. `Stack`, `Grid`, `Wrap` and `FirstFit`
  are such views too (Range/View/UI/Layout). In such a layout a thing that grows gets the whole room, and `gap` along .z does nothing.
  Counted in 25 small apps (2026-12-26): of 438 places where a thing stands in some relation, 183 are about two neighbours
  (below, beside, the gap), 112 about a thing and what it stands in (the room inside its edge, as wide as it, in its middle),
  102 about a whole group (the middle of its line, what is left, equal shares, as high as the highest, columns over several
  rows: each a sum or a largest), 41 about the thing alone. `Stack` says 240 of them by its own meaning, `Space` 13,
  `Field` none, and about 100 are said with a dot.
  A space is looked at through a camera, `state camera: Camera()` and `Space { … }.camera($camera)`, one thing for
  a page and for a room with no scroll beside it (George, 2026-12-26), needed only by who steers it or wants to know where one is,
  `camera.position.y`, `camera.zoom`. The code of an old View in the introduction's whirlpool, `@space(dimensions: "xy") construct Plane {}`
  (Examples/RangeApp/Samples/HoleView.range), is wrong too, says George, and becomes code of today then.
  For later, a thought of his: spaces that are not flat, and first one whose edges meet, so that a scroll which leaves at the
  right comes in at the left. A board tried so (2026-12-26) puts each thing at the turn next to the camera and sets the camera
  back by a turn in `goes`. The space should say of itself that its x and y go around, as `@cyclic(period: 360)` does for a hue.
- One way for each thing. George (2026-12-28, "probably priority number one") wants "an AI friendly language": quickly referenced, quickly
  found, minimal, no fluff; and sees in the several ways to do one thing "the oop style creep from swift-flavored origins". That a function
  in a construct changes it, `basket.add(price: 3)`, is no fault. The words stay as they are: a page of Range that says what `let`, `state`,
  `derived` and `binding` mean was tried, and so was a language with only two of them, and neither gives anything (George, 2026-12-28). It is
  the frameworks that set the example, says George, and Range's own do not yet: `text.words` stands beside `text.lowercased()`,
  `prices.count` beside `prices.sum()`, `<T: @view>` beside `@view`; and `@one` that a program writes itself is a way to share a thing
  beside `binding`, which only tests use. Lists are the first gone through (George, 2026-12-30): `rows[0]` is the place, and stops where
  there is none, `rows.element(at: 0)` is for what may be missing, and who wants a shorter word writes it. `read(at:)` and
  `write(at:value:)` are to go too and are still there: in what a macro gives, nothing says `[ ]` of the one at hand, `#Construct[at]` is
  "Construct has no member '[]'", and `Array[at]` would tie `@collection` to Array. The website's black-hole and thing call `read(at:)`.
  Asked: whether Core and View are gone through as well, and whether `@one` is kept for `@relationship` alone, as `@many` is for the list. Of 68 programs written in Range for the first time 23 built at once, and none of the
  others began a line with a wrong word: 15 asked a list or a text for what it lacks.
- Several things in order are one idea, says George (2026-12-26), and want one shape in the graph; no library has code of its own for it. A
  block has its lines, what stands before it says what they are for, and it always declares (George, 2026-12-28): after `construct Bag` they
  are what every Bag has, after `@main` what is done, after `Stack` its views. A list is written `[ ]`, always: that a `{ }` fills what only
  asks for an `Array` is wrong, says George, `Bag(owner: "Cleo") { "water" }` with `let _ things: Array<String>`, and still so today. Asked:
  whether a construct asks for a block by its type, `let _ inside: Block<@view>`, and a `{ }` goes nowhere else but to a closure. Who asks
  for one thing takes the first, and two without a condition are refused; who asks for several takes all, `each` gives one for each and a
  condition one or none; who asks for something to do runs the lines. One thing never stands for a list, `[night]` is written. Not so yet:
  `[a, b]` and such a block are two shapes in the graph, so `[ ]` takes no condition and no `each`; an app collects its windows with two
  functions of its own (View/App/Window.range), a block with a label gives an input no list, `Card { … } footer: { … }`, nor does a closure
  that gives one, and of two values in a closure the last one counts. No closure in a Stack: it has its things, and a closure is for what
  happens later or again. Wrong: a function that gives nothing but calls itself behind an arrow, `n > 0 -> { does(n);  again(n: n - 1, does) }`,
  counts as giving something, and as a line of such a block it is "not compiled yet: Int given nothing"; `count { any { 1 } }`, whose T
  nothing else says, points into the library, "Array.range:9:1: not compiled yet: a value whose type is not found".
- A block belongs to what stands before it: a condition runs it for as long as it holds, `->` once, `each` for each element, a
  button when it is pressed. A loop gets no arrow and no word of its own; `return`, `break` and `continue` end it, as they do
  (George, 2026-12-26). The compiler still reads a line `x { … }` as a loop first and makes it a call once types are known
  (Macros/Closures.range, `isCall`).
- What seventeen programs met that were written with the new words of layout by someone who did not know them (2026-12-26).
  Wrong: a function that gives a view loses its states or gets those of another when one
  before it goes, `Stack { on -> Named(name: "a");  Named(name: "b") }`, unless it hands on its call, `let madeBy:
  thisCall()`. What they wrote first and Range refuses:
  `.position(town.at)` and `.frame(size)` ("'position' takes 0 arguments; 1 supplied"), `speed * seconds`, `speed.x: -speed.x`,
  `last.position + last.size`, `Size()` as a sum begins. Told at a line of View and not of the program: `goes`, `click` or
  `drag` that take something else, a plain `state n: 0.5` in a Field. A photo wall and a table need all of their things at
  once, which only a `@layout` has, and nothing tells of it. A click is not told where it was. A function that takes the same
  as the type it is called as is never run, and nothing says so.
- What ten first programs that were written to try Range still lack (2026-12-26): `wait`, a text over several lines, a comma
  behind the last line of a list, a number written with two places, a dictionary. What the examples could not say with the
  library's words: what stands for an absent value (`all.largest()` of an empty list is absent, so `reduce(initial: 0)` is
  shorter), `padded` with another letter than a space, whether a text begins with another, the last place of a letter in a
  text, a number written in base 16. Small and large letters: old Greek with breathings, `ı`, `ſ` and Azerbaijani `ə` stay as
  they are, and a short text with one letter outside of a to z takes 1 µs.
- What twelve whole apps of 2026-12-28 lacked beside that: to move an element of a list and to ask where one is (`swap`, `index(of:)`),
  `all.remove(ann)` and `all.contains(ben)` of a plain list, `trimmed()`, `dropFirst()`, pi in Math, `return` in the closure of a button.
  `larger(a, b)` without `import Math` is "no declaration for 'larger' in the loaded sources; did you mean 'largest'?", where a name of View's
  gets "View has one: import View". A relationship that is given one thing twice, `songs: [five, blue, five]`, has it once and says nothing.
- Range's own libraries cannot say `Int(text)` or `Float(text)`: "a library that comes with the language calls none so"
  (Reading/Library.range), since which files of it are read is decided by names, before types are known; read whole each time, the smallest program
  would take 37 ms to build in place of 18. So a number is
  read out of a text by hand in Server/Request.range, JSON (`whole()`), Next, View (RANGE_SCROLL, RANGE_TIME, RANGE_CLICK)
  and Sound.
- With two libraries that each have an `@view`, `function f<V: @view>` refuses a view of the program, "Card does not apply @view".
  `() -> Space` and `() -> Body` do not tell two functions of one name apart, "not compiled yet: calling", and `({ … })`, a closure
  without inputs in brackets, is read as a value.
- A type in a type is a type like any other, `Page.Note?`, `extension Page.Note { … }`. Some messages still say its bare name,
  "declared more than once in Note"; no `@test` stands in it; in the functions of an enum in a type the value at hand is
  `Side`, and `Page.Side = .left` is refused there.
- For a name that nothing has `lenders` (Meaning/Means.range) goes through every line at the top of its file: 2,400 locked members
  in one file take half as long again.
- A `state` that was tested is what was tested until something may have written it. That is asked by names, before types are
  known (Meaning/Since.range), and Uses.range asks the same by types. Not yet: a binding that was tested.
- Things in a room are wanted ready to use, as SwiftUI has shapes (George, 2026-12-26), and are `Cube` and `Sphere` there (George,
  2026-12-27). `Rectangle` and `Circle` stay, without hurry, until there is a way to say one of the other: a circle is a slice of a
  sphere, a rectangle one of a cube. A Frame says where a thing is and how much room it takes, and nobody sees it; a
  scale is a number, or one for each axis, and no type; a rotation is an angle for each pair of axes.
- `@vector` (Core/Vector.range) gives a type whose members are numbers of one type the math of all of them. Not yet: `size * 2`
  in place of `size.scaled(by: 2)`, `size.along(.x)` for a layout; and Color, over its channels, and Corners, over the corners,
  still say theirs by hand. Found while it was made: a whole number as the usual value of a Length, `let z: Length(0)`, costs a
  check at each place that leaves it out, 16 KB in Examples/RangeApp, so `Length(0.0)` is written; a macro that refuses a type
  cannot point at the member it is about; and `#Construct` as a value fails in a type that has a number in < >.
- A set of colors of Range's own, as SwiftUI has one, made of even steps round a sphere of colors (George, 2026-12-26):
  twelve of 30° in EvenLCH, red at 30, orange, yellow, lime, green, mint, cyan, sky, blue, violet, magenta, pink at 0;
  brown is a dark orange, teal a dark cyan, gray the axis. George chose the lightness of each by eye, each as strong as a
  screen shows it there. Missing: the same twelve for a dark ground, which George chooses in Examples/Palette; those of a text, for light and for dark windows; and how they are written, `.color(.red)`.
- What can run at the same time is to be known of the graph from the beginning (George, 2026-12-26, looking at Bend 2), and not
  found out again in several places of the machine half: two things have an order only where one needs the other. That is one
  question, `needs` (Meaning/Uses.range), and what lies outside the program, a print, a file, the clock, is a place that is
  touched as any other. Loops are asked so; two calls, `leaves(…) + leaves(…)`, are not yet. What a line does that a type
  fills by itself, `construct A { let n: ticks() }`, is not among what making an A touches: where `ticks` prints, a function that makes
  one is told that it performs no effect, and a `derived` may make one. And two places still answer for themselves, `isGivenChange` and
  `Ways.mayWrite`. The compiler
  makes the functions of a program so, by a `map` (Machine/Shares.range); that it looks for mistakes meanwhile is still
  written by hand, with processes (Machine/Beside.range). Next it reads files at once, and two calls that call themselves
  run at once: tried by hand in C, `leaves` takes 0.22 s in place of 2.1 on
  ten cores and 0.8 % more where
  none is free; who holds what, stops and the stack are only thought through. Of 578 calls that stand side by side in
  Examples 292 need nothing of each other, but none of those is heavy.
- Many functions write only to remember what they found, and the graph cannot tell that from a change.
- How far `@builtin` can go, and whether it can go altogether (George, 2026-12-26: later): 38 functions and members in
  Steps/Primitive.range, the operators of numbers, texts and conditions, and 26 macros that are only words the compiler asks for.
- How UI is written: a discussion of its own, says George (2026-12-22). Until
  then View and the app change only where the language does. What George has said
  of it (2026-12-23): View is too big and says the same thing in many ways, and
  corners and color are modifiers of any view, not inputs of `Stack`:
  `Stack { … }.corners(12.0).color(blue)`; today that is `.shape(as:)` and `.fill(color:)`, of
  any view. How modifiers work is to be talked about first: is a member marked, does
  a macro say how a modifier is handled (George, 2026-12-24)? Proposed:
  a member marked `@modifier` may be given after the dot, and whoever declares it
  handles it, Text its size, a Space the place of what is in it. Put off by George
  (2026-12-24) until all else is settled.
- Gestures are a library of their own, not for View alone (George, 2026-12-24): a
  gesture knows only points and times, and a point may have three numbers, so that
  a hand over a chip like the MGC3130 is read as a finger is. View's button is
  built on the first of them, a tap. How a view is given one is a modifier, and
  waits with them.
- Icons, "like SF Symbols but for Range" (George, 2026-12-24): `Icon(.plus)` and
  `weight: .bold`, View/UI/Symbols/Icon.range. That is fine for now, says George
  (2026-12-24). A program has to be able to add its own: once everything is a Space, an
  icon is a small one with lines in it, `extension Icons` adds one, and a macro on the
  enum, `@iconSet`, sees that each gives an icon. The order of a line
  is that of the pen, for one that draws itself later, which George wants, and more than
  one colour.
  A colour one can see through is brighter where two strokes cross, as in every Path
  of more than one segment. The app has an `Icon` of its own, its artwork. What View
  drew before went with the file browser (3f15e29c has it) and is to be made anew as
  icons: a chevron, a magnifying glass, a ring, a folder, a page, a chat bubble; a
  circle as a stroke and round corners are missing.
- Range is only its introduction, all of it in Range (George, 2026-12-24), over the
  whole window, with its icon, About and Install Range. A file browser and an app that makes
  fonts are programs of their own among the examples. The font maker's line to type in is cut
  at the edge, for a field is one line. Range's own letters wait until George opens the font maker,
  who knows what they are to look like (2026-12-25). The app is Examples/RangeApp, with About
  Range and Install Range in the menu and Install at the page's end (George, 2026-12-25).
  Escape closes no window, and a picture is only of a program's first one. Installing was tried
  in homes made for it, not in a Range.app that was downloaded: macOS runs one that was not moved
  yet from a temporary place, and there the button asks for it to be moved. Nothing goes out
  before George says so.
- The Mandelbrot dives for a minute, 281 trillion times, as each doubling asks for 16
  steps more at each point. Taking many steps at once, where a point is still close
  to the one followed exactly (bilinear approximation), would let it go far deeper.
Decided by George on 2026-12-23, being built:
- A program's `@vertex` or `@fragment` named as one of View's is not told apart
  from it: two of the name `quadFragment` stand in the text for the GPU, and
  nothing is said. Metal's compiler was not at hand.
- `@…` in a call's error tells a program's own macro from a namesake by counting
  spellings (`Compiler/Errors/Calls.range`), not by the one that is meant.
- Macros resolve as Datalog does. Built for what a macro asks of the
  declaration it is applied to; what it asks of another, `of.members`, is
  answered with what is there when its turn comes: `@counts(of: B)`
  on A does not see what a `@counts(of: C)` on B, after it, gives to B.
- Bits of an integer keep their functions, `flags.and(4)`, for `flags & 4 = 4`
  would read as `flags & (4 = 4)`; a shift by a negative number stops the
  program.
- `return` stays for now. To settle with it: the last line of a block given as
  a value gives it, `let a: { let b: 2;  b * 3 }`, where a function's needs
  `return b * 3`. And a
  call in a branch is only run in a function, `function f { let n: Int;
  n > 3 -> double(n: n);  return n }`, where in a block given as a value it is
  what the block gives, `{ n > 3 -> double(n: n);  n }`.

## Language and compiler

Wrong results or silence:
- `@builtin derived count: String` beside `@many` slots is not refused, though only a whole number
  can say how many there are; another name says only "no primitive is implemented".
- In a program linked with C (`--object`), a function
  outside a type that is named as one of the C library's, such as `close`, is
  run in its place by all that C, and nothing is said.
- A `derived` that makes a thing that is one itself and changes another one, `derived t: { let b: { found -> books[1];  Book() };  b.reads() }`,
  is not refused, nor one whose function does, `function odd { let new: Book();  books[0].reads();  return new.read }`, nor one that hands what
  it changes to a closure, `via { b in b.reads() }`, nor one with a function that calls itself on what an optional holds, `up = .present(one) ->
  return one.adds(1)`; every other is. One that changes what another `derived` made anew is refused, and need
  not be. And one that calls a function which writes in a Book it made itself has all others that read a Book worked out once more.
- An operator that a type writes is a call of its function (Meaning/Signs.range), and may change what it is asked of, or print. It is
  not yet asked all that a call by a name is: `one + 1` is refused on what a test found, where `one.plus(1)` changes it;
  and a `derived` that compares two lists, or two values of a T, may print where the `=` of what they hold does. A type has the
  operators that it writes (George, 2026-12-28). Asked: whether only a line in one that changes what it is asked of is refused,
  `coins: coins + more` in the `+` of a purse.
- An element of a list is taken out for some calls and put back after. What a second name writes into it in between is lost, and
  what it reads there is as it was before the call; nothing is said of either. So it is for a call on what a kept binding leads to,
  `v.row.adds($all[1].n)` with `let v: View(row: $all[1])`, where the whole list is out if it stands in another list; and for one that
  is given a closure which has the list by another name, `all[1].runs({ hold.all[1].n: 7 })`, or which writes the element by a kept
  binding and only reads another list of the same kind. Everywhere else two names are one place; `sum.up($sum.n)`, written directly,
  is refused.

Refused, and should work:
- `let press: Press { house.ann.pet: $max }` in a function, where `house` and `max` are its states, "holds a binding to 'max' and cannot
  outlive it", though it does not; `state press` works.
- A closure in a list cannot be called where it stands, `steps.all[0]()` of an `Array<() -> Int>`: "call target is not a function". With
  `let first: steps.all[0]` before it, `first()` works.
- A part of what was found in an element of a list cannot be lent on, `$made.holds[n]` after `way = .made(made)`: "nothing can be bound to
  that yet".
- A function of C that never comes back cannot say so: `@extern(symbol: "exit") function ends { …;  return Never }` is "not compiled yet".
- An element of a list cannot be lent to a function of one of several types, `shapes[1].puts(to: $rows[0], 7)` of an `Array<@shape>`:
  "not compiled yet: BindingTo<Array<Int>, @Array<Int>> given Array<Int>". On a value whose type is known it can.
- One of several types given for a T, a `@shape` for `<T: @solid>`: "not compiled yet: calling 'gets' of this value". It should say that not
  every `@shape` is a `@solid`, or work where it is.
- `return { late -> 1;  2 }`: "return does not take a value block", where `let`, `derived` and an input take one.
- A part of what a call gives of a thing that is one cannot be lent, `turn(page: $p.me().page)`; `let q: p.me()` first works.
- `"\(one.items.map { x in x.count })"`, where `one` is of a T that nothing limits, stops the compiler itself, "InText.range:197: no
  element at -1"; `one.items.append(1)` of such a T is "not compiled yet: a number whose width is not known here".
- One mistake, two messages: a T whose types do not all have the member, `to.marks.append(1)`, where one of them has a function
  `marks.append` of its own.
- A whole number where a Float is asked: `Float(1 / 2)` is 0.0, where `1 / 2 * pitch` is
  half of the pitch; a function that calls itself and gives `1` beside; `reduce(0, …)`
  over Floats.
- A block with a condition given to a `many<T>`, `many { a -> 1;  2 }`, says "a closure
  stands where one is asked for".
- `%` of two Floats.
- A function for one type a generic is given, `extension File<Folder> { … }`:
  "extension requires a declaration name". So `write(value: Folder())` on a
  File<Folder> compiles, and answers `.isFolder` when it runs.
- `.next()` where a `Grid<width: 4>` is asked: "not compiled yet". `.none` given to two
  functions of one name. `let a: .geist` says "which enum", for nothing says the type.
- A closure given to a construct in the `#graph` of a library's macro: "not compiled yet:
  calling '{ … }'". A piece of code that reads a name can say "read before its declaration".
- `return -n` in a function that gives an `Int?`: "not compiled yet: '-' of this value".
- Two functions of one name, `<N: @integer>` and `<N: @float>`: "not compiled yet: calling".
- `one.eat(by: 1)` on a value of an open `S`: "a number whose width is not known here", where
  `Int(1)` works. A macro's function that gives a `#Construct.name`, called on a `@fruit`, says
  "Apple for Pear" where it is built.
- A generic argument is not found from the expected result by `return nothing()`
  or in a list, `[1, nothing()]`; as an argument or an input it is.
- Between < >, a text, a list or a sum: `Grid<name: "a">()` of a
  `Grid<name: "b">`, and `Grid<width: 1 + 2>`. Numbers, true and false
  are compiled. A name whose type is written, `Grid<axis: Way = .north>`, is a type to its own lines: `axis = .south` says "'axis'
  names a type, not a value", where `<bits: Int = 64>` is a value. A macro cannot ask what a type is given there.
- The expected result does not choose among functions.
- A change through a binding in what a call gives, `made().page.counter.more.up()`, and
  in an open value for as long as one line, `open.content().action()`: a `let` first,
  or a function of the value itself.
- A value that holds a binding, `let s: Stepper(quantity: $a.count)`, reads
  and writes `a` wherever it is used, so a call on `a` that is given `s`
  while it changes `a` is not refused; nor is `a.grow(by: Stepper(quantity: $a.count))`.
- A block behind a type with a T of its own does not say what T is: `Lone(by: 1) { 1;  2 }` of `construct Lone<T>` says
  "cannot infer type parameter T"; `Lone<Int>(by: 1) { … }` and `Lone(by: 1, [1, 2])` work.
- A member with a usual value says nothing of a type: with `let all: Array<T>()`, `Held(name: "a", all: [1, 2])`
  says "cannot infer type parameter T of 'Held'"; with `let all: Array<T>` it works.
- Where nothing says the type, an enum's cases on both sides, `[.low] = [.high]`, and `![]` are only "not compiled yet: a value whose type is
  not found", and the place that is told is one in Range's own library.
- GPU code calls a function through its type's name, `Folder.home()`, only
  when the type holds nothing, as Math does.
- A Float that is not a number still comes in through a list C writes into, `memcpy(to: floats, …)`, and out of GPU code.
- `Int<signed: Bool.true>` is "not compiled yet: making Int"; `Int<signed: true>` works.
- `return g.second()` is refused where another line of the same value binds a state that ends,
  though what is given binds none; `return g.b` is not.
- A list as it is written, given where a `@collection` is asked, `many(a: [1, 2])`:
  "a list where another type is asked for". One that has a name works as machine
  code, and `--now` says "not run yet: 'count' of this value": there a list does
  not say of what it is.
- What a macro gives with a type of its own for each, called on a `T: @fruit` whose types give different things: "not
  compiled yet: calling 'named' of this value". `leaves` (Steps/Settle.range) takes a value of a wrong kind without a word.
  One view that has a `padding` of its own, with other inputs, makes `padding` refused on every `@view` of that program.
- A `Pear?` is not taken where a `@fruit?` is asked, though a Pear is where a `@fruit` is.
- A derived value that reads a `@fruit` is worked out at each read once a type with
  names between < > applies the macro: it may hold a binding
  (Compiler/Steps/Kept.range).
- A constraint of declared types does not share their generic functions
  (`xs.map` on `T: Array<Int> | Array<Float>`).
- `first(named:)` on `#Construct.members`.
- `fruits[]` says only "unexpected ']' in expression".
- A list that is written out has room for more than it holds, and one of bytes begins with room
  for four, where it could begin with more.
- `all: all + [n]` in a loop copies the list each time, where `append` does not.
- What a line holds has no type in a macro that asks for it: `member.value.each { one
  in … }`, `member.value[0]` and `member.value.element(at: 0)` are "not
  run yet". Given to a function that says the type it works, `first(all:
  member.value)`; one of another type is then said where it is used, not where
  it is given.
- A line that calls a function of its own type, `let b: twice()`, has no `.value`
  for a macro: "not run yet: calling 'twice' of a type".
- A macro cannot write a case, a list or a construct it was given into its code:
  `@told(way: .left)` and `#way` say "cannot splice a compile-time enum value".

Messages:
- `derived deep: 1 + fields.map { one in one.deep }.largest()` says "'deep' has no result to take", though what is wrong is that the largest
  is an optional. `function f { let n: Int;  n = 0 -> return 0;  return of.map { one in f(one) }.element(at: 0) }` is told with half a type,
  "Optional<…>", and `n = 0 -> return Crate(of: 1);  return Crate(of: f(n: n - 1))` with "1:1: not compiled yet: a value whose type is not found".
- Of two functions that call each other, `return 0` in one and `return 1.5` in the other, the order in which they stand says whether both give a
  Float or the second is refused.
- `[1, 2].map(twice)` stays refused (George, 2026-12-24: two ways for one thing, and the
  label of `twice(n: 1)` would be lost without a word), and says what to write. For a function
  of a type it is still wrong: `list.map(Ann.greets)` says two things and offers
  `Ann.greets(who: who)`, which is refused.
- `({ a -> 1;  2 }) + 1` alone on a line gives a number that nobody uses, and is not told.
- Nor is a `state` that nobody ever sets, which might as well be a `let`: 29 lines of the compiler itself.
- Once a program says `c = .present(p) -> p.n: 3`, a `$` that is missing in `other(l[0])` is answered with letters out of another place, "this
  is no state … state b: l[0]) } let .[](".
- A column counts bytes: behind four Georgian letters it is 8 too high.

Macros:
- `#graph { a = b }`, a comparison held as a piece of code, is refused; so is `other.#n.append(7)` where `n` is a text of the macro's
  (`other.#State.name.append(7)` works), and `#State.type.name`, for a member may have no type that is said.
- A macro that is given a member, `let with: State`, can ask its name, type, construct and macros. `with.parent.functions` does not wait
  for the macros that give some of them, and what a given type or list holds is "not run yet: 'members' of this value".
- `.map(.name)` in a macro is "not run yet"; `.map { one in one.name }` works.
- A macro cannot hand on a member that it was given: `@linked(with: #with)` in its `#graph` says "the argument 'with' of @linked is not known when the
  program is built". A type in a type that it is given, `Array<Shop.Book>`, has the name `Book`, without `Shop.`, as it is printed: asked for later, a `path`
  beside `name`; the name of
  `Array<(Int) -> Bool>` comes out as `Array<->>`, and what a closure takes and gives cannot be asked.
- What a macro asks with `#State.uses` it asks last: it gives no code after that. A function cannot say `diagnostic(…, at:)` for it, nor ask
  `.uses`, `.name` or `.parent` of a T that is `Function | @member | @nominal`. Where the program does not say which type a T is
  that is written through, "not compiled yet: who changes 'balance' of Account, where this value may be of several types"; asked for a
  construct with values, `Grid<width: 5>()`, it is "not run yet". What a `@test` function changes is told by `range test` and the editor,
  not by a build. `diagnostic(…, at:)` takes nothing that stands between `< >`.
- A macro that asks for the type of a body, `body.type`, stops the build with "not known here" where that ends in something a macro wrote. An
  input that has a beginning, `let room: Sides()`, and is read in a piece that is put into the macro's code is "read before its
  declaration".
- `#graph` in a macro applied to a function lands in the program, not the
  target; applied to a parameter it is refused.
- A macro applying another to its target needs the wrapper
  `extension #Construct.name { … }`.
- A piece of code a macro holds cannot be a type of its own or an optional:
  `let made: #graph { construct Draft { … } }` says "a block that runs declares
  functions", and `#graph { Int? }` "declarations on one line are separated by
  ';'". Written in the macro's own `#graph`, both work.
- `equatable` and `comparable` are written twice, for Construct and Enum: a macro cannot name
  two targets. A macro is told what a case carries (`EnumCase` in Grammar) but cannot write one by its name, `.#one(mine)`, so
  an enum with such a case writes its own `<`.
- `hasInitializer` of a line `let act: () -> Void` is true, and asking for its `value` then stops; of a case that carries a
  closure it is false.
- A macro is told no type for a member that is a closure, so `(Int) -> Int` and `(Int) -> Bool` compare as equal there.
- What the cases of an enum say is one table in the program, and in one of more than 1 MB it stands again for each, since an
  address reaches no further: that of the operations five times in `range`, 82 KB. Asked case by case as before, and then for the whole enum: a list,
  what is worked out, `10 + 1`, a field that is a `@fruit`, and what a case carries beside a number, a text or a Bool.

Lifetimes of values holding bindings:
- `state stepper: Stepper(quantity: $count)` beside `state count` is
  refused; `derived stepper: …` works.
- A `derived` is remembered where its value stands, in a list, an optional or a case too (Compiler/Machine/Kept.range). Worked out at each
  read are: a short one of an element of a list that reads in a thing that is one, `derived double: twice(book.pages)` in `shelves[0]`; one of
  a value that is given to a function which is not put in the place of its call, or that is seen only as a `@fruit`; one
  asked in a loop on all cores; one behind a loose binding, `T?`; one of a list that stands in the program as it is, until that is changed;
  one that reads a `binding` its function was given; and all in `range test` and with `--now`. An answer that is a text or a list stays in
  memory as long as the list whose element it is of.
- `h.at.x: 7` of a `derived h: H(at: $n)` is "not compiled yet: writing this";
  `h.at: …` works.
- The steps keep a derived of a construct, not one of an enum. What is written
  is told by the first field: `shop.cart.name: "b"` has shop work out again
  what reads `cart.count`. A type that an `@extern` or the GPU reads keeps
  none.

Integer bit functions:
- No wrapping add, subtract or multiply.

## What the compiler still holds

- Names of the language as texts: `bits`, `signed`, `lower`, `upper`, in the
  sizes of numbers and in `a..<b`. The macros it asks for are
  Compiler/Graph/LanguageMacro.range, what it does itself is
  Compiler/Steps/Primitive.range.
- A very large or a very small Float takes long to write, 1e200 5 µs, for it is done with numbers
  of as many digits as it has. An ordinary one takes 0.2. A macro that is given a Float of 64 bits
  and writes it as one of 32 rounds twice.
- One file of C is left, built by clang: Server/Native/SecureListener.c,
  which speaks TLS for the server through the system's Network framework.
  For it Range needs a function of its own that the system may call:
  Network.framework calls blocks, on a thread of its own, and Range's counts of
  who holds a block of memory are made for one thread. The older TLS of
  Security (SSLHandshake, which Apple calls out of date) asks only for two plain
  functions, to read and to write, on the thread that calls it. For the second
  it needs to call a function by an address that `dlsym` gives, and a place
  that lasts as long as the program and that two loaded pieces share.
- A list of values of a type with names between `<` and `>`, written without
  them, `[Box(v: 1), Box(v: 2), …]`, costs the square of its length: 200 of them
  1,280 million instructions, 400 of them 3,950. What `v` is given says which
  `Box` each is, and to find it each asks the list what it wants, which asks all
  the others. The kinds in check-compiler-growth go with their length.
- A list whose elements are known stands in the program as it is in memory, but
  for one with texts or lists in it (16,000 texts take 0.2 seconds and 90 MB to
  build), and one of a kind that any `@extern` of the program takes by a plain
  `let`: C writes in such lists. A program that lends C an `Array<Int>` makes all
  its lists of `Int` as it runs.
- `function one { return [ … ] }` with 8,000 numbers takes more than 2.5 GB to
  build, `let all: [ … ];  return all` next to nothing.

## The compiler in Range

- Where the time of a build goes (2026-12-28; Examples/Todo 195 ms, the introduction 410). Some 1.7 ms for each 1,000 things in the graph,
  whatever they are; of six ways to make a part of it faster none brought more than 2 in 100. So a build only gets shorter where there is
  less in it:
  - Who reads, sets or holds what takes a quarter of all work: 22 files with 6,400 lines ask it, each in its own way
    (Meaning/Uses.range, Steps/Kept.range, Errors/Changes.range and others). If the graph knew it once, the others would only ask.
  - 34 of the functions that `@view` gives are the same for every view, 50 ms of the introduction. To write them once there would have to be
    `extension @view { … }`, one block for all that is a view, which is refused.
  - View is 7,900 of the 11,000 lines of libraries that Examples/Todo reads; 1,000 lines are about 18 ms in every app.
  - What a name means and which type something is of is written into the graph as it is asked, so what comes after the reading cannot be
    asked from several cores; two or three of fourteen have work.
- To remember what a `derived` gave takes 1,000 lines of the compiler (Steps/Kept.range, Steps/Unseen.range, Machine/Kept.range) and 8 in 100
  of a build of the introduction, whose pictures take 4 in 100 longer with it than without. It helps where one costly value is asked often.
- A loop whose closure calls `.sum()` runs on one core: which type `Element(0)` makes there is not known when that is asked
  (Steps/Apart.range). `.largest()`, `.sort()` and `.joined(by: ",")` do not hinder it.
- So does one whose closure hands on a closure that writes the element of its round, `[0..<n].each { at in walk(tree) { it in sums[at]:
  sums[at] + it.n } }`: the inner one would take the list for its own on each core (Machine/Settle.range, `writesFurther`).
- What a function is given with `$` and only reads is counted as held for as long as the call runs. As a plain input it would cost nothing
  (Machine/LookedAt.range leaves out every binding).
- `--check-holders` has all on one core, so what goes wrong between several it does not see. Of a call on one of several types in a closure
  it says "what 'adds' gives is not known", and goes on.
- Which macro stands before something is told by the letters of its name (Meaning/Marks.range), not by what the name means.
- `range run` runs a program from memory, but for one with a window, which is
  still written and started as a file and waits about 200 ms for macOS the
  first time. To try with George there: the same way for those. What may
  differ is their name in the menu bar and the Dock, `range`.
- What Range's machine code does not make yet, and says so at its place: a
  function of more than 16 MB of machine code; a construct of
  more than 16 bytes that C gives back; a ninth input, or a list of texts, given
  to C. As a macro runs,
  `m.value = .present(1)` is not asked yet.
- What still makes programs large: each kind of view costs one 8 KB. A view holds each large
  `@environment` value by itself. A `.map` whose closure takes a wide value along is made twice, once for all cores, and each
  field of that value goes along in a block of its own: one line of the compiler took 230 KB so. What a call
  gives back in 14 registers is stored and then copied to where it lives. A function of the
  graphics chip gives back several numbers one by one, `thread float &o`, where one struct
  would take a third of the room.
- Many kinds of view that each hold several others cost more than the square of their number
  to compile.
- What a value of several types may be is met as a program is laid out: 100 types that each make the next take
  44 ms to build, 200 of them 110.
- `people.first { … }`, `contains` and `filter` take each element out whole to look at one of its fields, where it has more than some seven
  texts and lists: about 155 instructions for each instead of 10. Made and tried by itself (2026-12-29), not brought in.
- `one = Line?.present(Line)` in a function of Line binds a new name `Line` and is always true, and nothing is said of it.
- `--check-holders` says "what 'put' gives is not known" of a binding to an element that is kept.
- `--check-holders` says "'twice' is Int, and the graph says twice" of a macro's
  `derived twice: size() * 2`, and the like at 1,880 places of the tests, nearly all of them
  in View's Layout, and of a function in a function. The programs run right. A `range` that is built with it stops on real programs, "this value, whose
  line is not found" (Settle.range with Examples/Todo).
- A list that is asked for more room than there is, `all.resize(to: 4000000000000000000)`, ends a compiled program with a
  crash and without a word; `--now` goes on.
- A name that nobody declares makes `range` read what lies in the folders beside the program's, where there are at most a
  hundred: three seconds where they hold many files, 0.06 otherwise.
- A library, and the language's own folder, is read a file at a time, as far as it is named (Reading/Library.range). What stands in a file
  costs every build that reads it, also where nobody calls it, and an app names nearly all of the language. What came between December 26
  and 28 cost it 3 in 100; laying a program out before any of it is settled brought that back.
- Making the font maker takes 131 MB where it took 91, since loops are laid out for all cores.
- What a call is given may write another field of an element than the call reads: in `line(in_: type(of: at), name: n)` `line`
  reads `things[at].first` and `type` writes `things[at].known`. The list is then kept as it was when the call began, and
  copied each time: 7,000 things take 78 ms and not 1. A place ends at an element (Compiler/Meaning/Uses.range), and could go
  on to its field.
- A view with a state called `states` is refused with "cannot assign to parameter 'states'": a function that @view writes
  has an input of that name.
- `range test --now` ends with "Run/Run.range:1585:40: no element at -1" for a test that says `arguments().count`.
- `--now` runs all but what asks C and how many bytes a value takes in memory (`stride`). It does not know
  `programFile(at:)`, and is slow where a long list is written one by one, as sound is. A function that is called on an element of a list and
  reaches that element by another name too is "not run yet: reading a slot that nothing filled", or "a state that a call is changing".
- A build of the app stopped once with "division by
  zero in '%'" (GraphIndex.range, `bucketOf`, with no spelling yet), with a `range`
  that lay in a folder of its own. `build`, `run`, `test` and `highlight` of such a
  one say rightly that the library is not there.
- A linked program has no names of its functions and no unwind tables, so `sample` and a crash report show numbers. An object
  made by Range names each function.
- Names that still wait to be given a meaning (`Compiler/Meaning/Means.range`):
  what a macro gives only when its body is run, `Vector(x: 1)`, and labels of an
  extern's slots. `arguments` in an `@app` means the function it hides for the
  same reason. Functions that call each other and give what holds itself,
  `function d { let n: Int;  return Box(item: d(n: n) + b(n: n)) }`, may be
  named or left to wait by which is asked first (13 of 18,000 made-up
  programs); no such value can be built. The
  text a macro builds is read into a graph of its own, which ends with it.
- A second block after a call says by its label what it is for, `f { … } by: { … }`.
  Zed colours the label only once the language server answers (RangeZed,
  src/scanner.c 326: `labels` is true only after `(`, `<` or a comma).
- As a value, a call's block that names no input cannot `return`:
  `p.go { return 1 }` is read, `let r: p.go { return 1 }` is refused with
  "values on one line are separated by ';'".
- A function written in another cannot read a binding around it that may be
  bound to nothing, `binding other: Person?`: "'other', which stands around this
  function and may be bound to nothing". A plain binding is read and changed.
- `value()` of an enum whose cases have fixed values, called by its name alone
  in a function of the enum, `function more { return value() + 1 }`, is "not
  compiled yet: calling 'value'"; `w.value()` works.
- `wide(v: Vec<n: 3>(a: 4))` does not find the n of `function wide<n: Int> {
  let v: Vec<n: n> … }`: "'wide' requires generic n"; `wide<n: 3>(…)` works. In
  it, `Crate(of: v)` of an `Int<bits: n>` is "not compiled yet: a value whose type is not found".
- `function far<n: Int> { let _ point: Vector<dimensions: n> … }`, called `far<n: 3>(Vector<dimensions: 3>(…))`, says that it
  requires Vector<dimensions: 3> and found Vector: a type whose number has a usual value does not take the one that is given.
- `Crate(of: 5)` in the lines of Crate<T> itself is refused: that Crate is the
  one it stands in, and 5 is no T.
- What is the same and yet not equal by `=`: two views, for each keeps the call that made it, `Text("a") = Text("a")` (a mend
  belongs into the @view macro); two JSON objects with the same names in another order; an `EvenLCH` of hue 0 and one of
  360, two grays with different hues; a `File` at "a/b" and one at "a//b"; a `Font` whose axes are said in another order.
- What Range's errors do not see yet: `#Parameter.type = .absent` asked twice;
  an application inside a `#graph` that fits two macros: the first is taken.

- Two calls that need nothing of each other, `leaves(n: n - 1) + leaves(n: n - 2)`, could run on two cores. Tried for functions
  of numbers (2026-12-26): nine times as fast, but neither range nor any example has such a pair, and it takes 1,100 lines. It
  waits until functions that give lists and trees can be made so.
- 42 places take an element out of a list, change it and put it back, from before
  `rows[at].name: "b"`, which writes that one name where it stands.
- An assignment writes what its line names, and where that is and whether somebody else has it is asked once ahead of a loop. It
  is asked in each round, right but slower: where the loop reads another row of the same list, `rows[i][x]: rows[i][x] -
  rows[k][x]`; where the list is reached through a binding, or is a state that a closure holds; where only some rounds write.
- Lines that ask one value which case or which number it is are one question from four on (Steps/Ways.range), but not where the
  value is an optional or a `@fruit`. `x > n -> break` is two jumps where one would do.

## Tests

`range test` runs the functions with `@test` (Testing/Core has the first).
Still in shell, in this order:

- The refused programs of check-compiler-errors, -names and -validation,
  and Macros.txt: files beside what is said of them, all asked in one
  process. A trial took 1.9 seconds.
- Testing/Compiler/Native: a file with `@test` in place of a program whose
  output is compared, where it asks the system nothing.
- The parser, the listings and the language server, as tests that call the
  compiler's own functions. For that a test has to reach them: Range/Compiler
  is no library to import.
- What starts a process stays in shell: that range builds
  itself, the package, `range test` itself.
- The tests run in a copy of the process that made them. Where that had threads, with some thousand tests or in a large
  project, macOS ends the copy as soon as a test asks the system for a font or anything else that was not asked before,
  and the test is said to fail. `range test` could make a program of the tests and start that.
- A test that stops inside a function of the library that takes a closure may
  be said to stop at the call around it, or at the test, not at the call itself.
- An endless loop with nothing in it, `true { }`, is said to stand where its test
  begins, 1:7.
- A macro for an Expression can only be the language's `@expect`; one of a
  program is refused.
- Put off (George, 2026-12-23): laws, tests with inputs that Range fills
  with values, and says the smallest that fails.

## Library

- No dictionary.
- Files (`Range/Files`): `move(to:)` to another disk answers
  `.other(18)`, "Cross-device link", where it should copy and then remove.
  `changed` is seconds since 1970, and the file browser says the day and the hour in UTC, for
  Range has no dates. George wants them "first class": a day, a time of the day and a
  moment are three things (2026-12-25: "looks much better"), and a moment is said in a place,
  `concert.in(.tokyo)`. They wait for the measures, for `Hours(2)` and `Minutes(15)` are such;
  `Months(1)` is a step in the calendar. No FileSystem in memory
  for tests, and none for Linux. `@document` does not yet write `made` and
  `written` from a type's fields.
- Color: conversions as derived members; hex
  with alpha and from text; Display P3; `sendColor` takes four floats.
- A `<` that gives no Bool is told only where it is used, "condition requires Bool", and not at
  the `<` as with `=`. `Files.sorted` and `Files.before` can be `.sort()`.
- OKLCH hue, `sine` and `cosine` take floats, not an Angle. Length × Length
  is a Length, not an Area.
- What can be said in more than one way, measures, colors, angles, is one design and a discussion
  of its own (George, 2026-12-25: later): how such a thing says its ways, which of them it is
  kept in and what follows from that. Proposed: each way to say
  a color is a type of its own, and `RGB(sky)` turns one into another as `Fahrenheit(outside)`
  does a temperature; the standard one is EvenLCH, whose lightness alone says the contrast
  (it is there, and `mixed` goes through EvenLab). One color that is two, for light and for dark, is a construct,
  `ColorAppearance(light: …, dark: …)`; an app adds its own to `enum Colors`. Asked of him,
  whether what is asked as Celsius turns a Fahrenheit by itself.
- `Int(f)` of a Float is refused: `Math.nearestWhole`, `floor` and `truncated`
  lead there, the last of 32 bits only. Proposed: `Int(nearest: f)`,
  `Int(down: f)`, `Int(up: f)` and `Float<bits: 32>(nearest: x)`, which say how
  they round. Where the program's Int has 32 bits a float does not become a whole number of 64.
- What is made for the processor is to use its wide registers and all its cores by itself, and to be able to run on the
  graphics chip (George, 2026-12-26: this is the compiler's back half, and does not wait for George's look at the rest). It
  follows from one rule and not from searches in what is finished (George, 2026-12-26): two things have an order only
  where one needs the other. There is: what no round of a loop changes stands before it; a block that only chooses is a
  value and no jump, a count under a condition too; what is known of a list is asked once; rounds that need nothing of
  each other are done several at once (Machine/Together.range), sums of whole numbers and the largest of a list too; what
  `filter` keeps is written in any case and only counted under the condition (Machine/Spare.range). Left, in this order:
  all cores, the same rows for the chip. What a program gives stays the same to the last digit, so sums of floats keep
  their order.
- All cores: an `each` or a `map` whose runs need nothing of each other and may take long is shared among them, without a
  word for it (Machine/Cores.range, Steps/Apart.range). Of the loops in Examples and in the compiler 13 are: the one that makes the functions of a program is
  what a build got faster by, and the bands that a picture is drawn in are asked for by hand (`atOnce`, View/Painter.range);
  most others write into one thing as they go. What may run beside others is made a second time, 1.1 MB of `range` and
  100 KB of each program with a window. Left out: a list that grows in the loop and could be joined
  in order afterwards, a sum of whole numbers, a closure from elsewhere, what calls C, a binding, a derived value that is
  kept.
  A `map` of 10 million Ints takes 8 % more than before it.
- A loop of up to 8 rounds that is known is written out (Machine/Few.range). Not yet: one of 9 to 16; a list as it is
  written whose elements are not known or are lists; what the caller knows of a number.
- Several rounds at once leave out: fields of elements that are larger or of several widths (263 of 487 loops of
  Examples/RangeApp), loops that count down, numbers made wider or narrower on the way, what is read or written under a
  condition, the last rounds of short lists, sums in fewer than 8 bytes, a sum in a loop that also writes a list, and where
  the largest is, `one > most -> { most: one;  at: n }`. Under a condition stay a jump: a text, and two appends to one list in
  one block.
- Sorting asks in every step of a merge whether its lists are shared, and does not see a list that stands backwards: a
  million numbers so take 35 ms, and C 13.
- What a build waits for, by the clock (Examples/RangeApp, 0.42 s): 0.04 to read, 0.07 for the macros, 0.03 for closures and
  the graphics chip, 0.09 to find out which types a @view may be, 0.10 to lay out and settle all once more with them (0.06 of it would go if only
  what changed were done again), 0.08 for the
  machine code, on all cores, 0.01 for the file. Mistakes are looked for beside that, until 0.30.
- What the compiler found out is remembered in ten places, each by hand, and thrown away as a whole. One place that
  remembers an answer with what it asked would let a saved file, a type met late and a key pressed in the editor
  reach only what an answer that changed was used for.
- `acts` and `unusedCall` (Errors/Unused.range) are given a `Flows`, which binds the Graph once more beside the one of
  `Errors`: all its 29 fields are handed over one by one at each call.
- Math takes longer than C: a sine 8 nanoseconds where that takes 3, a power 51
  where it takes 7. The compiler asks after each step whether it gave a number,
  makes each constant in a register, and knows no multiply-and-add in one.
- A value generic cannot hold names
  (`Space<axes: x, y>`), so spaces spell dimensions as text.
- An `@extern` function written in a type is given its inputs alone and not the value it is called on, and
  nothing says so: `extension Array { @extern(symbol: "memcpy") function filled … }`, `a.filled(from: b, count: 16)`
  ends the program.
- `@extern` cannot return `String?` or a construct over 16 bytes, and a
  `binding` of one cannot be to a construct with a Bool in it, though that is a
  byte in both. A provided function missing from libSystem fails
  when the program starts.
- `range run` needs TMPDIR.

## GPU

- Of the words that Metal knows (Range/Gpu/Stages.range, each an `@metal(name:)` macro, and a program may have its own): what a
  stage is given and gives is asked by letters, `role.name = "behind"`; and a function beside a macro cannot ask `type =
  Vector<…>` of the `@nominal` it is given, as the macro itself can.
- A stage that only computes, `@metal(name: "kernel")`, is not there: a stage that gives nothing and lists that are written are
  missing in Compiler/Machine/Metal.range, the word, its place among the others and one for a written list in Range/Gpu, and
  starting one, waiting and reading back in View.

- A function in a `@gpu` function that is lent a part of what it reads is refused, in six
  lines. `mixed(with:amount:)` of a Color cannot be used there, for its EvenLab has numbers of
  64 bits.
- A `Field { point, size in … }` cannot ask what lies behind it, as a `@fragment function`
  with a `@behind` input does; so what needs that is named by a text.
- A stage has its own name in the text for Metal, so one that is called as a word of
  Metal is, `half`, would still break it when the program starts. Read in the source, not
  tried. Metal's own error is not reported.
- A buffer does not say how many it holds, so `points.each { … }` is refused there.
- Stages and Fragment shaders are named by text. A closure is code for the chip where its
  type says so (`@gpu (Position, Size) -> Color`), and all closures of one such type are
  one stage, which asks at each point whose turn it is. `Points { n, time in Dot(…) }`,
  one for each corner, is not there.
- A number as it is written is of 64 bits, which a GPU does not have, unless the program's project says `Float<bits: 32>`:
  `state edge: 1.0` has to be `state edge: Float<bits: 32>(1.0)`, and
  `let scale: { far < 1 -> 3.0;  1.0 }` beside only 32-bit ones too. Where a `@gpu` closure
  reads such a state the mistake is told at the end of the program and in View's Field,
  not at the name.
- Mandelbrot navigation samples on the CPU for lack of a GPU output buffer.

## View and app

- How a text looks is said with a dot, as in SwiftUI (George, 2026-12-24):
  `Text("Range").font(Font.geist, size: 96).bold()`, on a Stack for every Text in it that
  says nothing else. `.color(blue)` on a Stack is the letters in it, and
  what lies behind them is `.fill(color:)`. A new word of this kind is a line
  in Macros/View.range.
- macOS's graphics driver sets 195 MB aside for each program that draws with the chip, so a window asks it only for what
  the processor cannot draw, or not within 8 ms. A page with a stage of its own, as the sky of the introduction, holds 263 MB
  for that reason. macOS takes them back 1.5 s after the last picture. By the processor, on all cores, 40 corners that ease into their
  sides take 2.5 ms, and colors round a point 230 instructions for each pixel, so that ten large ones still ask for the
  chip. A light page takes up to a third more work in all than by one core. Not tried: a window that is resized by hand, one that goes to a second screen.
- A text that is measured and then not placed, the wide one of a FirstFit, does not have its
  font read, so it is measured as if each letter were half as wide as high. Each thing that is placed carries its
  font, which is 0.1 to 0.2 ms of a frame while the introduction moves.
- A Text's line is higher than its letters: a large number over two buttons stands 12
  points low by eye, as in SwiftUI.
- Differing view types meet as `@view` in a block's branches, a function's
  returns and a list's values. Not yet: a list begun with one type and
  appended with another (`state columns: [preview]`) must be made as
  `Array<@view>()`, and `Array<Text>` is not taken where `Array<@view>` is
  wanted. `aView(of:)` remains at four places in View and its macros,
  where one concrete type must be read as `@view`: Range has no way to write
  a value's type beside it.
- The app passes its colors by hand (`ink:`, `style:`). Spacing is `gapOf`, a clear
  rectangle. A shape, `Circle()`, is no view: it has no `.padding` and no `.frame(width:)`.
- About 30 `send…`/`ask…` helpers name one Objective-C message call per
  argument shape; overloads by argument type can make them one name.
- No rotation, no min or max sizes, no Path of several colors, no gradient of several stops,
  no outline round letters, and `.border` of an `Outline` goes round its box. Letters that each have a
  place of their own the introduction draws by itself (`Strewn`, Examples/RangeApp/Whirlpool.range).
- A window is light or dark as the Mac is set. Not tried: a switch of the Mac while one is
  open. The ground of `LocalLight` is white in a dark window too. A switcher of its own for a
  program comes later (George, 2026-12-25).
- No line through a text, and no small button without a ground.
- One picture lays all out about five times. A layout is not kept from one picture to the next
  where a view with a `$` state of its own holds an `Array<@view>`, or a view bound to a state
  around it; the compiler believes that `KindOf<View>` holds a view, so one with a state and a
  closure may be laid out once more. `viewPasses` cannot both place and click in a derived.
- An `@environment` state whose value comes from a function is not handed on by itself. A child
  that reaches out of a `.grows()` Space takes the scroll. `Near`, which works out only what is
  near the window, stands in the introduction and could move into View.
- `.padding(8, top: 4)` says "'padding' takes 0 arguments; 1 supplied".
- A state's first value is worked out again with each picture, `state dive: Dive().next()`.
- `Window("…") { … }` takes a list, and stops as it runs unless one view is in it.
- An app's body is a block with a window on each line. Whether a view's body may be one too,
  `derived body: { Text("One");  Text("Two") }`, was not talked about: `@view` could ask for
  `Array<@view>` as `@app` does for windows, but a body that means one or the other,
  `a -> One();  Two()`, would then show both. A loop with a condition as the last line of such a
  block is refused, "a value is needed here; a loop gives none"; before another line it works.
- An app keeps nothing between two starts but by a file of its own. An idea, not asked yet:
  `@saved state todos: Array<Todo>()`.
- A view that moves asks for `@environment time: Time`. Examples/Galaxy has a loop of its
  own and does not yet. At most about 60 pictures a second are drawn, also on a screen that
  shows 120, and a covered window goes on drawing.
- A second `Field(…)` written above a first one while the program runs takes over what was
  typed there: both are the first `Field` of their body.
- Two views of one name, each inside another type, that both have a `goes` are refused.
- What 25 small apps showed (2026-12-26). Wrong, and nothing is said: a height is worked out before `layout.width` is
  known, so that a text in `.padding(right: layout.width - 200)` is cut off (`layout.proposal.width` is right);
  `layout.width * 0.5` of a view that does not grow is half of its own width; a thin `Rectangle` beside a long text is
  gone once that row scrolls. Who scrolls depends on what is far inside: with one thing in it that `.grows()`, the page
  is squeezed into the window and only that part of it scrolls. `Stack(.y, alignment: .center) { … }.grows()` leaves its
  things at the top. A `Path` of one point draws
  nothing. No word for: at most so wide, a part of what it is in, a height from its width, words of two sizes on one line
  of writing, as high as the highest beside it, a shadow, over another and as large as it.
- Went with the old file browser (3f15e29c), to be made anew when a program needs it: a
  segmented picker, a dropdown.
- What Examples/FileBrowser had to do without: a field that gives up the keys, `.click { … }`
  on any view, what the mouse is over, a long name cut in its middle.
- A `drag` is told where the pointer is, from where its view has got to by then. So one that moves
  itself has to keep where it was gripped, and how far it is since the last time, or that it
  ends, is not told.
- 20 `Rectangle(` remain where a stack can be the shape. Conversions that a number no longer
  needs, `Float<bits: 32>(x)`, still stand in Sound, the app and Examples/FontMaker.
- The chip goes through all edges of a letter for each of its pixels, where only those at the
  pixel's height count: "Sag" at 800 points takes it 8 ms. A large `Outline` shows small corners,
  for only the letters of a font file are made finer as they grow.
- Letters with many edges are read slowly, Chalkduster's 95 in 1.3 seconds, 3,000 Chinese ones
  in 1.4, two thirds of it in `solid()` (Typography/Letters.range), which asks every edge at
  every height. CoreGraphics can do the same (`CGPathCreateCopyByNormalizing`): not tried.
- Arabic and Hebrew stand unjoined and from left to right, the vowel signs of Hindi with a dotted
  circle, and a picture in color, 🙂, leaves its place empty. A third mark over a letter is
  dropped, and `Glyph` drops all.
- A text whose size changes with every picture is measured and laid out twice for each: 1.5 ms
  for 35 letters.
- All rows of a long list are measured at the picture after its width, dark and light or something in a thing that is one has changed: 480
  million instructions for 10,000 rows, where a picture that is only scrolled takes 45. A row that went out of sight while a spring moved
  it does not go on from there.
- A view in a file of the library that a program reads costs each build 18 million instructions, 1 to 2 ms, used or not: the `view` macro
  writes 54 functions for each, of which some ten are about that view.
- No `@modifier<@view>` functions: `@view` emits the modifiers.
- A `TextField` is one line. Dead keys, a key held for its accents and the ways to write Chinese
  or Japanese need a class made as the program runs, with functions that C can call. The
  caret blinks on in a window behind others; no pointer of its own, no Control-A or -E.
- An opacity fades each thing in a view by itself, so two strokes that cross are brighter
  there. A view faded as one would need a picture of its own first. A spring moves and
  resizes; a color, an opacity or a scale it does not reach, and how stiff it is cannot change
  on the way.
- Quit in the Dock ends the process where it is. `isOpen` is ignored in `present(Window(…))`.
  A line of the menu that changes no state brings every window with `isOpen` forward. After an
  edit a window that was closed by hand can come back.
- The "…" of a `lineLimit` stands at the end only; the name of a file would need it in the middle.
- A text breaks at spaces only, not after a hyphen. Rows in rows that lack room are
  measured twice at each level. The rows after the first cannot be indented, a justified line is
  not made tighter, and no pair stands closer across two texts put together.
- The corners that `.radius(10)` gives a Checkbox and a Button are parts of a circle, not eased as those of the icon are.
- A weight between two names is one of twenty steps, and each is read from the font once, in 1.6
  ms: a word that gets lighter for the first time may hold up a picture. Faces of a font file are
  never let go.
- `import Charts, View`, both with a macro @view: `Stage(view: Card(), …)` says "Card does
  not apply @view". A function a
  type writes itself beside a macro's of the same name is "declared twice", so the macro
  has to ask first. Where a program has a type called as one of a library's, there is no way
  to name the library's. `let laid: Placing` without a value is refused where `laid` is lent,
  "a write to what is only lent", and with `: other` it is not.
- A Loop cuts a sound that still rings through a sharp filter where the next stretch begins.
  Where a sound comes from and how high it is cannot move while it sounds, and the room cannot be heard
  without what sounds in it. `[0..<n].map { … }` of sounds is no list of `@sound`; a loop in the block is.
- The introduction is to be the same in the app and on the website (George, 2026-12-25), and its
  prose is written twice. What still differs in the app: Color's hum is 8 dB louder, on the website
  it is hardly heard, and both stay so until George says otherwise (2026-12-26); the song is 2 to 3 dB louder at
  `#graph` and just before the whirlpool and as much softer at it, without the strokes there and the
  choir's two faintest notes, the hum does not bend before the macro, and the rhythm does not thin
  out for who stays at the whirlpool; the dive at the end turns back where 64 bits end, with 20
  pictures a second and not 30, and stands 5 points lower; nothing answers the pointer.

## Tooling, site and release

- `generate-code-roles.ts --view-only` asks for `--tree --names-all`.
  The compiler has neither, only `--outline`; the site keeps its previous graph.
- `range highlight` gives a `///` comment no role, and calls `state hue` of
  `@cyclic(period: 360) state hue: Int` in a construct a variable until something in the
  file makes it wait for what the macros give.
- `range highlight` reads the language and the project a file is part of: 39
  milliseconds for a file of one line, 30 of them View, 86 for one that shows
  something and 227 for one of 3,600 lines. Nothing read is kept from one run to
  the next.
- `range lsp` answers colours, declarations, what a name is and what can be
  written at a place, and says what is wrong with the
  file being written, but not what a change does wrong to another open file. A folder that
  an `import` brought stays until another file is written in. After a change
  it lands what the macros of the whole program give anew; only what their
  bodies came to is kept (Compiler/Macros/Bodies.range). It offers no keywords,
  and nothing after `import`. Which folders make up Range's own sources
  is written in build-range and again in
  LanguageServer/OpenProgram.range. After `Font.` it does not offer the derived values. A
  server that was started before a new `range` becomes the new one by itself, but what the new
  one can do beyond the old the editor learns only at its next start.
- Website samples still show `macro name()`, `<let …>`, bare-name
  declarations and "RangeView", and `for`: routes/posts/intro-to-range-shapes (range-render.ts
  lists it as a word). The introduction's come from Examples/RangeApp/Samples. What Range says of
  their words lies beside them as files (`.roles`), written by make-roles; the compiler could give
  it as the app is built.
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
- For a program on the Pico 2, whose registers are Examples/Embedded: RV32 lowering, target-width
  addresses, startup, UF2.
