# To-dos

The one place where open work is gathered. Design discussions are questions
George has not decided yet; implementation items are decided or are known
gaps in the compiler.

## Design discussion

### First command-line program
How should a program read a decimal integer from a command-line word and
handle invalid input? `argument(at: 1)` gives a String. `Int(argument(at: 1))`
fails a type check. The first-use trial needed a byte loop and a bound.
Consider showing argument access, conversion and an early error return in
the introduction, including how an absent check narrows an optional.

### Async, from scratch
The earlier exploration document was deleted on 2026-10-29; start over.
The accepted rules for ticks, commits and bindings of `state` still stand.
Revisit together with namespacing.

### Views, presentation and propagation
- Layout now supplies slot paths and unnumbered transitions use them.
  Decide how a view binds an action to its path, how items keep keys
  across reordering, and how to scope paths across virtualized subtrees.
  Clicks, scroll lenses and font selection still use numeric IDs.
- Navigation: how should a view request a typed destination from its
  scene? The Range app routes button IDs through `Progress.click`; a
  scene can already call `navigate(to: .introduction)` directly. Decide
  whether the scene also owns Back and Forward history.
- Support `Text(value: "Hello").color(.red).padding(points: 10)` in a
  derived body. Decide how a color name resolves in context, how Length
  accepts whole-number literals, and how padding composes with other
  modifiers without making the compiler recognize View types.

Range app (`App/`):
- Introduction follows the local essay through Try Range. Finish the
  held-point glow and sound, processor strand geometry and timing,
  routed graph lights, rhythm-driven declarations, and Mandelbrot zoom.
  Match the website's paragraph breaks, overlays and full score; the
  sound switch currently plays a chord loop.
  Decide how `.sound` should attach to a view and follow its lifetime.
- File Browser can mount the visual apps compiled into Range. Opening an
  arbitrary Range project in the same window still needs a way to join
  its scene graph to the host and detach it when the user leaves.
- A window's `@scene` cannot yet receive a call that changes its state.
  `View/App/Scene.range` emits `updateStage` to narrow the value, update a
  concrete stage and return the changed scene. Support receiver writes
  through macro values without teaching C about scenes.
- Port the separate View experiments (Sheet, sampled corners and glyphs)
  to the current modifier and clipping APIs. Reconcile Scroll and Lens
  before retiring the old View checkout.
- Chained modifiers in a derived child inside a trailing list can lose
  the child's frame or translation. Calling a function that builds the
  child currently keeps them. Reduce this to a compiler test.
- View modifiers are emitted by `@view`, not yet independently definable
  as `@modifier<@view>` functions.

Accepted by George on 2026-11-14, not implemented:

- A view is data. Its parts are `let`, `state`, `derived` and `binding`
  members with their ordinary meanings; there is no view kind, no hidden
  storage and no effect member. A control held in a `state` can change, one
  in a `let` cannot.
- What is shown is derived from that data like any other derived value. The
  one difference from other code is that something outside the program reads
  it. That happens at a single presenting point at the root, a builtin as
  `@main` is.
- Propagation is precise and pushed: a write leads to exactly what depends
  on the state written, decided at compile time. Nothing listens, re-reads
  or compares trees, and nothing runs when nothing was written.

Open:
- A trailing list such as `Stack<axis: .x> { first; second }` holds
  expressions. Decide how loops and declarations in it should work. The
  parent can keep named state via `@children`. A macro cannot yet inspect
  the child expressions, lift their state or identify repeated children.
- A stack's shape controls its fill and pointer target. Arbitrary shape
  functions and clipping descendants to the shape remain open. General
  pointer lookup still scans placements. Uniform rows use ScrollTrace.row.
- How the presenting point is written, and what C hands the system for one
  changed part.
- Transitions (2026-12-18, View/Transition.range): a stack arrives from how
  its block says it is while away. Not done: leaving (a removed view would
  have to stay placed until its time is up); Text, Rectangle and other
  views; a curve that is any Range function (a block cannot be stored);
  fills. Frontier has its own window loop and never calls Stage.advance, so
  nothing arrives there yet. Views are known by a hand-written `id`.
- Compiler gaps met there: a block's result cannot be kept in a let when it
  is a construct (`let there: away(view)`: "native values of <unknown>");
  a method of a generic construct cannot loop over its own derived member
  (`for item in placed` in Stage<S>); a seconds value that is not exact
  cannot be narrowed to Float<bits: 32> without the system, so motions count
  whole milliseconds; a function named as a member (`transition`, `color`)
  shadows the member inside itself.
- The first argument may be written without its label (2026-12-18). Two
  overloads that differ only in their first label are not told apart by an
  unlabeled call: the first declared is taken, with no ambiguity reported.
- Input is the other edge: something outside the program writes a state.
  How an event names the state it writes, with handlers as functions of the
  owner and no stored closure.
- A binding to a sibling member (`state stepper: Stepper(quantity: $count)`
  beside `state count`) must survive a copy or move of its owner: a place
  relative to the owner, not an address. Needs the borrow facts below.
- Decided by George on 2026-11-29: a write runs exactly its dependents'
  updates. This replaces the rule of 2026-10-20 that observers run once at
  commit in dependency order; ticks, a commit pass and a limit on feedback
  loops went with it. What reacts to a change has no form in the language
  yet, so nothing of this is built. Whether a write of an equal value is
  skipped with `=` is still open.
- Only a derived that calls a function is kept and marked today; pushing
  needs every derived under the presenting point to be reachable from a
  write.
- The memory graph (design notes of 2026-03 to 2026-07, in git history at
  d67f5148^ and 6b071bea) is where these facts live: borrow and escape facts
  for bindings first; destroy points in place of reference counts is its own
  project. Not yet re-accepted as written: it assumed `environment`,
  storage wrapper types and construct references as identity.

### Namespacing and collections of functions
The need: quickly define a group such as `Math` and call `Math.clamp(…)`;
the same shape would give `Console.print(…)` and `Diagnostics.warning(…)`.
Range has no static functions, not even without the keyword, and a construct
is a type, so `Logger()` is always a value.

- Decided by George and built 2026-12-01: a space is a declaration that
  holds nothing, written bare, `Math { … }`. With no `let` or `state` it has
  one value, so its functions are called through its name: `Math.clamp(…)`
  is typed as `Math().clamp(…)`. `import Math` at the top of a file lets it
  call `clamp(…)`; what is declared in scope or at the top level keeps its
  name. Math (Language/Core/Math.range) holds `add`, `clamp`,
  `absolute`, `smaller` and `larger` for integers and floats. See
  Spaces.range and Imports.range. Open:
  - Constants (`Math.pi`): a `let` in a space makes it hold a value.
  - `sign` written with `-x` traps on the smallest Int, and `x - x` on
    infinity.
  - Two imports that declare the same name: the first loaded wins, silently.
  - Types nested in a space (`Math.Vector`), rounding (`floor`, `rounded`)
    and functions from libSystem (`squareRoot`, `sine`), which wait on an
    `@extern` that is not an effect and floats that cross to C.
  - The editor's language server does not know `import`.
- In place for now: `print`, `diagnostic` and `warning` are plain `@builtin`
  top-level functions, and `diagnostic` returns `Never`.
- Ruled out:
  - modules as folders for grouping functions;
  - a handed-in value such as `{ system in system.console.print(…) }`;
  - methods on grammar values such as `parameter.error(…)`;
  - `static`.
- Leaning: namespaces as a real thing.
  ```range
  namespace Math {
      construct clamp: Int { let value: Int;  let low: Int;  let high: Int;  … }
  }
  Math.clamp(value: x, low: 0, high: 10)
  ```
- Other candidates:
  - a type with no values is a namespace, as an enum without cases is in Swift;
  - a function that reads no members can be called through the type name.
    This one is fragile: a body edit changes who can call it.
- Questions:
  - its own declaration kind, or a construct or enum used that way?
  - state in a namespace would be global state;
  - nesting, `extension Math`, and holding types and macros;
  - how it meets reach (who may print) and async;
  - is a collection of functions ever a value that can be passed around?
- History:
  - a `Logger` construct, April to July 2026, called as `Logger.info(…)`;
  - Compiler B's `Diagnostic` with `enum Severity { error, warning,
    information, hint }`;
  - the idea of one `report(severity:message:)` beside a separate,
    diverging `error`.
- derived must not perform effects (print, diagnostic, warning); detecting
  that needs effects to have an owner instead of free functions, so it waits
  for namespacing.

### Branches in place of `switch`
**Implemented 2026-11-29**, as George decided that day: `switch` is gone,
statement, value and `default:` alike, and `->` covers it. `switch` is an
ordinary name, so `switch { b: return 1 }` reads as a name and then a second
statement on its line, refused as "statements on one line are separated by
';'", as `if` and `guard` are.

- After `->` a call (other than one that builds a case, `.present(n)`),
  an assignment, `#graph`, a block, and `return`, `break` or `continue` are
  actions: the action runs when the condition holds and the body carries
  on, `count = capacity -> grow()`. Any other expression is a value, the
  outcome: outside a block given as a value it leaves the construct with
  it, exactly as `-> return value`, at the top, in a loop or in a nested
  block (`for x in xs { x > 10 -> x }`), and the result inferred from the
  returns counts it as one. `n > 0 -> n + bonus()` is an outcome too.
- A branch may have no condition, read as "otherwise": `-> grow()` is the
  action, `-> "small"` the outcome, `-> return x` is `return x`, and
  `-> { … }` runs its statements. As the last line of a construct's body
  (or `@main`'s), a call is the outcome, `-> total()` is `return total()`;
  anywhere else a conditionless call is an action. In a block given as a
  value the last line is `"small"`, `-> "small"` or `-> return x`.
- A `->` that starts a line starts a branch of its own; a branch's `->`
  is on the line its condition ends on.
- Exclusive actions say so: `n > 10 -> return print(message: "big")`. A
  `return` of a call that gives nothing leaves a construct that gives
  nothing; where a value is expected it is refused, "return requires Int…;
  'print' gives no value", which also closed `@main { return print(…) }`,
  accepted before.
- Write branches directly instead of `return { … }`: `n = 0 -> 1; return 6`.
  Value blocks and consecutive branches that leave share the checks for
  conditions already handled and a fallback that is never reached.

See Outcomes.range, BranchForms.range and Choices.range.

Of the 1016 `switch {` in Language/ and Testing/, 71 became blocks given as
values, 797 branches whose arms all leave (the default as the lines after,
or as a last line with no condition), 41 a single branch (one arm beside
`default: {}`), and 44 a guard (`cond: {}, default: return 3` as `x !=
.present(8) -> return 3`). About 70 were rewritten by hand: a value chosen
once and acted on once, `capacity: { capacity = 0 -> 1;  capacity * 2 }`;
an early leave, `written = .absent -> return warning(…)`, or `continue` at
a loop body's end; conditions on one `let` that exclude each other; an
outer and an inner condition joined with `&`. None needed a named
construct. 67 that covered every case dropped the last case's condition,
which became the line for what is left.

What `switch` checked that branches do not, and other gaps:

- Exhaustiveness is back for a construct that returns a value (George,
  2026-11-30): such a construct returns on every path, and branches in a
  row that each leave cover every value when their case tests name every
  case of what they test, or every combination of several subjects':
  "'describe' returns String, and returns nothing for '.yellow'". A
  construct written with a branch per case needs no last line, and a case
  added to the enum is reported there. Still unchecked: a block given as a
  value always ends in a line for what is left, which takes a new case;
  branches whose actions carry on, `light = .red -> stop()`, skip a new
  case silently; a construct that ends in a line for what is left takes it
  too. 20 tests of the old check were removed, 6 written for this one.
- Of several actions, only the first whose condition holds running and the
  body carrying on after it has no form, as decided on 2026-11-28; it is
  written as a value chosen once, an early leave, or conditions that
  exclude each other.
- A negated test binds nothing, so "leave unless `x = .present(let v) &
  v > 0`" is a block whose last line leaves: `let v: { x = .present(let v) &
  v > 0 -> v;  -> return 0 }`.
- After `x = .present: {}, default: return 0` a switch did not narrow `x`
  (a written default ran when no arm held); `x != .present -> return 0`
  does. The test of the old behaviour was removed.
- A comparison after `->` is an outcome now, where it was refused as an
  unused comparison: `n = 0 -> m < 1` returns a Bool.
- As a construct's last line, `-> fruits.remove(at: 0)` gives the construct
  a result, where the same call one line up is an action.
- C keeps the switch node as the mechanism: a branch is one with one arm and
  a default the parser writes, `-> { … }` one with only a default, a block
  given as a value one of its branches and last line, and `for` and a read
  through a macro type's face lower to ones with a subject, whose coverage
  is not checked: they match every value by how they are written.

**Implemented 2026-11-26:** a branch, `condition -> action`, is a statement
in any block. Its action is one statement or a block, and runs when the
condition holds; every branch whose condition holds runs, top to bottom.
Inside the action a case test narrows and binds. A branch
whose action never falls through (`return`, `break`, `continue`, a call that
never returns) narrows the statements after it in its block by what its
failing condition proves:

```range
for fruit in fruits {
    fruit != Apple -> continue
    colors: colors + fruit.color.count   // fruit is an Apple here
}
```

`for … in` takes no condition: `for x in xs & c { … }` is refused, and is
written `for x in xs { c -> … }`. A `return`'s value starts on its own line.
See Branches.range and Leaving.range.

**Implemented 2026-11-28:** a block where a value is expected. Its lines
are branches tried in order, and it is the value of the first whose
condition holds; its last line is a value with no condition, so it yields
on every path:

```range
let label: {
    n = 0 -> "zero"
    n < 0 -> "negative"
    "positive"
}
```

It stands wherever a value does: a `let`, `derived`, an assignment, a
`return`, an argument, an operand. A branch's value may be a block of its
own, and a branch may leave with `return`, `break` or `continue`. See
ValueBlocks.range.

Not implemented in a value block, and refused: `let`, `state` and other
statements before the value, and assignments. A branch whose `{ … }` runs
statements must leave; it cannot run statements and then yield.

Leaning (George, 2026-11-26), not implemented:
- Closures as `{ n -> … }` in place of `{ n in … }`: decide after living
  with branches. Inside a block, `{ ready -> go() }` would read as a branch.

Open:
- A block and a closure: `{ x in … }` is a closure, any other `{` where a
  value is expected is a value block, read in place. A parameter that takes
  a closure of no arguments would be given the same `{ … }`; whether the
  slot's type then decides between running it in place and passing it is
  the zero-parameter question parked on 2026-10-23.
- A value block needs its last value even when its branches cover every
  case of an enum.
- Decided (George, 2026-11-28): a block is a space of outcomes, of which
  one happens, and each kind of block has its own exit: `return` for a
  function, `continue` for a loop body, its first value for a value block.
  A value is an outcome; an action is not. An action runs whenever it is
  reached, bare or behind a condition, and the block goes on. So choosing
  one of several is choosing a value, and the action comes after it,
  written once: `total: { n > 0 -> total + 10;  total }`. No form is added
  for "only the first matching action".
- What keeps the two kinds of block apart: where a value is expected a
  block is a value block, elsewhere its lines are actions. A plain block
  warns of a value it does not use (implemented 2026-11-28, a warning by
  George's choice): `5`, `"x"`, a name, a member, operators over them.
  After `->` a value is the outcome (2026-11-29). A call does not warn (George, 2026-11-28): meaning comes
  from where a line sits, not from a marker, so `fruits.remove(at: 1)` is
  an action and `let removed: fruits.remove(at: 1)` the same action with a
  name for what it gave. A discard form `_: value` and a warning for an
  unused call result were built and removed the same day for that reason.
  Since 2026-11-30 (George) a call that nothing uses and that changes
  nothing warns too: `double(n: 2)`, `Book(author: "x")`, `c.peek()`. It
  changes nothing when it writes no state outside the function called,
  gives none with `$`, reaches no effect and cannot end the program;
  `fruits.remove(at: 1)`, `print(…)` and `bump(count: $n)` stay actions.
  Gaps: a call of a closure a caller gave counts as doing something, so
  `xs.filter(where: …)` alone is not warned of; which methods C implements
  write their receiver is still picked by name (`write`, `resize`); a call
  inside a macro is not looked at.
  Equal warnings in one source are reported once, at the first, with their
  count.
- After `->` in a block of statements a call is an action whatever its
  function gives; in a block given as a value it is the branch's value.
  Once statements are allowed in a value block, giving a function a result
  of the block's type would turn `ready -> notify()` there from an action
  into the block's outcome.
- A `{ … }` at the start of a statement is read as a value block, so
  `{ n: 2 }` reports "an assignment in a block given as a value"; a nested
  plain block has no meaning yet.
- A function's body as a value block, so its last line is its result. Since
  2026-11-29 a last line `-> value` or `-> total()` is; a bare last value
  still warns as unused.
- A construct with a result that can reach its end is refused since
  2026-11-30: "'sign' returns Int, and its end can be reached without
  returning". Only case tests count as covering: `n > 0 -> 1;  n <= 0 -> 2`
  is refused, and so is a `for` whose body always returns. A construct
  without a result, and `@main`, may still reach their end.
- Statement blocks have no coverage check, so a branch per enum case
  silently skips a case added later.
- A line starting with `-`, `(` or `.` continues the expression on the line
  before it, and with `switch` gone more lines start with a condition:
  after `d = .east -> return .south`, a line `.south = d -> …` continues
  it, and a last line `-1` in a block given as a value is `… - 1`. The
  tests write `;` before such a line, start it differently (`p = .on & (d
  = .east | d = .west)`), or write `-> -1`.
- `ready -> log(); start()` runs `start()` always; `;` after a one-line
  branch may need refusing.
- A negated test binds nothing, so `phase != .loaded(let items) -> return`
  is refused; the items are bound by a branch on the positive test.
- A value is narrowed once: after `head = .absent -> continue`, an optional
  `@fruit` is a `@fruit`, and `head != Apple -> continue` does not narrow it
  again. `fruit = Apple -> continue` proves "not an Apple", which narrows
  nothing.
- Only stable values narrow: copy a `state` to a `let` first. The error for
  the unnarrowed read is the operator's, `'+' is not declared on Optional…`,
  which does not say why.
- `filter(where:)`, `map`, `first(where:)` and `reduce` are library loops.
  `@narrows`, the C builtin that lets `filter` narrow its result, stays: a
  closure call is not a case test, so a loop in Range cannot narrow
  `filter`'s result yet.
- An index beside the element, perhaps `for index, fruit in fruits`.
- Changing elements in place stays out: arrays have no element places.

### Blocks as rules
Direction (George, 2026-11-27), not implemented. Every line of a block is a
branch. A branch may have a condition and may have a name; `let` and members
are branches with a name and no condition, and the name is what makes one
referenceable. A construct is a block whose named branches are reachable from
outside.

```range
{
    let area: width * height     // refers to branches written below
    let width: 4
    let height: 3
    count > 10 -> print(area)    // a condition, no name
}
```

- Any branch can refer to any named branch, in any order, in every block,
  as construct members do today. Names have no order; order belongs to
  what acts or changes.
- The model is Datalog: branches are rules, and the compiler resolves them
  once, at compile time, and emits straight code. No solver runs in the
  program. Narrowing, dependencies, ownership and propagation would be facts
  in the one graph.
- `state` and actions carry time, as in Datalog with moments (Dedalus): a
  write gives the value at the next moment. This is the tick and commit
  already accepted for the scheduler.
- George wants the rules to be resolvable on a GPU. Each round of resolution
  is table joins, parallel within a round; rounds, or dependency levels, run
  in sequence.

None, one, many (George, 2026-11-27). A name always has a state, and the
state has discrete forms: no value, a value, or many values. This is one
question asked everywhere, how many values a name has:

| | none | one | many |
|---|---|---|---|
| value | absent | `5` | `[1, 2, 3]` |
| type | | `Int` | `Array<Int>` |
| equations | `a: b + 1`, `b: a + 1` | `a: b + 1`, `b: 2 * a` | `a: b + 1`, `b: a - 1` |

`Int?` is none or one. A `default` is a rule for none, one more case and
not a special form. In Datalog terms every name is a table of rows: a `let`
has one row, an optional at most one, an array many; `for` walks the rows
and a branch keeps the rows its condition holds for. A collection is then
the general case and a single value the case with one row, which is where
this meets how arrays and other collections are built.

Reference, not a decision: Bend 2 (github.com/bendlang/bend) gets CPU and
GPU parallelism from purity and single ownership, since values used at most
once cannot interfere; it has no `if`, only matches; and it counts uses as
erased, at most once, or many. It writes all of this in annotations and
reference-counts shared values. Range would derive independence from the
memory graph and order-free names, with neither.

Open:
- `:` as equality. George: `a: b + 1` with `b: a + 1` should follow the
  mathematics. Read as equations these two have no solution (a = a + 2);
  `a: b + 1`, `b: 2 * a` has exactly one (a = -1, b = -2); `a: b + 1`,
  `b: a - 1` has infinitely many. Solving equations is more than Datalog
  resolves. Decide: refuse every value cycle, or solve those with exactly
  one solution (which kinds: linear only?) and report none or many.
- "Many" has two meanings that meet: all of them at once (`[1, 2, 3]`, can
  be walked) and one of them, not known which (`a: b + 1`, `b: a - 1`).
  They are the same when the answers can be listed (`x * x = 4` gives 2 and
  -2) and differ when they cannot. Is a name ever "one of these, not yet
  known", or is many always a collection?
- George's sketch: many describes itself, `enum Plurality { case none;
  case one; case many: Plurality }`. One reading: the payload answers "how
  many?" with the same three, so `many: one` is a known count that can be
  walked and `many: many` is not determined, which separates the two
  meanings above. The other: a many is built of pluralities, which is the
  shape of a list or tree. Which is meant, where the value lives
  (`case one: T`?), and what `many: none` is.
- Enum payloads are declared as a member is (implemented 2026-11-27, in
  a block since 2026-11-29): `case loaded: Array<Item>` for one value, and
  named slots in a block, `case failed: { let reason: String;  let code:
  Int }`. `case loaded(Int)` and `case failed: (reason: String)` are
  refused: parentheses fill slots, a block declares them. A slot without a
  name is `let _: Int`, filled by its position, `case pair: { let _: Int;
  let _: Int }`; that spelling is Claude's, to keep unnamed payloads
  working, and George has not seen it. A case is a
  named branch: a construct is all of its named branches and an enum exactly
  one of them. Building and testing are unchanged, `.loaded(items)` and
  `phase = .loaded(let items)`. Open: whether those stay.
- No tuples (George, 2026-11-27). `(reason: String, code: Int)` is slots:
  a construct written inline, without a name, because a construct cannot be
  declared in place. Parameter lists and construction arguments are the
  same thing, and `<…>` is the same for type slots. Accepted direction,
  not implemented: inline slots may be written wherever a type goes,
  `let point: (x: Int, y: Int)`, `function size(): (width: Int, height: Int)`;
  today they exist only after `case name:`. To settle before building:
  a value is built
  as `(x: 1, y: 2)` and read as `point.x`, `pair.0`; inline slots hold
  values only, and anything with functions, `state`, `derived` or macros is
  a named construct.
  Decided (George, 2026-11-27): two written alike are one type, labels
  included. The identity is per type, not per shape: `Int` is found once
  and shared everywhere, a known variable. A shape is not entered as a
  type of its own; two shapes are compared slot by slot at the discrete
  places they meet (an assignment, an argument, a result), and each slot
  is an identity comparison.
- Half-formed (George, 2026-11-28): once blocks give values, `enum` may be
  a macro on a construct that makes exactly one of its named branches hold,
  where a plain construct holds all of them. Not thought through.
- One shape for a declaration: see "One block" below.
- A named branch with a condition, `let big: count > 10 -> count`: an
  optional, or refused?
- A `let` that reads a `state`: pinned to where it is written, or refused
  unless it is a `derived`?
- A value whose computation acts (prints, writes) keeps its written order;
  the read and write facts decide which values float.
- One declaration of a name per block, since "the one above" has no meaning.
- The C compiler narrows with a stack and orders members in a separate pass.
  One resolver over facts is a rewrite, likely for the self-hosted compiler.

### One block: types, functions and values

A model discussed with George on 2026-11-29; the parts marked decided are
his. Built on his request that day: payloads in a block, and a function's
open slots as lines of its body (points 2 and 5, see "What is built"
below), and filled lets as defaults (point 6). Not built: everything
under "not settled".

The model:

1. A line is a name, a colon and what fills it, at every level. A type on
   the right is an open slot, a value a filled one, a block more lines:
   `let width: Int`, `let width: 5`, `Box: { … }`.
2. Decided: `{ … }` holds statements (declarations, actions, branches),
   separated by a line end or `;`. `( … )` holds expressions, separated by
   `,`. So `{ … }` declares slots and `( … )` fills them, at a construction
   and a call.
3. Decided: the word `construct` stays, `construct Box { let width: Int;
   let height: Int }`, though `Box: { … }` would say the same by shape.
   Members keep `let`, `state`, `derived`, `binding`, which say how a slot
   behaves over time.
4. What a block is follows from its lines:
   - nothing open, ends in a value: a value, had at once (a value block);
   - something open, ends in a value: a function, which waits to be filled;
   - something open, no value: a type; filling it gives the filled block;
   - actions and no value: it runs each time it is called, `tick()`.
5. A function has no parameter list. Its open slots are lines of its body,
   and a call fills them as a construction does:
   `construct ask: String { let text: String;  return "hi " + text }`,
   `ask(text: "George")`. A function with nothing open that ends in a
   value is a value block.
6. A filled `let` is a default the caller may replace, as in a construct
   today (`let value: 0`). So every `let` of a function is reachable from
   outside, and parameter defaults need no form of their own.

What is built (2026-11-29):

- `construct name<…>: Result { … }`; a parameter list is refused. A top
  line of the body with a type and no value is an open slot and becomes
  the function's parameter, in line order: `let text: String`, `let where:
  (Element) -> Bool`, `binding count: Int`. A slot may stand after an
  action. Lines inside a nested block are not slots.
- A `@builtin` or `@extern` function states its slots alone,
  `@builtin construct read: Element { let at: Int }`.
- `let name: Name` with a bare name is written as a copy is. A value wins:
  a name declared on a line above (the parser), a member of an owner, a
  value generic or a literal word such as `true` (resolution) makes it a
  copy; otherwise it is a slot. `let c: Light.Color` is a slot when the
  path names a nested type and a member read otherwise.
- `state name: Type` and `derived` are never slots.
- A top `let name: value` is a default: `ask(text: "George", greeting:
  "yo ")`. Arguments follow the order of the lines; a replaced let's value
  is not computed. Native code compiles one variant per set of replaced
  lets, which takes them as parameters and skips their lines; the
  evaluator binds them before the body runs.

What that changed or left, to decide:

- `let empty: Int?` at the top of a function used to be a local that
  starts absent; it is now an open slot. `state empty: Int?` still starts
  absent.
- In a function inside `#graph`, a #splice alone on a top `let` line is
  read as the slot's type, `let other: #target.name`. A spliced value
  there has no form (`let value: #off`); a test uses `state` for it. The
  parser cannot tell the two, and the evaluator is not asked.
- Macros keep their parameter list, `macro counted(limit: Int): Parameter`,
  with `$name` for a binding. Functions and macros now differ.
- `let w: (Int)` and `let v: Int | Bool` at a function's top are read as
  values, so they report "'Int' names a type, not a value" where a
  parameter list gave a hint about function types and unions.
- Filled lets: which ones a call replaces is a bit set, so a function's
  65th filled let and later ones cannot be replaced. Order is compared by
  source position. A label naming nothing is reported as such only when
  the function has a filled let; otherwise the count is. Replaced lets
  count toward the 8 registers a call has.
- The slot rule is decided in two places, the parser and resolution
  (`settleOpenSlots`), which runs three times because members, extensions
  and literal words become known at different points. One resolver over
  facts would decide it once.

The same five things, as written before 2026-11-29 and now:

```range
construct Box { let width: Int;  let height: Int }               // unchanged

function ask(text: String): String { let greeting: "hi ";  return greeting + text }
construct ask: String { let text: String;  let greeting: "hi ";  return greeting + text }

case failed: (reason: String, code: Int)
case failed: { let reason: String;  let code: Int }

let size: { n > 10 -> "big";  n > 5 -> "medium";  "small" }     // unchanged

function tick() { count: count + 1 }
construct tick { count: count + 1 }
```

A block gives its result, or itself (George, 2026-11-29; a model, not built):

- A block with a declared result gives that and is dropped; with none it
  gives itself, filled. So a construct is a function with no result, and
  `return` is a `derived` read once where a kept block's `derived` is read
  by name as often as wanted. A thing runs logic and answers reads.

```range
construct ask: String { let text: String;  return "hi " + text }   // String comes out
construct Surface {                                               // the block comes out
    let alpha: Float
    let light: Float
    derived seen: light * alpha
}
```

- Reversed on 2026-12-13: `function` is written again (see "Decided by
  George on 2026-12-13"). What follows is history.
- Built 2026-11-29 on George's word ("action is also a construct so
  function is construct"): the keyword `function` is gone and `construct`
  declares both. In C they are still two node kinds, and the parser picks
  one by looking ahead (`constructRuns`): a block runs when it names an
  operator, declares a result, is `@builtin` or `@extern`, or has a top
  line that is a statement; otherwise it is kept.

```range
construct Box { let width: Int;  let height: Int }          // kept
construct ask: String { let text: String;  return "hi " + text }
construct tick { count: count + 1 }                         // runs: a statement
@builtin construct print { let message: String }            // runs: C's
```

- What that left, to decide:
  - A block with no result that only declares is kept, so
    `construct start { let input: Int }` is a type and a macro targeting
    `Function` does not see it. Tests that meant a function there end in
    `return`. The model says the two are one thing; C does not yet.
  - A method that does nothing, `construct tick {}`, is a nested type.
  - Macros still target `Function` or `Construct`, and diagnostics still say
    "function". `enum` does not collapse: a function's slots are all filled
    together, so none says "exactly one of these".
  - The look-ahead guesses a line's start from the token before it, so a
    member's value continued on the next line after a name or `)` would be
    read as a statement.
  - A kept construct still takes no statements: `construct Box { let w: Int;
    print(message: "made") }` is read as a function with no result.
- Built 2026-11-29 on George's word: a construct that runs does not write
  its result's type; `return` says what comes out, "a script of what this
  thing is". `construct describe { let n: Int;  return "small" }`,
  `construct = { let other: Fraction;  return numerator = other.numerator }`.
  - `: Type` is refused on a construct with a body; it stays only where C
    or a library implements the construct, `@builtin construct read:
    Element { let at: Int }`, `@extern`.
  - The result is the one type the returns give. A literal takes the
    others' type (`return 0` beside `return count`, an `Int<bits: 8>`),
    or its default with nothing to lean on (`construct seven { return 7 }`
    is Int). `.absent` beside T, or T? beside T, gives T?; `.red` takes
    the others' enum. Returns of two types are refused, naming both and
    where; `return .absent` or `return .red` alone is refused, pointing at
    `Light.red` and `Int?.absent`. No return of a value: no result; and
    when every path also ends in a call that never returns (`diagnostic`),
    the call's type, Never, so a call of it diverges.
  - A construct that calls itself, directly or through others, takes its
    type from the returns that do not; when every return reads its own
    result it is refused. Built 2026-12-01 for cycles through others: a
    function decided while one it reaches is still deciding is
    provisional (what its own base cases give, or nothing), and is typed
    again once that one is decided (`decidedResult`, `settleProvisional`).
  - How: typing a call types the callee's body on demand, in its key, once
    (`typeOnDemand`). The body is typed with no result while its returns
    are noted (`RangeFlagResulting` marks it); literals and `.case`
    returns are kept with their scope and typed once the result is known
    (`decideResult`, `settleReturns`). A call of itself in that pass reads
    no result; then the whole body is typed again in the result. Generics
    are typed per specialization, so the result is per specialization.
- What that left (gaps, C shortcuts, limits):
  - Macro time runs before typing, so `#target.output` is absent for a
    construct with a body: it names a written result type only. @equatable
    no longer checks that `=` returns Bool; C checks it as `=` is typed,
    for every type ("Bad's '=' must return Bool; it returns Int"): a C
    shortcut where Range checked before.
  - In a cycle whose base cases give different types, the first decided
    takes the provisional type of the other, so the mismatch is reported
    at a base case ("return requires Int; found Bool"), not as two types.
  - A loop on the literal `true` that no `break` leaves ends only by
    returning, so nothing need follow it (built 2026-12-01). `true { … }`
    compiles because `true` is a Bool, but it is not a form Range teaches:
    a loop that runs until something stops it is written on a real
    condition, a state the body clears or a check on the cursor.
  - A generic argument is no longer inferred from the expected result,
    except for a @builtin or @extern construct: `construct nothing<Value>
    { return Value?.absent }` is called `nothing<Int>()`.
  - `.absent` beside a T that is itself optional takes T's own absence, per
    specialization: in Array<String?>, `return .absent` beside
    `return read(at: at)` gives String?, not String??. Collection writes
    `return Element?.absent`.
  - Only a literal itself leans: `let v: { c -> 1;  2 }; return v`
    beside an `Int<bits: 8>` gives Int and is refused as two types.
  - Values that a macro type admits do not join: `return apple` and
    `return banana` are two types, even where both apply @fruit. A test
    holds the @fruit first (`state made: Array<@fruit>()`). Refusing keeps
    a union open (below).
  - A face holds a constraint's emitted functions without bodies, so a
    generic body checked once reads a face function's result as known only
    per specialization (`T: @greets`, `a.greeting().count`): that check
    no longer catches a misuse of the result; each specialization does.
  - A body that calls itself is typed twice, so what the first pass
    lowered there (a call an operator stands for) stays in memory unread.
  - A return in a nested closure is the closure's, as before; a closure's
    result is still decided by its first return.
  - George, 2026-11-29: do several returns make `enum` unnecessary? The
    returns of a block are "exactly one of these", the shape the model
    lacked. It would need returns of different types to give their union,
    and a case to be a construct. Open: a name for the set that nothing
    has to run to get, cases that are plain words (`true`, `.red`), and
    checking that every case is handled. Refusing mixed returns for now
    keeps this open: a refusal can later become a union.
    George's lean the same day: keep them separate, "one is a thing,
    another one is a state or one of the things". `enum` stays.
- First step that adds behaviour: statements at the top of a construct,
  run when it is filled. Not built; a construct body holds members only.
- What making the two one kind in C would mean: every top `let` of a
  resultless function is a field (needs scope control by macros); a function name is a type name;
  `extension` and `#target.members` apply to functions; constructs and
  functions are separate node kinds in C.

Where it contradicts itself or is not settled:

- "Each of these" and "exactly one of these" have no shape of their own.
  It is the same gap in three places: a construct against an enum, a block
  of actions against a choice of one action (what `switch` did, with its
  `default`, until 2026-11-29), and a value block that must name its last case as a bare
  value, losing the check that every case is covered. A proposal: a
  `{ … }` standing alone as a statement is a choice, read as a value block
  is. Everything else waits on this.
- A word may go only where the shape alone says what the line is, without
  reading its body. `construct` passes and stays anyway. `function` does not: `log: { let
  message: String;  print(message: message) }` is written as a type and
  as a value block are. `enum` does not, by the point above.
- Every `let` public is more parameters than anyone wants. Decided
  (George, 2026-11-29): nothing in the language closes a line; scope
  control comes later as macros, which annotate what is separate and not
  to be filled from outside. Until then every `let` of a function is open.
  Set aside: `derived` as the closed kind, "no value means open", and
  position.
- Discussed with George on 2026-11-30, not built: a construct is still
  there after it runs. A call always gives the construct, and `return`
  says only what it reads as where a value is wanted:
  `let a: ask(text: "George")`, then `a` reads as what `ask` returned and
  `a.text` is "George". A type is the same thing without a `return`, so
  it reads as itself, and nothing is told apart by the body's lines. His
  words: stop thinking object or function, "more like merged behavior and
  property list". Today a construct that runs gives only its result and
  `a.text` is refused. Open: a slot named as a member of the result
  (`count` beside a String result) needs a rule; what is kept when only
  the result is read; whether `return` in the middle leaves later lets
  unset.
- `derived` in a construct is computed again when what it reads changes;
  a local in a function is computed once, at its line. One word needs one
  meaning.
- Slots are free of order and actions are not. What a `let` written after
  an action or inside a loop is, and whether it can be filled.
- A function's signature is no longer one line; its inputs are found by
  reading the top of its body. The form with slots in a block of their
  own, `construct ask { text: String }: String { … }`, keeps it together
  but puts two blocks in a row, and a function with nothing open is then
  ambiguous.
- Value generics declare slots in `<bits: 64>`, and a macro's
  parameters in `( … )`; neither is discussed.
- Inline slots split the same way: the type `{ let x: Int;  let y: Int }`,
  the value `(x: 1, y: 2)`. A value block is `{ … }` too, so a block of
  slots and a block of branches are told apart only by their lines.
- A call inside a value block is the block's outcome or an action by
  whether its function has a result.
- Macros select a declaration by its grammar type (`Construct`,
  `Function`). Dropping a word does not drop the type, but the parser must
  then find it by shape.
- Decided (George, 2026-11-29): a binding parameter, as a line of the
  body, is `binding count: Int`, as a member is; it has no default, so it
  is always open and the call must pass it, `bump(count: $total)`. The
  `$count: Int` parameter spelling of 2026-11-28 goes with the parameter
  list. A parameter has one name, which is its label; that is already the
  rule ("parameters require a single name used as the argument label"), so
  nothing is lost.
- The departure from Swift is large. A file in which every line is
  `name: something {` has no landmarks for a reader.

### How optionality is spelled
Optionality on the type is fine; the bare `?` (`Int?`, `Int?.absent`,
`Array<String?>`) feels iffy. Moving `?` onto bindings was rejected because
it splits one concept by position.

### Floats
**Implemented 2026-11-08:** `Float<bits: 64>`, 32 or 64 bits, with no
`Double`. A literal has digits on both sides of the dot, and an integer literal
never fills a float. No float is NaN: `inf - inf`, `0.0 * inf` and `inf / inf`
trap, and so does dividing by zero, as in mathematics, where it is undefined.
Infinity means only "larger than any Float", reached by overflow. See
Testing/Compiler/Native/Floats.range and FloatValues.range. Still to decide:

- **Implemented 2026-11-13:** a number made from a value of another number
  type converts it, `Float(n)`, `Int<bits: 8>(n)`, `Float<bits: 32>(f)`, and
  keeps the value or traps: an integer that does not fit, an integer the
  float has no exact value for (George chose trapping over rounding), a
  64-bit float with no exact 32-bit one. See Conversions.range. Open:
  - `Int(f)` is refused. How a fraction rounds is not decided, and George
    wants `floor`, `truncated` and `rounded` to live in a `Math` namespace,
    which waits on namespacing.
  - With every conversion exact, `Float<bits: 32>(0.1)` of a 64-bit value
    and `Float(n)` of a large counter trap. A rounding spelling for those
    is not designed; it belongs with the `Math` functions.
  - Conversion is a C primitive on the construction form, warned as one.
    Range declares nothing for it.
- How infinity is written, with no static members: perhaps a word the float
  literal rule selects, as `true` is for `Bool`.
- Exponent literals: `1e-9` cannot be written, only `0.000000001`, though
  print writes very large and small values as `1e+20`.
- `%` on floats: proposed left out at first; when added, truncating to match
  `Int`'s `%`, with the IEEE remainder as a named function.

### Richer than color
George, 2026-12-01: a color is one value per pixel, and something richer
may serve better later: a fill that varies across a shape (gradients,
noise), materials that answer light, or a spectrum rather than three
numbers. Color comes first; this waits for shapes and the scene.

### Union types
They were removed in 798beab7: `A | B` in a type is an error that points to
an enum with one case per alternative, because `|` is logical or. Reusing
`||` for types was rejected. Discuss together with `?`.

Constraints are being reopened as logic over types (`@comparable |
@hashable`), where `|` reads as logical or: "this face or that one". That
reverses the reason they were removed. Heterogeneous arrays do not use them:
they hold a macro type, `Array<@fruit>` (below).

### `named:` lookup and heterogeneous collections
`#target.members.first(named: "value")` will come back. Selecting elements
of a collection by a shared property is central to heterogeneous collections.
The path back is generic constraints, as the type of a type slot. See
"Macros in place of protocols and classes" below.

**Heterogeneous arrays: accepted 2026-10-31.** `Array<@fruit>`, `@fruit`
values with `@fruit`'s face, `fruit = Apple` with its narrowing, the
partitioned storage, `remove(at:)` and `slice(at:)` are implemented; see
Testing/Compiler/Native/MacroValues.range and Partitioned.range. Still to do:

- When `filter`'s predicate is exactly a type test, the result can share
  that type's block, copy-on-write, instead of copying the Apples out. That
  needs a slot primitive that hands one type's block to another collection's
  `@many` member, with Range code setting its count and capacity.
- Accepted by George on 2026-11-02, and already implemented:
  - Two `@fruit` values compare with the built-in `=`. Different types are
    never equal; the same type uses that type's own `=`.
  - A face member whose signature names the face's own type, as
    `heavier(other: #target.name)` does, is not callable on a `@fruit`
    value, since that type differs from value to value. It is callable on a
    concrete type, after narrowing (`a = Kiwi & c = Kiwi &
    a.heavier(other: c)`), or through `<T: @fruit>`. Writing
    `other: @fruit` makes it callable on any fruit.
  - A `@fruit` value has only `@fruit`'s face. A member that every
    conforming type happens to declare, such as `color`, is read after
    narrowing (`a = Apple & c = Banana & a.color = c.color`), or by having
    `@fruit` emit it.
- Payoff: `#target.members` as `Array<@member>`, which brings back
  `first(named:)`.
- Open:
  - `fruits.filter(only: Apple)` as a shorter spelling; it passes a type as
    an argument, which Range does nowhere at run time.
  - `{ fruit in fruit = Apple }` reads oddly: a closure's `in` reads like
    `for … in`, singular in plural.

### Macros in place of protocols and classes
Range has neither protocols nor classes; macros cover conformance checks,
default implementations and retroactive conformance (applied on an
extension). What protocols and classes give that Range does not have yet:

- **A constraint that carries an element type.** A face may name only T,
  its own members and the program's declarations, so `T: @collection` is
  rejected: "@collection cannot be a constraint: its 'elements' names
  Element, which each target declares for itself". Generic code over
  collections writes `Array<T>`. Protocols answer this with associated types;
  Range has no design for it yet.
- **Values of different types at run time.** This is the heterogeneous
  array, `Array<@fruit>`, accepted 2026-10-31 (see `named:` above).
- **Shared identity.** Range does not nest values that point at each other; it
  references them by ID, as in `let parent: ID?`. No ID type exists in
  Language/Types today. The July 2026 model had
  `Identifier { name, id, parent }`.

Ideas from algebraic subtyping (Dolan, MLscript) worth keeping, without its
inference engine: Range writes signatures and checks generics against
their constraints, so there is nothing for biunification to solve.

- Structural "has these members" requirements, checked per specialization,
  give `named:` lookup without runtime field shuffling. Only a runtime
  collection of different types brings back the layout question.
- If union types return, they are joins, with `Never` as bottom.
- Value collections are copy-on-write, so `Array<T>` can be covariant safely.

### A macro's inputs, and `:` as "bound to"
George, 2026-11-29. Decided, not built: a macro has no parameter list; its
inputs are open slots in its body, as a construct's are.
`macro counted: Parameter { let limit: Int;  … }`, `@counted(limit: 10)`.

Decided the same day, not built: `:` is allowed after any
declared name and always says what the name is bound to, and the body then
reads that thing and its properties. `macro collection: Construct` is
bound to a construct; `construct last: Array { … }` would be bound to
Array, which is what `extension Array { construct last { … } }` says now.
With it the keyword `extension` goes ("everything is a mapped
relationship"). The name before `:` is the handle for what follows it, as
`something.bits` is for `let something: Int`: `collection.members` in
place of `#target.members`.
Open: stored members and nested types added from outside a type, and a
macro applied to a type from outside (`@equatable extension Fraction {}`),
have no form without `extension`; inside a construct its own name is also
a call of itself; an operator has no name to be a handle; C's blocks still write a result there, `@builtin construct read:
Element`; whether the body reads the bound thing's properties bare or by a
name (`#target` today, and bare names in a macro are lexical).

### One thing under two sets of names
George, 2026-11-29, exploring, not decided: `construct Color: Vector<3> {
let r: x;  let g: y;  let b: z }`. A filled let is a default the maker may
replace, so this reads a vector and offers its values. He wants it
symmetrical, neither side first: a Color and a Vector as the same thing
named two ways. That holds only while every line is a rename; a line with
logic (`let r: x * 2`) goes one way. Open: whether a Color is then a
Vector where one is wanted, and how writing through (`binding r: x`,
a binding filled from what the block is made from) relates to it.

### `macro` stays a keyword
George, 2026-12-01, decided: `macro` stays, apart from `construct`. `@name`
means one thing, "run this macro on the declaration below"; `#target` reads
that declaration and `#graph` marks what is emitted. Giving to an existing
type is `@addable extension Counter {}`; several `@` lines each run.
Considered from 2026-11-29 to 2026-12-01 and dropped, because each gave
`@` a second meaning or left a macro's own lines and its emitted lines
unmarked: no `macro` keyword (`#graph` in any construct, or `@macro`);
`@construct`, `@enum`, `@let` in place of the grammar types; `@` in both
directions ("omnidirectional"), with `@Counter construct add` attaching add
to Counter; a macro body with no `#graph`, every line landing;
`#construct { }` and `#function { }` blocks in place of `#target`. Applying
a plain construct with `@` (`@Array construct Stack<Element> {}`, the
"maker") was built on 2026-11-30 and removed on 2026-12-01 with the two
rules it changed: a macro's emitted line clashes again with one the target
wrote, and a macro reaching a declaration twice is refused again.
Open:
- `equatable` is written twice, for `Construct` and for `Enum`, with the
  same body: a macro names one target type. Proposal: a macro may name two.
- What a macro computed is thrown away. Proposal, Claude's: a macro's own
  `let` lines stay with the application and read by the macro's name,
  `#target.equatable.written`, from another macro. Not decided.
- Taking another type's lines has no short form: the lines live in a macro.

### No `construct` keyword
Reversed on 2026-12-13: `construct`, `enum`, `case` and `function` are
written again (see "Decided by George on 2026-12-13"). What follows is
history.

George, 2026-12-01, built the same day. A declaration is a name and its
block, `Counter { state total: 0;  add { let by: Int;  total: total + by } }`,
and a call has `()`. `enum`, `macro` and `extension` keep their keywords.
What C or a library implements is a reference: its block holds its slots
and one `return` line naming the type it gives, `@builtin read { let at:
Int;  return Element }`; `: Type` after a name is no longer written
anywhere, so `:` after a name is only a write. The language sources, the
tests and the editor's language server are in this form; the word
`construct` at the start of a line is now only a name.
How the parser tells:
- `name {` or `name<T> {` at the start of a line declares, unless the block
  opens with `x in`: `each { x in … }` is still a call with a closure.
- An operator that starts a line and opens a block, `+ { … }`, declares
  that operator; it does not carry on the line before it.
- At the top level `name(` is read as a declaration, to say that slots are
  lines of the body.
Unchanged: a type and a function are told apart by the body, and a
reference from a type with one member only by `@builtin`. C still has two
node kinds, and messages still say "construct" for the thing.
Gaps:
- Examples in the earlier sections of this file, the website posts and
  source snapshots, Development and Benchmarks still show `construct`.
- A block declared inside a block that runs is parsed, and native code for
  it is still not implemented, as before.
- `return` in a reference is followed by a type and in a body by a value;
  nothing but `@builtin` or `@extern` tells which.

### Which `@extern` calls can become Range?
- `compilerSlice` can go once Range can read the whole source, not just
  the prefix before the first zero. Use counted storage and byte ranges;
  source offsets need not be UTF-8 scalar boundaries.
- Keep spans and tokens in Range after lexing. The driver and outline
  reader currently ask C for each field of records Range just produced.
  The C parser still needs a view of them, including interpolation spans
  and deferred lex failures. Likewise the Mach-O writer reads machine
  code and relocation records back through individual calls.
- `Bounds.range` still uses `nextafter` and `nextafterf` for strict
  endpoints. A representable-neighbor operation needs both widths,
  infinities, signed zero and subnormals. For the remaining math imports,
  compare accuracy and speed before replacing them. Keep OS calls and
  libraries behind typed declarations: multiple `objc_msgSend` signatures
  describe different calling conventions, not duplicate implementations.

### Range as the core of a C program
George, 2026-12-01, wanted: C is not a place Range reaches out to. Range
compiles into what C compiles into, so one linked program holds both and
either side uses the other's names; the first project is the `range`
command itself, Range at its center and the compiler's C around it.
Built the same day, the first step: `compiler --object -o core.o …` writes
a relocatable object in place of a finished program. The entry block is
`main`, every top-level function is a symbol C calls (`half` is `_half`),
and a function another language provides, `@extern triple { let n: Int;
return Int }`, is found by the linker: `clang core.o host.c`. A program
written without `--object` finds such a function in libSystem when it
starts, so `@extern getpid { return Int<bits: 32> }` runs as is.
Gaps:
- Integers and text cross. Text goes to C as the address of a copy of its
  bytes ended by a zero byte, freed after the call, and text C gives is
  copied up to its zero byte; a Range function C calls takes the value
  itself, `struct { const char *bytes; long count; void *block; }`. Text C
  gives as no address traps, where an optional would say so: `return
  String?` is not read. A byte of zero inside a text ends it for C.
- Built 2026-12-01: a call of a provided function passes values as the
  Arm64 standard says: integers in x0-x7, floats in v0-v7, and a construct
  whose stored members are all `let`s holding scalars as C passes that
  struct. Up to four floats of one width go in that many float registers
  (`Rect { let x: Float … }` is a CGRect), anything else up to 16 bytes as
  its bytes in one or two x registers. A result comes back the same way.
  Still refused: a construct over 16 bytes that is not four floats (C
  passes it by address), an array, an enum, more than 8 registers of a
  kind (C puts the rest on the stack), and a variadic function, which
  Apple's C passes on the stack. A Range function C calls still takes
  floats and constructs as it did. A result narrower than 64 bits is read
  at its width; a parameter narrower than 64 bits that C passes is not.
- `Address` (Language/Types) is a place the system handed out: one
  `let value: Int<bits: 64, signed: false>`, passed as a pointer is.
  `Address(value: 0)` is NULL. Range never reads through one; whether it
  ever should, and whether it stays a construct or becomes a scalar of its
  own, is open.
- `@extern(symbol: "objc_msgSend", library: "/usr/lib/libobjc.A.dylib")`:
  `symbol` is the name C knows when it differs from the declaration's, so
  one C function can be declared in several shapes; `library` is loaded
  when a program starts, a load command beside libSystem's. With
  `--object` the library is the linker's to find (`-l`, `-framework`).
  Both are read as literals by C from the application.
- Every top-level function is named, the language's own among them
  (`integerValueFits`); a name C also defines clashes at link time. A name
  two functions share, a method and a generic function are not named.
- Without `--object`, a provided function missing from libSystem fails when
  the program starts, not when it is compiled.
- The object is one section with no debug information.
The project is named Command Range, and the command typed is `range`
(George, 2026-12-01).
Built: a program reads what it was started with. `argumentCount()` and
`argument(at: 1)` are C primitives that read it from the system, and
`arguments()`, written in Range on them, gives every word as an
`Array<String>`. They have no value at macro time.
The entry block takes them as its open slot, `@main { let arguments:
Array<String>  … }`: a top line that states a type alone, as a function's
slot is. Typing records the call `arguments()` beside it as its value.
- C finds `arguments` by name to fill the slot.
- The slot is told from a local without a value only by standing at the
  top of the entry block; a block applying another macro has none.
Built 2026-12-01: `range build <file-or-folder> [-o program]` and `range
run <file-or-folder> [words…]`. Language/Command/Range.range is the
command; `Language/Compiler/Tools/build-range <output>` compiles it with
`--object`, with the compiler's driver and lexer, and links it with the
compiler's C; the driver's `compile(source:uses:output:)` compiles with the
language's folder the repository was in when `range` was built. `build`
names the program after the file or folder, in the current folder. `run`
builds into `$TMPDIR` and becomes the program with `execute(program,
from)`, C written for the command, which passes on the words after the
source. Through `range` the compiler leaves out its notes on its own C (`--quiet`).
Gaps:
- `run` needs `TMPDIR`, which macOS always sets: with none `getenv` gives
  no text and the command traps.
- `execute` exists because a list of words cannot cross to C yet; with
  arrays crossing, `execv` is declared in Range and it goes.
- Moving the repository leaves `range` looking in the old folder.
A window (now the Quads example in `App/Examples`), 2026-12-01: Range
opens an AppKit window and fills a rectangle in it, through the
Objective-C runtime, with no C of its own, and drives the event loop
itself, by polling. What it shows:
- Each message's shape is declared by hand, one `objc_msgSend` per shape.
  A macro could write them from a description of the class.
- AppKit is loaded by calling `dlopen`, since nothing the program calls
  lives in it.
- The rectangle is a layer's background color. Drawing anything else needs
  Core Graphics calls with a context, or a pixel buffer handed over, which
  needs an array's bytes to cross.
- There is no menu, so Command-Q does nothing; closing the window ends the
  program.
Open, George to decide: a reference without `@extern` or `@builtin`, told
by its `return` naming a type (`getpid { return Int }`); one that gives
nothing would write `return Void`, since slots alone are a type.

### The compiler's lexer in Range
Built 2026-12-01: the first part of the compiler written in Range.
Language/Compiler/Range/Lexer.range lexes, Driver.range runs the compiler,
and Language/Compiler/Main/Main.range is the `range-compiler` entry; the
rest is C. C cannot call Range yet, so Range is the caller: the driver hands
C the command's words and drives its steps (`compilerBegin`, `compilerRead`,
`compilerParse`, `compilerFinish` in compiler.c), and the lexer hands C one
token per call (`compilerSpan`, `compilerToken`, `compilerLexFailure` in
lexer.c), since arrays do not cross. The parser reads them as it read the C
scanner's, and a lex error is still reported only when the parser reaches
it. The output is byte for byte the pure C compiler's.
Gaps:
- The C scanner stays as the seed: built with `RANGE_SEED`,
  build-range-compiler compiles the Range half with it, then links that
  object with the C. The C tests that parse text of their own
  (Testing/Compiler/Graph, Literal) use it too, so they do not exercise the
  Range lexer. It goes once a released compiler can build the next one.
- The parser lexes each `\( )` in a string as a span of its own, on the
  string's line from column 1. The lexer finds those spans by walking each
  string as parseString does, so the rule is written twice, in Range and in
  C; C aborts if the parser asks for a span the lexer did not hand over.
- Messages stay in C: Range cannot make text from one byte, so a failure is
  handed over as a number, and C writes "unexpected character '%c'". Waits
  on text from bytes (`String(byte:)`, `String(bytes:)`), whose spelling
  George has not decided: a construction form C provides needs a way to be
  declared, since construction labels are members.
- A carriage return has no string escape, so the lexer writes it as 13.
- Text from C ends at its first zero byte, so the lexer reads the bytes from
  one on through `compilerByte`.

### Projects
Built 2026-12-02, a first version: a folder holding Project.range is a
project, which names the program and the folders it imports.

    @project Notes {
        import View, Math
    }

`range build Notes/` writes `Notes` (unless `-o`), compiled with the
folders `<language>/../View` and `<language>/../Math`, beside the language's
folder, where they are to be git submodules. The language (Core,
Functions, Gpu, Grammar, Macros, Types) and View are always compiled
and never imported; a project importing View gets it once. The driver
reads Project.range before the compilation (Compiler/Range/Project.range)
through the compiler's own steps: C reads the file, the Range lexer and name
index read it, nothing is parsed. A name with no folder is an error at the
name, `Project.range:4:22: error[project]: …`, and nothing is compiled.
Project.range is then compiled with the program, where `@project`
(Language/Macros/Project.range) refuses any member or function, and a
project without a name, `@project { }`, is a block no macro targets. Tests:
Testing/Compiler/Projects, run by check-compiler-native.
`import` takes a list, `import Math, Text`, at a file's top (each name as
`import X` alone) and in a construct's body.
- In a construct, C keeps the imports and looks nothing up: they are for the
  macros applied to it, and one applying no macro is refused. Construct has
  no `imports` field yet, so `@project` cannot read them; the driver does.
  Whether `import` in an ordinary construct should mean what it means at the
  top, scoped to the construct, is open.
- Errors from `@project` are located in the macro's file, as every macro's
  are.
- Left: programs inside a project (several `@main`s, each named); Range's
  own root Project.range, whose program is "core"; a version; the imports of
  an imported folder (its own Project.range is compiled, but its imports are
  not followed); folders from anywhere but beside the language's; and
  View coming only from a project's import, rather than being compiled
  into every program.

Accepted by George on 2026-12-02, not built; it replaces parts of the first
version above:
- A project is not a file name. Range gathers the sources under the path
  being compiled, and the project is the construct that applied `@project`,
  in whichever file; the name index already holds each attribute with what
  it is applied to. One `@project` under a compiled path, for now; a second
  is an error.
- `import` is written at the top level only. It leaves the body of
  `@project`, and the construct-body `import` built today goes, with its
  refusals.

      import View, Math

      @project Notes { }

- Every `import` under the path is seen, and the folder it names joins the
  whole compilation. Nothing is compiled that nothing imports (View
  included), an imported folder's own imports follow by the same rule, and
  what is used is known for linking. Calling a space's functions bare stays
  per file: the file that writes `import Math`.
- Several entry points: a `@main` may be named, and each is a program. At
  most one unnamed `@main`, the project's own.

      @main { … }            // Notes
      @main server { … }     // server

Open: how `range run` picks a named main; what a named `@main` in a lone
file with no `@project` writes.

### The processor, and Construct as the one thing
Accepted by George on 2026-12-02, not built:
- The Range lexer becomes a processor. It lays the source out as names, each
  with what follows it and where it sits, and simple rules read that: a name
  and `{ }` declares, a name and `( )` uses. Names.range is most of this
  already (roles `use`, `application`, `declaration`, `attribute`, `label`;
  `applied`; a declaration's value as shape, application or block).
- Checking starts as a name check over it: a name and how it is used say
  that something does not exist, first as warnings beside C.
- The record is `Construct`. Everything is named: there is no bare block. A
  construct is named by its own name or by the attribute it is written with
  (`@main { }`, `@test { }`), and a named one with an attribute applies that
  macro.
- A construct holds members in the predeclared sets (let, state, derived,
  binding), conditions with their outcomes, and returns.
- `Function` leaves the grammar: a function is a construct that carries
  conditions and returns. Forms the language dropped (`enum`/`case`,
  `while`, `if`, `guard`) are never written into the processor; C keeps them
  until the Range side replaces it.
- Update on 2026-12-18 in Frontier's checkout. A named slot can supply the
  enum for a leading dot, including `Stack<axis: .x>`, `Stack(axis: .x)`
  and `Card(width: .fixed(points: 2.0))`. A bare return still needs the
  type name. Case tests continue to take their type from the other side.

Measured on 2026-12-02, the name check as it stands against C over every
test compile (1,528): it reports a name in 91 compiles C accepts, and says
nothing in 174 where C reports `undeclared`.
- Reported wrongly: names a macro gives (`@list(names: x, y, z)` and their
  uses, `@environment spacing: Spacing`, `Element` in the collection macros,
  a macro's argument read in its `#graph`); `Construct` as a macro's result
  when the grammar is not loaded; a case and a function of one name.
- Missed: `Names` as the type of a macro's argument (128), `true` (26), a
  macro applied that nothing declares, a name bound to the right of its use.

Direction George gave on 2026-12-03, drawn on the whiteboard, not built:
- The processor is not a step in a line. It is the node that holds the
  parts and understands them, and it has a direction: glyphs, then names and
  symbols, then what is reserved, then resolution, then shape understanding
  (rules, Construct, laws).
- Glyphs come first, not a list of symbols: where a glyph is, and where
  there is none. A space is no kind of glyph, only the absence of one; bytes
  are a detail under glyphs that nothing above sees.
- Names are runs of glyphs, and symbols are their byproduct: what is left
  between names. Symbols are their own spelling, never named (`open: "("`
  was refused as lossy).
- Reserved is a space of the processor: the reserved names (`let`, `state`,
  `derived`, `binding`, `return`, `for`, ...) and the reserved symbols, in
  one place. It took the place of a "Members" part.
- Resolution is what was seen with what: each thing is asked what it was
  seen with (`power` with `let` before it, `:` after it, `Power.on` as its
  value). One open relation in place of fixed ones; a rule is a question
  over it ("seen with `{` after it" declares). Exhaustive when the source
  can be written back from the records, byte for byte. Open: the few places
  a thing is seen (before, after, inside, as its value).
- The shape is understood through the rules, described in Range so the
  system on top can be written from the description.
- Needed first: a way to write a list of values. Proposed spelling,
  elements in the construction: `Array<String>("..<", "!=")`.
- Open: two symbols written with no gap (`).` in `f().x`) are one stretch of
  marks; which splits mean something is for the rules to say.

Built on 2026-12-03, the first check of the processor: the pair check
(Pairs.range). Every `{`, `(` and `[` closes and every closer closes the
opener before it, from the lexer's tokens alone, as `warning[pairs]` beside
C's parser on every compile. Measured over 1,537 test compiles: no warning
in any of the 572 C accepts, and the only warnings, in 2 of the 204 C fails
to parse, were a real `{` left open in a test's source (since closed).
- Left out: `<` and `>`, which also compare; the tokens inside a string's
  `\( )`, which the lexer hands to C and does not keep.
- It decides since 2026-12-03, on George's word, the first Range check to
  refuse a source itself: its findings are `error[pairs]`, counted with the
  parser's, and a source it refuses is never handed to C's parser, nor to
  the separator and name checks. So `@main { let n: (1 + 2] }` says only
  `this ']' does not close the '(' at 1:16`, where C also said
  `expected ')', found ']'`. All eight checks pass with it; none of native's
  463 rejections waited for C's words on an unclosed pair.
- C's parser still refuses an unclosed pair where the check does not look:
  inside a string's `\( )` and in text a macro builds. So its own pair
  errors cannot be taken out of C yet.
- Not measured again after the change: how many of the tests' refused
  compiles are now refused by the pair check alone.
- Several openers left open are several errors (one each); a closer that
  closes another opener is one error and ends the check.

Built on 2026-12-03, the second check: the separator check (Separators.range).
A `,` stands between two items and a `;` between two things on one line, so
each has something before it and something after it; a `;` joins only what
is on its own line. From tokens alone, as `warning[separators]`. Measured
over 1,707 test compiles: no warning in any of the 737 C accepts; the 8
warnings are the 4 programs C refuses for the same separator (`f(a: 1, b: 2,)`,
`return 0; }`, `let a: 1;` at a line's end, `{ ; return 0 }`).
- Left out: a missing separator after a closer (`f() g`, `{ } n`). The name
  check below finds the rest.
- It decides since 2026-12-03, on George's word, as the pair check does:
  its findings are `error[separators]`, and a source it refuses is never
  handed to C's parser or to the name check. So `print(message: "a",)` says
  only `this ',' separates two items; none follows it`.
- C's parser still refuses the same separators where the check does not
  look: inside a string's `\( )` and in text a macro builds.
- Its words are more general than C's were, since tokens do not say what
  is separated: `this ',' separates two items` where C said `no ',' after
  the last of the arguments`, `two things on one line` where C said `two
  statements`. Four of native's rejections now wait for the check's words.

Built on 2026-12-03, the third check: the name check (Adjacent.range). Two
things on one line, each a name, a number or a string, have a symbol between
them. A reserved name is seen with the name after it (`let n`, `return n`,
`for n in`, `macro`, `extension`, `import`), and a macro's name after `@`
with what it applies to (`@flat Box`). From tokens alone, as
`warning[names]`. Measured over 1,713 test compiles: no warning in any of
the 738 C accepts; all 52 compiles it warns in are among the 213 C fails to
parse (`f(a: 1 b: 2)`, `if c { }`, `guard … else`, `enum Light`, `case red`,
`while i < n`, `.5 return`).
- This is "seen with nothing", not yet "seen with a shape": a name between
  symbols is never asked which shape it is in. That is Resolution's question.
- Left out: what follows a closer, as above.
- It decides since 2026-12-04, on George's word, as the pair and separator
  checks do: its findings are `error[names]`, and a source it refuses is
  never handed to C's parser. All three token checks refuse now, and none
  warns (the warning primitive is gone).
- What that cost, over native's rejections: 18 sources are refused by the
  name check before C says its own words, and the check's words are
  general. Gone for a source's own text (C still says them for text a macro
  builds): `statements on one line are separated by ';'` (now `this
  'return' follows '1' with no symbol between them`), `expected ','
  between arguments`, `a declaration of names is written as its name and a
  block of them` for `enum Light`, `a declaration's names are written bare`
  for `case red`, `'let x' binds a name only in the condition of a branch`
  for `where`, `parameters require a single name used as the argument
  label`, `unexpected 'construct' at top level`. To say what C said, the
  check has to know which shape the two things stand in; that is
  Resolution's question.
- Seven other rejections left a `;` out beside their point (`let a: .5
  return 0`); C reached its own error first, the name check does not. Their
  sources have the `;` now, and say what they said.

Built on 2026-12-03, Resolution's first record (Seen.range): `--seen` lists,
for every name, what stands before it and what stands after it, from tokens
alone. A symbol or a reserved name is spelled as itself, anything else as
`name`, `number` or `string`, and a line's edge as `line`. It decides
nothing. Tallied over the 190 Range sources of Language, Examples and
Testing, 31,503 names:
- After a plain name: `:` 8,400, `(` 4,227, `.` 2,807, `{` 1,463, a line's
  edge 1,448, `)` 1,260, `=` 868, `,` 853, `<` 812, then operators. 31
  different things in all.
- Before and after together: 323 different pairs. The first few carry most
  names: `( _ :` and `, _ :` (a label), `let _ :` and `state _ :` (a member),
  `. _ (` (a use reached into), `line _ {` (a declaration), `line _ :` (a
  write).
- `name :` alone is four things (member, label, write, a case's value); what
  stands before tells them apart. So one side is not enough, two mostly is.

The chain, built the same day on George's "we need the whole chain": `--seen`
now asks every token, not only names, and adds what it is inside (the
opener around it, `source` at the top). Each record's `after` is the next
record and its `before` the one above. Over the same 190 sources: 74,026
records for the lexer's 74,026 tokens, no link broken; 36,200 symbols,
25,811 names, 5,749 reserved names, 5,084 numbers, 1,182 strings; 47,249
inside `{`, 22,490 inside `(`, 4,287 at the top; 1,511 different
(token, before, after, inside) records with names as `name`.
- Still lossy: a string and a number are listed as `string` and `number`,
  and spacing and comments are no tokens. The tokens inside a string's
  `\( )` are not in the chain.
- `inside` is one opener, not the name it belongs to (`Box {`, `print(`), and
  `<` `>` are no pair here either.
- Not recorded: what stands as a name's value after `:`. Nothing asks the
  chain a question yet; the three checks still read tokens directly.

The first question over the chain, built the same day: which shape a plain
name is in (`shapeOf`, Seen.range), from what stands before and after it,
what follows asked first. Over the 25,811 plain names of the 190 sources
none is unanswered: binds 8,451, reaches 4,199, uses 4,179, value 3,630,
operand 1,434, declares 1,366, led 856, angled 634, applies 499, chooses
265, lists 192, grouped 113, marked 73, alone 40.
- It gives one shape, the first that holds; a name is often in two
  (`box.width(` reaches and uses).
- `declares` is every `name {`, so a loop's or a choice's last name before
  its body counts as declaring. `angled` does not tell a generic from a
  comparison. `grouped` and `alone` are what is left, not shapes.
- Answering every name refuses nothing: no source is warned by it.

Direction George gave on 2026-12-03, not built: the chain should be a graph,
a "lexigraph" or identity graph. Bytes are identities, and everything above
is identities composed: a glyph of bytes, a name or symbol of glyphs. What
a thing was seen with is then an edge to another identity, not a spelling
copied into a row as it is in `--seen` today.
- Names.range already has `Identity { source, name }`, `Edge` and
  `NameGraph` for declared names; the chain has none.
- Accepted by George on 2026-12-03, not built: it is one graph, holding both
  the composition (byte, glyph, name) and what was seen with what; and a
  spelling is an identity. Every `(` written is its own occurrence, and each
  points at the one identity that is the spelling `(`. Reserved is then the
  spellings the language holds.
- Named by George on 2026-12-03: this part is the graph index.

Built on 2026-12-03, the graph index's first form (GraphIndex.range,
`--index`): each spelling held once, and each token an occurrence that
points at the spelling it spells and at the opener's occurrence it is
inside; it is composed of its source's bytes from its offset, and stands
after the occurrence one back in its source. Over 191 sources: 2,345
spellings for 74,871 occurrences, under a second; 761 spellings are written
once; the most written are `:` 8,612, `(` and `)` 4,706, `.` 3,507, `let`
2,099. Every occurrence's spelling was found at its place in its source.
- The shape was mine, shown to George, who answered only its name: edges are
  fields of the occurrence, not rows, and there is no glyph between a byte
  and an occurrence. Not confirmed.
- A spelling is found by reading every spelling held; fast enough here.
- Not yet: a byte or a space as a thing in the index (a gap between two
  occurrences' bytes is all that says a space); the tokens inside a string's
  `\( )`; the checks and `shapeOf` asking the index instead of the tokens;
  joining Names.range's `NameGraph`.

Built on 2026-12-03 on George's word: Reserved is a set of spellings in the
graph index. `holdReserved` is the one place the reserved names are written;
they are the index's first spellings, each with whether it leads a name
(`let n`) or stands on its own (`true`). Seen.range and the name check ask
the index; their own lists are gone. Over the 191 sources: `let` 2,105,
`return` 1,936, `state` 645, `in` 265, `false` 212, `true` 189, `for` 179,
`macro` 82, `derived` 78, `continue` 55, `binding` 38, `extension` 34,
`break` 19, `import` 6.
- Names.range's `keyword` asks the index since 2026-12-03, and keeps two
  words beside it that the index does not hold: `switch` and `_`. Whether
  they are reserved is open: C's parser no longer reads `switch` as a word,
  and `_` stands where a name does.
- Still their own lists: Roles.range's spelled tests (`let`, `state`,
  `derived`, `true`, `false`, `case`), which ask what one word is, and C's
  parser.
- Reserved symbols are held too, since the same day: the 30 the lexer reads
  (`{ } ( ) [ ] , ; : . @ # $ ? -> ..< = != < > <= >= + - * / % & | !`),
  after the names. Over the sources no symbol is written that is not held;
  `[` and `]` are held and never written.
- The lexer reads its symbols from the index since 2026-12-03: its own
  list is gone, and a symbol is one because the index holds it
  (`symbolWidth` gives the longest held symbol written at a place). Over
  188 sources the tokens, names, seen records and index are the same as
  before, at the same speed.
- Left in the lexer: `==`, `&&` and `||`, which it reads whole to refuse
  them. They are no spellings of the language, so the index does not hold
  them.
- C parses a macro's text by calling the lexer with nothing (`lexText`), so
  the reserved spellings are held anew for each text; reading a project
  holds them once more. One index for a whole compilation needs C to hand
  it back, or Range to hold a thing outside a function.
- Decided by George on 2026-12-03 and built: a comment over lines is
  `///` … `///`, beside `//` to its line's end. (`*// //*`, `**`, a lone
  `*` and a lone `/` were weighed first; a lone `*` or `/` cannot be told
  from the operator, and Range's own sources start five lines with `/ {`.)
  The first `///` after one closes it, so comments do not nest; one left
  open refuses the source at the `///` that opens it. Neither opens inside
  a string. No source wrote `///` before.
- `//` and `///` are reserved spellings of the index, after the symbols, and
  the lexer asks the index what opens a comment (`commentWidth`) and
  whether it closes with itself (`commentCloses`: the longest one does). C's
  seed lexer reads both too, with its own spelling of them.
- Not in the index: what a comment holds. A comment is no token, so it is
  no occurrence, and `//` and `///` are listed with no uses.
- Open: inside a string's `\( )` the closing `)` is found before comments
  are read, so a `)` in a comment there closes the interpolation.
- Not checked: whether the website's and the editor's colouring show a
  `///` comment as one.
- `leads` is a second fact on a reserved spelling; whether that belongs in
  Reserved or is a question for Resolution is open.

Said by George on 2026-12-04: the lexer and the parser merge inside the
processor: one set of understandings of what was written, each under its
own rules. So the parser is not ported as a parser; what it knows becomes
questions the processor asks. What is still C, by lines: parser 2,836,
resolution 1,634, macros and shapes 702, evaluator 1,719, typing 6,517,
codegen 5,814, gpu 745, nodes 337, steps and the token store 853. The Range
half is about 3,900.
- My proposed order, not confirmed past its first step: the outline; then
  the lines of a block (members, statements), then values; then name
  resolution (Names.range's `NameGraph` is joined to nothing); the
  evaluator, typing and codegen last, once the graph is Range's.
- Open, George's: whether the graph moves into Range (C's stages reading
  it through calls for a while) or Range builds C's nodes to the end. Range
  hands C one number or text a call today.
- The seed: C must compile the Range half from nothing, so C keeps its copy
  of what is ported (as lexer.c does) until a built compiler seeds the next.

Built on 2026-12-04, the first of those questions: the outline
(Outline.range), `--outline`, from tokens and the index's reserved
spellings. It decides nothing: C's parser still reads the source.
- Its first form said C's six words (construct, enum, function, macro,
  extension, main). George, the same day: underneath that is still
  classifying; a construct is one thing, said line by line by what it
  holds. Members, how they branch into pieces of logic, and cases as
  discrete states of being, "just names for now".
- Rebuilt so: one form declares, a head and a block. The head is a name,
  `macro` and a name, `extension` and a name, or nothing (the program's
  block). Each line the block holds is a `member` (let, state, derived,
  binding), a `name` (`north`, `present: Wrapped`, `north: "N"`), `logic`
  (a line that runs), a nested `construct` (with its own lines), `reads`
  (import) or a `splice` (`#…`). No line says function or enum: a head has
  two facts read off its lines, `runs` (it holds logic, an operator names
  it, or C or a library implements it) and `names` (it holds a name line).
- Measured: C's words, read off the two facts (no name: main; runs:
  function; only names: enum), are the top of C's `--tree` in all 188 Range
  sources (953 declarations) and all 604 test sources C parses (1,851).
  Lines held in the Range sources: 3,171 logic, 2,346 members, 295 nested
  constructs, 206 names, 29 splices, 3 reads.
- Three constructs both run and list names. C calls them functions; the
  outline says both.
- Open, George's: is `macro` a construct led by a word (its head alone has
  parameters in `( )`), and is the block with no name a construct with no
  name or its own thing. The outline prints the first as `macro`, the
  second as `construct` with no name.
- `true` and `false` are reserved in the index, and they are the names Bool
  lists (`Bool { false, true }`). The outline leaves them out of the words
  no name line starts with. Whether they are reserved at all is open.
- Where C parses a value to see whether it ends at a `,` (`north: "N",`
  against `x: 1`), the outline walks to the value's end by its pairs and
  lines. It agreed everywhere measured; it is not the same reading.
- Not measured: what the outline says of the test sources C refuses.
- Not yet: nodes; generics kept; a head checked (`macro` with no `( )`).
- The walk of a block's lines is C's rule as C wrote it (`start`, `angles`,
  `closed`); a line's shape is not yet asked of Seen.range's record.

Measured on 2026-12-04: every line of every block against C's tree, not
only a source's top (`Testing/Tools/measure-outline <compiler> <sources>`).
- First run: 166 of the 188 Range sources agreed on every line. Three
  readings of the outline's were wrong and are fixed:
  - a line that begins with an operator goes on with the line above
    (`return a = "+"` then `| a = "-"` is one line, not two);
  - only `#graph { … }` is a splice. `#target.type != Int -> diagnostic(…)`
    reads the target and runs: logic;
  - in a block that runs, a bare `name { }` is a condition whose block runs
    again while it holds (`going { … }`, `true { … }`), and `name: { … }`
    gives a value (`total: { d = .north -> 1;  10 }`). Both are logic and
    neither declares. This is C's rule: "a block that runs declares nothing
    so"; only `add<T> { … }` declares inside one.
- Now: all 188 Range sources (953 declarations) and all 605 collected test
  sources C parses (1,864) agree on every line. Lines the same in the Range
  sources: 3,096 logic, 2,360 members, 289 nested constructs, 203 names, 24
  splices.
- The third fix is not from tokens alone in order: whether a block runs is
  known once its lines are read, so those two lines are said last. A block
  whose only line is `name { }` is read as holding a construct, where C
  asks its own question (`constructRuns`); no source measured has one.
- Three places C and the outline say different things, counted apart by the
  measure and not settled:
  - `return Int` in a construct C or a library implements (`@extern
    compilerBegin { return Int }`) states what it gives. C keeps it as the
    result's type; the outline says `logic`, a line that never runs. 59 in
    the Range sources. What word such a line has is open, George's.
  - `import` inside a construct (`@project Notes { import View }`): the
    outline says `reads` as a line; C keeps it apart from the lines. 3.
  - C writes a `value` construct for a declaration whose names carry values
    (`north: "N"`); no line says it, so the outline has none. 2.
- C's `--tree` writes a name as it is, so a string holding a line break
  breaks its line; the measure skips what follows. `--tree` has no places
  either, so the measure compares order and words, not positions.
- The measure reads `construct names` as a construct with no name that
  lists names, or one named `names`: the outline's line does not tell them
  apart, and C's name is asked.
- To collect the sources the checks write: `RANGE_COLLECT_SOURCES=<absolute
  folder> Testing/Tools/check-compiler-native` (and the other checks). The
  build then leaves a compiler that copies every source it is given into
  the folder; give the folder to the measure.

Built on 2026-12-18 (Means.range): *means*, what each name names. George:
"teach the processor to identify range objects right", and then "what they do
is an order of execution".

    construct Box { let width: Int;  function grow { width: width + 1 } }
    both `width` in grow mean the `let` that holds the name width

- Every source's tree is added to one graph of things (`Meanings`), and a
  name is looked for in what holds it, outward; then among every source's
  lines; then in what its source imports. After `.` it is looked for in the
  declaration the left side means: `Light.red`. Which names a thing gives is
  asked of its token and facts; no kind is stored.
- It replaces Names.range's `NameGraph`, which was built from tokens and
  joined to nothing (`--names` is gone). Roles.range and Project.range still
  read Names.range's index; they should ask this graph.
- Labels, built the same day. George: "labels need to be referenced truly by
  co-occurrence". `by` in `box.grow(by: 2)` means the line of grow it fills,
  found from what it is written with: the call, what the call runs, what that
  holds. Functions of one name are told apart by the labels beside the name,
  and macros of one name by those and by what they are applied to.
- Measured (`Testing/Tools/measure-means`) against C (`--resolved`) over the
  733 programs the checks compile: about 495,000 names and labels mean the
  same, and none differs. A name counts once for each line it is on.
  check-compiler-parser requires it of View and of the compiler's sources.
- Put aside by it, and listed as such: `waits`, a name after a value,
  `box.width`, and the labels of a call to one, which need the value's type
  (*typed by*, the next fact); `given`, a name a macro makes of what its
  application writes, `@list(names: width, height)`; `quoted`, names in a
  #graph block.
- It decides nothing yet: C still resolves every name.

Built on 2026-12-18 (Steps.range, Run.range): running a program from that
graph, in Range. George: "there needs to be a process that runs the range
that's range", and "orchestrate the execution in space - that occupies
nothingness, steps".

    let a: x + y        at 1  a = x + y
    let b: z * w        at 1  b = z * w
    let c: a + b        at 2  c = a + b

- A function's order is worked out once, as steps: each needs places that
  hold something and fills one that does not. A run of a function has its own
  stretch of places, a call takes the empty ones past it, and leaving gives
  them back. The layout is for the lines a call gives.
- `--now` runs a program by moving through the steps: its output and status,
  without compiling it. `--steps` lists them with the moment each can happen,
  one past the last thing it needs. `--record` writes down the run: what each
  name comes to hold, each call, what it gives, inside the call it is in.
  (`--run` stays refused: it was a retired interpreter's word.)
- Moments are only said. The runner goes one step at a time, and a call, a
  print, a branch and a loop's turn wait for all before them, since what a
  function changes is not worked out. A step that can stop the program, as
  `x / 0` can, is not held back by a print: to settle before two steps of one
  moment ever run at once.
- It asks no types: a value says what it is made of, so `box.grow(by: 2)` is
  looked for in what box is. It finds no mistakes either: it is for programs
  C's checks accept.
- What a method is called on is read before the values the call gives when the
  method only reads it, and after them when it changes it, as compiled. When
  only a call inside the method may change it, and the values did, the runner
  refuses.
- Runs: integers of 64 bits, text, cases, constructs and what their functions
  change, lists (append, read, write, count, isEmpty), blocks given as a
  value, case tests, loops, recursion, print.
- What it does not run it names, and stops with status 70: floats, other
  widths, optionals, bindings (`$count`), closures, generics' own values, a
  type's own `=`, functions a macro gives, a function reading a name of the
  function around it, every C function but print.
- Measured (`Testing/Tools/measure-run`) against the compiled programs: none
  that runs to its end both ways gives something else. Of the 90 programs in
  Testing/Compiler/Native it runs 23 whole and refuses 60; six need other
  sources and one stops on a trap on purpose.
- Gap: an overflow or a position outside a list stops the runner itself, with
  Run.range's line in the message in place of the program's.
- About 2.5 million calls a second (`fib`), ten times the runner that looked
  the order up at every step. Compiled code is still hundreds of times faster.
- Proposed next, in this order: functions a macro gives (most of Array is
  Range inside @collection), closures, optionals, bindings. Then it can run
  macros in place of C's evaluator (evaluator.c), which is the point of it.
- Proposed, from George's talk with Codex: going back to an earlier moment of
  a record, and writing steps as ARM64. A step already says what it reads and
  writes, as an instruction does; nothing of either is built.
- Found while writing it: a function calling itself inside a block given as a
  value, `let owner: { n < 0 -> -1;  means(thing: n) }`, is refused as giving
  no value ("'means' returns no value"), though it returns one. C's.
- Found while measuring: whether a macro may call `first(where:)` depends on
  where the file is. Sources are read in order of their paths, and one sorted
  before the language's own is refused ("'where' of 'filter' applies @narrows,
  which has not run"). C's.

Built on 2026-12-17 (Outline.range): the whole tree a source is written as,
values included. It is things and what each holds, the direction settled on
2026-12-04 (below), and it replaces the outline's words (`member`, `logic`,
`name`, `splice`, …) and the spans of 2026-12-16.

    total: total + at * 2         line : place total
                                         value + left total
                                                 right * left at
                                                         right 2

- A thing is at one token, the one that joins what it holds, and is held by
  a fact (`left`, `condition`, `takes`, …; the list is at the top of
  Outline.range). No word says what a thing is. A label binds as a line
  does: `by: 2` in a call and `total: 2` on a line are both a `:` with a
  place and a value. A macro applied with `( )` is a call of `@name`.
- It covers C's parser whole: heads with their `< >`, a macro's target,
  lines, values by precedence, closures, blocks given as values, `#graph`
  blocks, types, and the values inside a string's `\( )`.
- Measured (`Testing/Tools/measure-outline`, rewritten): the two trees are
  compared thing by thing, in order. The same in 203 of 203 Range sources
  and 619 of 619 collected test sources C parses: 139,066 things. What is put
  aside is listed at the measure's top; positions are the main one, since
  `--tree` has none.
- check-compiler-parser now requires it: Range's tree must be C's for every
  source in Language and View, so a change to one parser alone fails.
- About 6,500 sources broken at random were read without a hang or a trap.
- It decides nothing: C's parser still reads every source.
- Left, before C's parser is used by the seed alone:
  - C's nodes built from this tree, with the positions messages point at;
  - C's refusals: the parser refuses what a source may not say in about
    eighty places, and the tree says only `unread`;
  - what a line inside `\( )` is at: its column counts from the start of the
    interpolation, as C's does.

Handing the port on (George, 2026-12-04, to continue from a cloud session).
What is not in the repository's sources and is needed to go on:
- Build: `Language/Compiler/Tools/build-range-compiler <output>`. A seed
  (the C alone, `-DRANGE_SEED`) compiles Language/Compiler/Range into an
  object, and the C is linked with it.
- The compiler writes ARM64 Mach-O and nothing else, and the Range half is
  linked as a Mach-O object: it builds and runs on an Apple Silicon Mac
  only. A Linux session can read and write the sources and cannot build
  the compiler or run a check. Not verified on Linux; this is from how the
  build links.
- Checks, from the repository's root: `Testing/Tools/check-compiler-parser`,
  `-diagnostics`, `-graph`, `-literal`, `-validation`, `-macho`, `-native`
  and `check-range-editor-navigation`. Native takes minutes and ends
  `programs=176 rejections=460`. The parser's ends `pairs=pass
  separators=pass names=pass seen=pass index=pass outline=pass`. Each
  leaves `a.out` at the root: delete it.
- What the compiler lists, each from tokens and deciding nothing: `--lexed`,
  `--seen`, `--index`, `--outline`, `--means`, `--steps`; C's parse is `--tree`, and
  what C resolves each name to is `--resolved`.
- Where the Range half is: Language/Compiler/Range. Driver.range
  (`compileArguments`) runs, per source: lex, then the checks that refuse
  (Pairs, Separators, Adjacent), then C's parser. GraphIndex.range holds
  the reserved names and symbols, the one place they are written.
  Outline.range is the newest piece.
- How a piece is ported: write it in Range beside C, list what it says with
  a flag, measure it against C over every source (the 188 Range sources
  and the checks' own), fix until they agree, and only then let it decide.
  C keeps its copy while the seed needs it.
- Branches: the work is on `development`; `production` is what the website
  is released from. The Website folder and the View folder are other
  work: not touched from the port.
- Open and George's, each written where it came up above: the word for a
  result line; how a slot states a default; whether `true`, `false`,
  `switch` and `_` are reserved; whether the block with no name is a
  construct; whether the graph moves into Range.

Settled by George on 2026-12-04, not built: the graph is things and their
facts, and nothing else. First the things written are collected (the graph
index, as it stands); then they are dissected by their facts alone. A fact
is a relationship from one thing to another, and its end can hold a thing
with facts of its own. So it is a graph by nature and a tree along one
fact: *holds*.

    Box { let width: Int; grow { width: width + 1 } }

    Box  holds  let width : Int
                grow
    grow holds  width : width + 1      (both `width` mean the one above)

- Down is *holds*: a tree, since a thing written is inside one line, in one
  block. Along is *after*: the order on a line and of lines. Across are
  *spells*, *means*, *typed by*: any thing to any thing, loops allowed
  (`Node { let next: Node? }`).
- No word is stored for what a thing is. `member`, `name`, `logic`,
  `construct`, `splice`, `reads`, `runs` and `names`, which the outline
  writes today, are six words and two facts put where function and enum
  were: George, "one of the main things with unifying the construct,
  function and enum was that we would get no extra things to track". Each
  becomes a question asked of the facts: a member is a line `let` leads; a
  construct runs when it holds a line that runs.
- George's taxi analogy for it: the halo of lights through a wet window can
  be drawn as it looks, shape on shape, layered for realism; or the
  droplets can be modelled, and what is seen is an after-effect. The graph
  is the second: kinds are after-effects of things and their facts.
- Done on 2026-12-17 in another form: the outline lost its words, and its
  things hold each other by facts (above). Not joined to the index yet.
- Proposed, mine: the outline loses its words and keeps *holds*, as one more
  edge on an occurrence beside `inside` (the occurrence that starts its
  line). The measure asks the questions where it read the words. Then
  *means* joins the index (Names.range's `NameGraph` is apart today).
- Not dissolved: `let`, `state`, `derived` and `binding` differ, and they
  are written, so they are things. Whether a block runs is a fact of the
  block, asked of its lines.
- Open: things that are never written (`Array<Int>` as a specialization, a
  declaration a macro writes) have no occurrence; proposed as things
  related to what they were made from. Which facts are stored and which are
  asked each time (*means* and *typed by* are what resolution and typing
  compute).
- C's graph is the other way: a kind on every node and fixed slots. The
  evaluator, typing and codegen read it, so they stay on it until the
  facts they need are in the index.

Decided by George on 2026-12-04 and built: no declaration's head takes
`( )`. A macro has no parameter list, as a function has none; its open
slots are lines of its block, and `< >` is all a head takes:
`macro list: Construct { let count: String;  let of: @nominal; … }`,
`macro gpu: Function`. Uses keep `( )`: `@list(count: "n")`. So a name
seen with `{` declares and a name seen with `(` uses, with no exception.
- In a macro's own block a slot is a `let` typed by a type's name
  (capitalised) or a macro type (`@nominal`), with no value. Every other
  `let` there is a local, as before: `let chosen: #target.members`,
  `let size: count`. A function's slot rule is wider (a lowercase name or a
  member path may be a type, and resolution tells); a macro's is not.
- A macro C implements states its slots alone:
  `macro metal: Function { let name: String }`.
- `macro name(…)` is refused: "a macro has no parameter list: its open slots
  are lines of its block".
- Gone with the list: a slot's default (`symbol: String("")`), which no
  macro of the language used, and the three refusals about a parameter's
  form. How a slot states a default, for a macro or a function, is open.
- Rewritten: 72 empty `()` and 12 lists in Language and Testing, the tests'
  own sources, the C test programs. Ten of native's expected places moved
  by a line or two columns.
- The repo's RangeView folder has three macros; George allowed their heads
  rewritten on 2026-12-04 (`macro space: Construct { let dimensions: String
  … }`, `macro scene`, `macro view`), and nothing else there was touched.
  All eight checks pass: native 176 programs, 460 rejections (four fewer:
  the refusals about a parameter's form are gone, one for `macro name(…)`
  is new).
- Still writing `macro name()`: the website's samples (about 20 files, the
  other session's) and the separate RangeView repo.

Decided by George on 2026-12-13 and built: `construct`, `enum`, `case` and
`function` are written again, and a function still has no parameter list.
This reverses the unification of 2026-11-29 and 2026-12-01 ("function is
construct", "No `construct` keyword"), it does not refine it: what a
declaration is, is again said by its first word, and no longer read from
its name's capital or from what its block holds.

```range
construct Box<T> {
    let width: T
    state depth: 0
    function grow { let by: Int;  depth: depth + by }
    function + { let other: Box<T>;  return other }
}
enum Direction { case north: "N", east: "E"
    function turned { return Direction.east } }
enum Shape { case circle, square: Int }
@extern function compilerBegin { return Int }
macro twice: Construct { let count: Int }
@main { return 0 }
```

- Kept from the unification: a function's slots are lines of its block, no
  head takes `( )`, a call has `()`, `macro` and `extension` as they were,
  and the program block (`@main { … }`) has no word.
- `case` leads an enum's names; a `,` after a name goes on with the next
  name, also on the next line, so one `case` may lead several.
- A name with a block and no word is refused: "a declaration is led by its
  word, as in construct Point { }, enum Direction { } or function add { }".
  In a block that runs `name { … }` is still a loop, and only `function`
  may be declared there. A construct holding a line that runs is refused.
- The four words are reserved, so nothing can be named `function`, `case`,
  `construct` or `enum`.
- The graph still stores no word for what a thing is (the decision of
  2026-12-04 stands): the word is a written thing, held like `let`.
- Removed from C's parser: the look-ahead that guessed (`constructRuns`,
  `holdsCases`, `nameLine`, `typeAlone`). In the Range half, Outline.range
  went from about 580 lines to 367, and Names.range and Roles.range ask the
  word before a name in place of walking its block.
- The outline and C's tree agree on every line of the 193 Range sources
  (`Testing/Tools/measure-outline`).
- Notes above this one that describe a bare `Name { }` declaration, enums
  as bare names, or a block that "runs" deciding its kind are history.
- Open: what word, if any, leads the program block; what a line with no
  word in a function is called (`depth: depth + by`); whether a result
  line (`return Int` in a reference) wants a word of its own; how a slot
  states a default.
- Still in the old form: the website's samples and posts (the other
  session's).
- RangeView's home is the folder in this repository (George, 2026-12-13),
  so it was rewritten with the rest: 122 words, the two strings that build
  code (`function provided`, `function filledBody`), and two closures whose
  parameter was named `function`, now `declared`. The separate repo at
  `~/Documents/RangeView` is stale and holds the old forms; whether it is
  deleted is George's to say.
- The folder is named `View`, no longer `RangeView` (George, 2026-12-13):
  `View/View.range`, and the driver compiles `Language/../View` into every
  program. Notes dated before that day call it RangeView. The website
  still says RangeView.
- All eight checks pass: native 176 programs, 458 rejections (two fewer:
  the tests that `enum` and `construct` are refused as words are gone).
- A message that named a function a construct was corrected ("the returns
  of a function give one type"); others were not searched for one by one.

Raised by George on 2026-12-03, to discuss: the graph index also holds all
the names, and Range should be able to say `Array<Something.names>`.
- Today the index holds every name as a spelling, but a spelling does not
  say it is a name (not a number, a string or a symbol), and the declared
  names live apart in Names.range's `NameGraph`.
- Accepted by George on 2026-12-03, not built: both readings, and they are
  one. The type's values are the list: `Something.names` is every value the
  type of Something's names has.
- What exists: at macro time `#target.cases` and `#target.members` list a
  declaration's names. In ordinary code nothing does.
- Implemented on 2026-12-03 for a declaration of names whose names carry
  no value: `Direction.names` is an `Array<Direction>` of every name in
  written order, also for `Bool.names`, across files, and inside macros. A
  case called `names` is that case. Refused: `Light.names lists a
  declaration's names, and 'on' carries a value` (so `Int?.names` too).
- How: the list is known before run. Typing gives it `Array<T>`, the
  evaluator builds it as it builds `#target.cases` (construct, then Array's
  `@insertion` function per name), and codegen writes it from its image, as
  a literal is.
- C shortcuts: C names `Array` for `.names` independently of `@literal`; a
  member access that resolves to an enum declaration is the mark of a names
  list. With `--as-written` it is still written from its image, not built
  by running `append`: that waits on `state` in a block given as a value,
  which the parser refuses today.
- Not handled: `T.names` through a type parameter; a macro union (`@fruit`);
  a generic declaration of names was not tested.
- Open: for a declaration with members (`Box { let width }`), whether
  `Box.names` exists and what one of them is (today: "'Box' names a type,
  not a value"); whether Something can be the graph index (every name
  written); whether Reserved is then declared as names (`let` and `return`
  cannot be a declaration's names today, and a symbol is not a name).

Proposed, not yet accepted:
- The fields, with `Parameter` as a `let` member, `Enum` as a construct of
  names, `EnumCase` as one of them, and `Block` gone (braces without a name
  are the outcome of a condition or the value of a member):

      Construct {
          let name: String
          let members: Array<@member>
          let conditions: Array<Condition>
          let returns: Array<Return>
          let constructs: Array<Construct>
          let generics: Array<@generic>
          let macros: Array<Macro>
      }

- The name check in steps: run it on every compile as warnings and require
  its "names nothing" list to agree with C's `undeclared` errors over every
  test source; then usage that needs no type (a name applied that is no
  function or type, a value used as a shape); then labels and their count;
  then errors, and C's check in resolution.c is deleted.
- The parser left to port is expressions only: the value after `:`, the
  condition before `->`, the outcome, the value after `return`.

Open:
- Order. Lines of a construct that runs are ordered; separate arrays lose
  it. One ordered list with members, conditions and returns as views?
- A line that only does something, `image.put8(value: 0)`: an outcome with
  no condition, or a kind of its own.
- `Function.receiver` (the owner is known from where a construct sits) and
  `Function.output`, the written result type of a `@builtin` or `@extern`.
- How the processor tells a loop, a condition and a block, from a condition
  with a braced outcome.
- Names a macro emits are not in the source: run the processor over the
  emitted text. `a.b` and overloads need types and stay marked.
- Only Equatable.range and Project.range read `#target.functions` today.

### The compiler's Mach-O writer in Range
Built 2026-12-01: Language/Compiler/Range/MachO.range lays out and writes
the executable (header, load commands, `__text`, GOT, chained fixups, the
ad-hoc code signature) and the relocatable object (segment, relocations,
symbol and string tables); Sha256.range hashes the signature's pages. C
still generates the machine code (codegen.c); when it is done, C calls
Range's `writeExecutable(entry:)` or `writeObject()`, and Range reads the
machine back one piece per call (`machineByte`, `machineSymbol`, … in
native.c), since arrays do not cross. Range writes the file itself, one
`fputc` per byte. Testing/Tools/check-compiler-macho compiles every native
test, the window example and the compiler's Range half with the seed (the C
writer) and with the compiler (the Range writer): the files are byte for
byte the same.
Gaps:
- The C writer stays in the seed (`RANGE_SEED`), as the C scanner does.
- No bitwise operations: Word in Sha256.range combines 32-bit words a bit
  at a time with `/` and `%`, so signing takes about 0.2 s for a 33 KB
  program, where C took nothing measurable. Waits on bitwise and wrapping
  integer functions (low-level as library); the packing of instruction and
  relocation fields uses `*` and `+`, which is exact because the fields do
  not overlap.
- No hexadecimal literals: Mach-O constants are written in decimal with
  their hexadecimal in a comment.
- More than 8 parameters is not implemented, so a segment's file range is
  an `Extent`.
- Range cannot read `errno`, so it reports which step failed (1 or 2) and
  C writes the message from `errno`; it checks that the old file exists with
  `access` before removing it.

### A condition followed by braces
George, 2026-12-01: a name followed by braces declares that thing; a
condition followed by braces declares how that condition behaves: the block
runs again while it holds. `->` is the once-branch. Built the same day:
`while` is gone, an ordinary name, and `i < count { i: i + 1 }` is a loop.
- A block after a value on its line, at the start of a statement, is the
  loop's block. A closure passed to a call names its parameters (`{ x in
  … }`), so a block without them is never a closure, and a condition may end
  in a call with a trailing closure: `!xs.contains { x in x > 40 } { … }`.
- The condition is Bool, or it is refused naming both readings: "a value
  followed by a block runs the block while the value holds, so it is Bool;
  found Int… A closure passed to a call names its parameters first".
- A warning: a loop whose block changes nothing its condition reads and
  that nothing leaves (no `break`, no `return`) never ends. Any call in the
  block counts as a change, so it stays quiet when unsure
  (`bodyWritesCondition` in typing.c).
- Inside a block that runs, `name { … }` is a loop on `name`, as `going {
  … }` is; a block declared there needs generics to be one (`name<T> { … }`),
  and none was written anywhere.
Conflicts left:
- A function whose top lines are all declarations (`let`, `state`) and a
  loop on a bare name is read as a construct with a method: `f { state i:
  0;  running { … } }`. Any statement among its top lines, a branch or a
  call, makes it run.
- A parenthesized condition at the start of a line continues the line
  before as a call: `state i: 0` then `(ready) { … }` is `0(ready)`.
- The loop node is placed at its condition, not at a keyword, so a message
  about the loop itself points there.
Open, George to decide:
- One shape for both: a block runs again only when its body changes
  something its condition reads, as a rule does. It would remove `->` and
  the forever form. It costs seeing at a glance that code repeats, and it
  needs the effects of @extern calls to be known, since such a call may
  change what the condition reads. `bodyWritesCondition` is the one place
  that question is asked.
- "Give this back as long as it exists" (George, 2026-12-01), not built:
  a source has `next()` returning an optional, and `let i: numbers.next()
  { … }` runs the block while the value is present, with `i` bound to it.
  It is the same rule as a condition with a block, where existence is the
  condition; the long form would be `numbers.next() = .present(let i) { … }`,
  which today is refused, since a case test binds only for a branch. It
  would cover counting (an interval as a source), lists, and the lexer's
  tokens, and could make `for x in xs` unnecessary.
- A case test on a collection (George, 2026-12-01), not built:
  `things = .present(let thing) { … }` on an Array runs the block once per
  element that matches, in order, with `thing` bound to it, and
  `fruits = .ripe(let fruit) { … }` filters for free. It is "Blocks as
  rules" applied to collections: a name is rows, and a condition keeps the
  rows it holds for. Costs: `=` on an Array is whole-array equality today,
  so a pattern on a collection would read as "each element that is", a
  meaning chosen by type; and it goes through the elements once, where a
  condition with a block repeats while it holds, though both are written
  as a condition followed by braces.

### Declarations of names
George, 2026-12-01: an enum is a name that just contains other names and
the values associated with them. `enum` and `case` are gone, and the member
kinds are again let, state, derived and binding. Built the same day:
- `Direction { north, east, south, west }`: names, comma-separated or one
  per line, beside functions and nested declarations. A name carries a slot
  of a type, `present: Wrapped`, slots in a block, `circle: { let radius:
  Float }`, or a fixed value, `north: "N"`. Everything after parsing reads
  them as it read cases, so programs, messages and executables are the same.
- A fixed value is read by the function each such declaration gets,
  `direction.value()`: `value { Direction = .north -> return "N";  … }`,
  so its returns give one type (two types are refused as returns of two
  types), and equality and branches still go by the name. Every name has a
  fixed value, or none does. A literal enum (`@boolean Bool { false; true
  }`) still reads its words as names; a fixed value does not make "N" read
  as `.north`.
- `enum` and `case` are ordinary words; written before a declaration or a
  name they are refused, pointing at the form.
- `Never {}` is written as a declaration that holds nothing, which alone is
  one value, as `Void {}` is. It has none because it is the type the
  builtin `diagnostic` returns: resolution makes that declaration the one
  with no names (`settleNoValues`). C names `diagnostic`, as it already did,
  and never `Never`.
- For macros nothing changed: a declaration of names is still an `Enum` to
  a macro's target, with `.cases`; Grammar Enum.range and EnumCase.range
  stay. Renaming them, and merging Enum into Construct, is open.
Rules the parser uses, and their edges:
- A block that does not run holds names when a line is a name alone, a list
  of names, or a name followed by ':'.
- Whether a declaration's block runs is decided by its top lines. A name
  alone, a list, or a name carrying a block of slots is a name; `name: X`
  is a name when X is a type, and a type is named with a capital, so
  `present: Wrapped` carries a slot while `a: b` is an assignment and makes
  the block run. That capital is a new rule; the alternative was to decide
  by resolution, after parsing.
- A fixed value alone on its line, `north: "N"`, reads as an assignment, so
  fixed values are written as a list, `north: "N", east: "E"`.
- A function whose top lines are only declarations and a name alone, `f {
  let x: 1;  x }`, now reads as a declaration of names; none was written.
Not built, George to decide:
- `let` and `state` beside names, shared by every one: the layout would be
  the tag, then the shared members, then the slots, in codegen, the
  evaluator, equality and copies. Questions: how a name with shared members
  is made (`Shape.circle(radius: 2, color: .red)`, or the shared members
  first); whether they take defaults, so `.north` alone still builds one;
  how a branch reads them (`shape.color` on any name); whether the
  @optional declaration, Bool and literal enums may have them; and what a
  macro sees (`.members` beside `.cases`).
- How a fixed value is read: `value()` is a function today; `direction.value`
  as a member, or the name converting where its value's type is expected,
  are the other readings.
- Compiler messages still say "enum" and "case" ("an enum is not
  constructed", "matches an enum case").
- The website's posts and source snapshots keep the old forms.

### Shared literals
George, 2026-12-01: a literal is shared by default. Built the same day:
- Any number of constructs may apply a literal macro (`@integer`,
  `@string`, …), and literal rules may overlap. Where a type is expected,
  the literal is that type, when that type applies a literal macro whose
  rule matches it (`typeLiteral`, `sharedLiteralRule`). Where none is, it
  is the construct that applies `@default` (Int, Float, String, Bool), or
  the only one the language declares.
- `Byte` (Language/Types) is an unsigned 8-bit `@integer` that also applies
  `@character`, whose rule matches a one-byte string literal: `"("`, `"\n"`.
  Where a Byte is expected, `"("` is its byte, the integer literal that runs
  in its place; elsewhere it is a String. `text.byte(at:)` gives a Byte.
- A program's own type may apply `@string` and take string literals where
  it is expected (SharedLiterals.range, `Tagged`).
- Refused: two constructs applying `@default` for one macro, or two
  overlapping rules whose constructs both do; several language constructs
  of one macro and none applying `@default`; a value the chosen type's law
  rejects (`Byte(300)`); a string of more than one byte where a Byte is
  expected.
Gaps:
- `@default` counts on any construct, the program's own too, so a program
  cannot make its own type the default beside String; it is refused as two
  defaults. Whether a program may ever choose its own default is open.
- The language now declares `Byte`, so a program's own `Byte` is a
  duplicate (MacroArguments.range renamed its `Byte` to `Small`).
- An interpolated value may be any type that holds an integer, a float or
  text, not only Int, Float and String.
- A method of a type applying `@string` cannot read its `value` in native
  code ("native access to 'value' is not implemented").
- No `\r` escape, so a carriage return is written as 13.

### `#graph` lands in the target
George, 2026-11-29, decided; built 2026-12-01. What `#graph` holds lands in
the declaration the macro is applied to, a construct or an enum: values,
functions and nested types. `#graph { state count: 0 }` is what
`#graph { extension #target.name { state count: 0 } }` was; Boolean, Float,
Integer and String are written so. `extension Other { … }` inside `#graph`
still gives to another declaration, and the old wrapper still compiles.
Built the same day: macros written on a `#graph` block stand on each of
its lines, so `@builtin #graph { construct +: … }` marks every line; Boolean,
Float and Integer are written so. The parser reads them again for each line.
Changed with it: a type emitted by a macro on a construct is nested in
that construct (`Box.Label`), no longer beside it, so two targets no longer
clash on it.
Gaps:
- A macro applied to a function, a member or a block still lands its
  `#graph` in the program: nothing says what "into the target" means
  there. Applied to a parameter, `#graph` is refused as not implemented.
- A macro applying another to its target still needs the wrapper:
  Collection.range writes `@equatable extension #target.name { … }`. A
  macro on `#graph` goes to the lines, not to the target.
- Macros on an empty `#graph { }` reach nothing, and nothing says so.
- Tests and Collection.range still use the wrapper; whether it is refused
  once nothing needs it is not decided.

### Parameter macros
Parameter macros are also the way to auto-closures later (a parameter whose
argument is wrapped in a closure at the call). `#graph` in a macro applied to
a parameter is not implemented: where its code would land is not decided. A
closure literal's parameters, as in `{ n in … }`, take no macros.

### Parameter defaults
Functions have none, so macros have none, and overloads cover it for now.
Decide for both together.

### Macros written in run code
Nothing written in run code is a macro anymore. A macro that runs in place
and leaves code behind, as Swift's freestanding macros do, would need a
target kind for "a place in a block" and `#graph` that emits there.

### `@ignored`
A marker plus an ordinary function any macro can call to skip a member. The
scoped form `@ignored([@equatable, @database])` needs macros referenced as
values.

### `$` for bindings
Revisit the `$` spelling for passing a state to a binding
(`Stepper(quantity: $amount)`); George chose `$` for visibility at the call
site on 2026-10-29, to be revisited.

Implemented 2026-11-28 and, for functions, replaced on 2026-11-29 (see
"One block"): a function's binding is the line `binding count: Int`, as a
member's is. A macro's parameter is still `name: Type`, or `$name: Type`
for a binding. At a call `$` gives the state, `bump(count: $total)`.

George considered `$Int`, a mark on the type beside `Int?`, and chose the
name: a binding says who owns the place, which is a fact about the name,
and `$count: Int?` needs no rule for combining marks. `$5` has no meaning.
He is against `binding quantity: Int` on members becoming `$` for now, so
the concept is spelled two ways by position until members are decided. He
also floated members without `let` (`width: Int`) and a sigil for `state`,
and doubted both.

Open:
- Members: `binding quantity: Int` or `$quantity: Int`, so that a binding
  has one spelling.
- Members without `let`: in a block `width: 4` is already an assignment, so
  a bare `name: value` cannot also declare once blocks and constructs are
  one thing.
- A sigil for `state`: `#` belongs to `#target` and `#graph`.

### Value generics without `let`
Decided by George on 2026-12-08, built on 2026-12-15: a value generic
drops the word: `Float<bits: 64>`, not `Float<let bits: 64>`. What stands
in angle brackets is a specialization, fixed before the program runs, not a
member that a value holds. The declaration then reads as a use does,
`Float<bits: 32>`.

```range
construct Float<bits: 64> {
construct Int<bits: 64, signed: true> {
construct Vector<dimensions: 2> {}
function times<n: Int> { let value: Int;  return value * n }
function clamp<T: @integer, n: 2> { let x: T;  return x }
```

- What tells a value generic from a type parameter is what follows the
  name. Nothing, or `=`, is a type parameter (`<Element>`, `<Element =
  Int>`). After `:`, a constraint is a type parameter's: it starts with `@`
  or `(`, or joins types with `|` (`<T: @integer>`, `<T: Int | Float>`). One
  value or one type's name alone is a value generic's: its default (`<bits:
  64>`), or its type, where each use writes the value (`<n: Int>`). Claude
  proposed this split; George has seen it and built constraints on it.
- It follows that a value generic's default cannot start with `(`, and that
  `<T: Int>` is a value generic named `T`.
- A word in `< >` is refused (`let`, `state`, `derived`, `binding`): "what
  stands in < > is fixed before the program runs and is no member: a value
  generic is its name and its value or type, as in <bits: 64> or <n: Int>".
- Rewritten: 71 places in Language and Testing, the tests' own sources and
  the C test programs.
- All eight checks pass: native 176 programs, 459 rejections (one new: a
  word in `< >`). The Range outline still agrees with C's tree.
- Open: in C and in the grammar a value generic is still a `Let`
  (`Language/Macros/Generic.range` says so, and a macro reading
  `#target.generics` gets Lets). What it is, now that it is not written as
  one, is not decided.
- Still writing `<let …>`: the website's samples.

### Constraints that name types
Asked for by George on 2026-12-15 and built the same day: a constraint
names declared types as well as macro types, mixed as you like and as many
as you like.

```range
function twice<T: Int | Float> { let a: T;  return a + a }
function tripled<T: @float | Int | String> { let a: T;  return a + a + a }
construct Holder<T: (@first & @second) | Int?> { let held: T }
```

- `|` admits a type either side admits. A type's name admits that one type:
  `Int` is the 64-bit one, and `Int<bits: 8>` is another.
- `&` joins macro types alone: `@a & @b` is a type that applies both. A type
  is one declaration, so `Int & Float` would admit nothing and is refused.
- The body is checked once, with what all the admitted types share: a
  member with the same name and type, a function with the same name and
  slots. A type's own name counts as T, so Int's `+` and Float's `+` agree.
- All eight checks pass: native 176 programs, 470 rejections.
- Left: a declared type's generic functions (`xs.map`) are not shared.
- Built the same day: a generic gives its own T to another when every type
  its constraint admits is one the other's admits. `outer<T: Int |
  Int<bits: 8>>` may call `inner<T: @integer>`, and `outer<T: Int | Float>`
  may not. The two are compared as written: `@integer` is never taken to be
  the list of types that apply it today, so `outer<T: @float | Int>` may
  not call `inner<T: Int | Float>`.
- A type named in a constraint holds no type parameter (`Array<A>`).

### Enum cases as a macro target
For example `@cyclic` on a case for custom equality (360° = 0°).

### Reflected types as specializations
`Parameter.type`, `Function.output` and `Function.receiver` are declarations,
generic arguments aside. A type written with generic arguments is a
specialization at macro time, so these fields differ from it. Making them
specializations would mean typing references under a context, and the shape
of a generic declaration would differ between its own run and its law runs.

### Range's colours described in Range
Implemented: `Editor/Highlighting/Colors.range` computes each role's colour
in OKLCH from a theme's background and a contrast target, and
`Scripts/build-colors` writes them to `colors.json` for Zed's dark and light
backgrounds, white pages and the website's panels. `compiler --roles`
(Language/Compiler/Range/Roles.range) says every token's role from the Range
lexer and the name index, with a declaration's depth; the language server
sends these as semantic tokens, so a file being edited keeps its colours.
Remaining gaps:
- Zed's theme is still made by the Ruby `generate-zed-theme.rb`, over
  `codability-palette.yaml`; the computed colours replace the palette's only
  when it is run with `--colors colors.json`. The proposal was for one Range
  file that `range run` turns into the theme directly.
- Colors.range declares its own `pow`, `cos`, `sin` and `round` externs and
  its own OKLCH-to-sRGB conversion, since it is built without Language/Core;
  Core now has OKLCH (`Language/Core/Color.range`), with 32-bit components.
- `--roles` reads a name's use by its spelling, not by what it resolves to:
  a capitalized name is a type, a name before `(` a function (`used` in
  Roles.range).
- `caseLine` in Roles.range colours the older spelling `case north, east`,
  which the language no longer has, because writings about Range still show
  it; drop it once they are updated.

### Shapes with constraints
George, 2026-12-01: paths whose empty spaces are controlled directly, such
as the two counters of the R icon having exactly equal area, or a given
perimeter. Proposal, not decided: a path's area, perimeter and bounds are
derived values of its anchors; a shape names some of its numbers as free
(a `let` the solver may move) and states targets as constraints
(`upper.area = lower.area`); at compile time, when everything is known,
Range solves for the free numbers (Newton or bisection over the derived
values) and reports a constraint it cannot meet as a diagnostic. The R
icon's counters were balanced by computing this by hand.

### Alignment lines in the environment
George, 2026-12-18: "we need environment for alignments like global line you
define and then .alignment(SomeAlignment) like icon alignment", "so the
numbers sit inside the icon line".

Built the same day, a first form (View/Alignment.range): an `AlignmentLine`
is an @environment value with a name, where it starts across and how wide it
is; `Aligning(line:content:)` provides one, and a stack stands on one by
name. Layout (`place`) starts such a stack at the line, counted back through
its stacks' transform, as wide as the line. With no such line provided the
stack stays where its own stack put it.

```range
let icons: AlignmentLine(name: "icon", x: 24.0, width: 28.0)
Aligning(line: icons, content: page)
Stack(line: "icon", alignment: .center) { Chevron(direction: .back) }
```

Frontier's file browser uses it: Back and a file's line numbers stand on
"icon", and code starts where the folder's name does.

Gaps, and what is not George's words:
- A line is found by its name, a String. George wrote a type
  (`SomeAlignment`); two values in the environment cannot be asked whether
  they are of one type, so a type per line cannot be matched yet.
- It is a slot of Stack, `line: "icon"`, not `.alignment(…)`; only a Stack
  stands on a line, so a Chevron or a text is wrapped in one.
- `Aligning` holds a Stack: a view that holds any @view is refused, "@many
  storage of @view values is not implemented when Aligning holds @view
  values".
- `x` is a number the provider computes, across from the left of what
  layout was given. No view defines a line by standing somewhere. Frontier
  lays each row of a file out on its own, so Scroll.range provides the line
  again, counted from the lens's left.
- One axis, across. The space has more.
- The stack still takes its room in its own stack; it is only moved.

### Stack named Space
George, 2026-12-18, a side thought, not decided: "maybe view implements
Space not Stack hmm just a rename". `Space` is taken in View today:
Space.range has `@space(dimensions: "xy")` and `Plane`, the space a scene
holds. Stack is written on about 220 lines of View, Progress, Examples and
Testing.

## Implementation

- Editing as a modifier on Text (2026-12-18, View/Text.range, View/UI/Editing/TextEditor.range).
  `Text(value: name).editable(editor: $editor, width:, …)` and
  `editor.press(key:, text: $name)` exist: the words are a plain String, the
  caret a TextEditor beside them. Left over:
  - The owner still declares the TextEditor: a view has no state that lasts
    while its body is built again. With that, `.editable` needs no `editor:`.
  - Compiler: a function in an `extension` with an input filled with `true`
    or an enum case (`let focused: true`, `let axis: ScrollAxis.y`) reports
    "C changed function … after reading it", though the program is written
    and runs. So `editable`, `press` and `insert` are declared inside Text
    and TextEditor, not in extensions.
  - Compiler: "calls with more than 8 arguments are not implemented", so
    Editable.view could not call `editable` and keeps a copy of its body.
  - Frontier still holds `Editable` states; none is moved to a String and a
    TextEditor yet. No `@viewModifier` macro exists.

### Before a launch
George, 2026-12-17: "i wanna launch range soon". Found that day by using a
packaged `range` as a newcomer would, with seventeen small programs.

Works: enums with values, branches, loops, generic functions, optionals,
closures (`filter`, `map`), recursion; the three Examples build; an unpacked
release runs from any folder with no developer tools.

Done on 2026-12-17:
- `Language/Compiler/Tools/package-range <folder>` makes
  `range-macos-arm64.tar.gz` (0.6 MB): `range` with Language and View, which
  it finds beside itself. It is built from the last commit and holds no path
  of the machine that built it.
- `range` runs on macOS 14 and later, as its programs do. It had asked for
  the macOS it was built on. Not tried on an older macOS.
- A syntax error is the only error said. It used to bring 13 more about the
  language's own files, since macros do not run after one. Names missing in
  other sources are no longer said beside it: the unread source may declare
  them.

- `[1, 2, 3]` is an array with values (George, 2026-12-17). Where a
  collection is expected it is that one, any type with one @insertion
  function; elsewhere an Array of what its values are, the first value with
  a type of its own deciding and a literal following. Each value is added
  with the @insertion function, so typing turns the list into calls and
  nothing new runs. `[]` is refused, since no value gives its type: an empty
  one is `Array<Int>()`. `@default` and a bracket `@literal` on Array select
  it when no collection is expected. Range checks bracket patterns with
  member captures or a single repeated capture; general glyph sequences and
  declaration syntax are still open. The C seed only reads single captures.
  Move element parsing, inference, capture binding and insertion-call
  construction out of C. A list computed while running grows as `append`
  does, without reserving room for the values it can count; nothing reads a
  position as `list[0]`.
- A call that gives nothing is refused wherever a value is needed, as it was
  after `return`: `one(n: print(message: "x"))` compiled before. Beside an
  operator, `1 + print(message: "x")`, it is still said badly.

Missing from the language, in the order a newcomer meets it:
- Reading: no file can be read and no line of input, without writing an
  `@extern` of one's own.
- A dictionary.
- A construct's generics from its values: `Pair(first: 1, second: "two")` is
  refused, "'Pair' requires generic A", where a function's are found.
- Stored closures: `construct Button { let pressed: () -> Void }`.
- `xs.read(at: 5)` past the end says "slot index is outside the @many
  storage"; it should name the position and the count.

Missing around it:
- The latest release on GitHub, v0.1.28 of 2026-05-20, is an older Range.
- The repository has no README, so its page on GitHub explains nothing.
  AGENTS.md says no duplicate READMEs; whether there is one is George's.
- A downloaded `range` is signed ad hoc and not notarized, so macOS blocks it
  when a browser downloaded it. That takes an Apple developer identity.
- `range --version` does not exist.

### Next
- `derived` and `binding` are built as values. What is left of the rules
  accepted for them:
  - A derived value performs no effects: built. Its expression calls no
    top-level `@builtin` or `@extern` construct, directly or through any
    construct written in Range it calls, per specialization; one whose
    result is `Never` (`diagnostic`) ends the program and is allowed. Left:
    - An `@extern` construct is taken as an effect whatever it does, and a
      method C implements on a type as none; neither can say otherwise.
    - `--trace-derived` shows only kept results being computed. That a
      result that is not kept is computed on each read (`Held.doubled`,
      `cart.twice()`'s `both`) is seen only from its values, not from a
      line per computation as `print` in `slow` showed before.
  - A result computed again to an equal value still marks what reads it;
    skipping with `=` is accepted and not built.
  - A result that reads through a stored binding or @many storage is not
    kept; it waits on lifetimes for values holding bindings.
  - Which results are kept is a policy C holds (see Code generation).

### Range core
Language/Core is the library written in Range that every program gets:
Math (its scalar math included), Vector<dimensions: n>, Color, Angle,
Length and Area, and Geometry's Position, Size and Corners, which
View's Quad and layout are made of. Types,
Macros, Grammar and Functions stay what the compiler needs to read the
language. Started 2026-12-01.
- Color is sRGB with straight alpha, four 32-bit floats; OKLab and OKLCH
  convert to it and back, and `mixed` blends in OKLab. Left:
  - conversions are methods (`card.oklch()`), not derived members: libSystem's
    powf, cbrtf and atan2f are @extern, and an @extern counts as an effect
    (see Next), so a derived value cannot call them;
  - named colors are calls (`Colors.white()`) until a space holds values;
  - a color outside sRGB is clamped per component, not mapped into the
    gamut along its hue as CSS does;
  - `Colors.hex` takes three bytes; four (with alpha) and hex text
    (`"#F2733A"`) are not built;
  - Display P3 and other wide gamuts, and colors for AppKit (NSColor,
    CGColor) from a Color: AppKit.range's `sendColor` still takes four
    floats;
  - conversions run on the CPU only: Metal has no cbrt.
- Angle holds radians as one float; `Angles.degrees(value:)`, `.radians` and
  `.turns` make one, and `degrees` and `turns` read it back. Left: OKLCH's
  hue is still a float in degrees, not an Angle; sine and cosine take
  radians, not an Angle; `Angle(degrees:)` waits on a construct having more
  than one way to be made.
- Length (points) and Area (square points) apply @float, so each is one
  32-bit float on the CPU and the GPU. Literals are shared: where a type
  applying the same literal macro is expected, a bare literal is that type
  (typing.c, `sharesLiteral`), so `Size(width: 120.0, height: 40.0)` holds
  Lengths. `Length(f)` makes one and `Float<bits: 32>(length)` reads it.
  Left: @float's operators take and give the target, so Length * Length is
  a Length, not an Area (Size's `area` converts); a scalar has no receiver
  in its own functions, so Length has no methods; units beyond points (and
  George's Quantity<length:, time:, ...> generics with a Unit space) are
  proposed, not built.
- Position<points: 2 or 3> and Size<dimensions: 2 or 3> are @list types of
  Length; Size has `aspect` and `area`, and each has `vector`, its first two
  members as a Vector. Corners is four Length radii and `rounded(radius:)`
  gives one radius to all. Metal passes only numbers and vectors between
  shader stages, so the renderer's Corner stays Vectors.

### Members by value: @specializes and @list
Built 2026-12-01: a macro applying @specializes runs once for each set of
values the program writes for its target's value generics, so
Vector<dimensions: 3> holds x, y and z and Vector<dimensions: 2> x and y.
C (shapes.c) copies the target before anything resolves, once per set of
integers written as generic arguments (and once for the defaults, which a
bare `Vector` names), names each copy as its specialization is written,
and runs every macro on each copy; once macros have run, a copy without
type parameters drops its value generics and is typed as a plain
construct. @list (Language/Macros/List.range) gives one member per count,
named by `names`, written bare (`names: width, height, depth`), and typed
`of`; and each list's `+`, `-` and `scaled(by:)`, member by member. A
macro parameter declared `Names` takes the bare names written from its
label on, as their text apart by spaces (shapes.c rewrites them before
anything resolves). `#members` among an emitted construct's members reads a
macro local's text as declarations, which is how @list writes its math
over names it only knows as text. Vector (Core) is @list plus @vector, the
rest of its math for 2, 3 and 4. The names are the most members a list
holds: more is an error at the use that wrote the count. Left:
- Only integers written in source count: a size reached through a value
  generic of another declaration, or written only in emitted code, has no
  copy, and its specialization falls back to the template's members.
- A type parameter takes a default (`<Element: @float = Float<bits: 32>>`),
  but copies are chosen by value generics alone, and a copy with type
  parameters keeps its value generics, which GPU code refuses.
- `let #name: T` in #graph names a member by a macro local's text, and
  `let x: #text` reads the text as a type; @list spells each name a byte at
  a time (letters only) because text has no slices.
- Written members of a shaped construct are copied into every size, so one
  written for three breaks a size of two (Position's and Size's `vector`
  read only their first two members for that reason).
- A value generic holding names (`Space<axes: x, y>`), so a list's count
  and names come from one place, is not built; View's Space still
  writes its axes as text.
- Macros can splice names into members and text into declarations, not
  into argument labels or member reads (`other.#name`).

### Language gaps
- A named case as a value generic is not the literal: `Tagged<on: Bool.false>`
  is another specialization than `Tagged<on: false>`, and
  `Int<bits: 8, signed: Bool.false>` is refused. `lawInputs` in typing.c
  knows literals and dotted cases only. CaseLiterals.range writes the
  literals, so its "either spelling, one specialization" test compares one
  spelling with itself.
- A named case with a payload as a branch's outcome, `cond -> Light.on(x)`,
  is read as an action and its value dropped without a warning: the parser
  cannot tell a case from a method call there. `cond -> Int?.present(x)` is
  read as the value.
- typing.c still holds what a leading dot outside a test needed and nothing
  reaches now: the `ReturnCase` path, and the `Direction(.north)` check.
- An interpolated string built at run joins its pieces one at a time, each
  join a new block: n pieces copy the early ones n times. One block sized
  for all of them would copy each once.
- An interpolated value is an integer, a float, a case without payloads or a
  string. A construct, an array, an optional or a case with payloads is
  refused; what writes those as text is not designed.
- A trap in run code whose values are known before run, as `let zero: 0`
  then `15 / zero`, is compiled and reported only at run. The evaluator
  already finds it; it could be a compile error, for integers and floats
  alike.
- Escaping closures, such as stored event handlers.
- A type parameter's constraint is not visible to macros: TypeParameter
  reflects only its name.
- `T: @boolean` has `!`, `&` and `|` in its face, but they are C primitives
  of the condition type only: "builtin '&' is a C primitive of the condition
  type only; T declares it".
- A face holds signatures only, so a face function that changes its
  receiver, called on a let, is caught per use: "'bump' changes its
  receiver, which must be declared with state; in bumped<T: Tally>,
  specialized at …".
- `state` as a run-time cell only; values known before run are not yet
  followed through writes.
- Passing a state to a binding is not run at macro time: "passing a state to
  a binding is not run at macro time".
- A derived value may pass a state with `$` to a function that only reads
  it. One that passes its binding parameter on with `$` counts as writing it,
  whether or not the function it reaches writes: "'next' is derived; it
  cannot write 'amount' by calling 'twice'". A derived value gives no state
  with `$` to a binding member at all, whether or not the value made writes
  it: `derived d: Reader(source: $count).doubled` is refused too.
- `;` separates statements or declarations on one line and is written
  nowhere else: `{ return 0; }` and a `;` at a line's end are refused.
- `$` to a macro's `binding` parameter is reported as not implemented.
- A top-level block applying a macro other than `@main` is checked as the
  entry block is (its `return` is an Int) and is never run. What such a
  block is for is its macro's to say, and no macro but `@main` says yet;
  `@test { }` is the expected next one. A block's statements are not
  reflected: `#target` on a block gives `members` and `graph` only.
- Proposal, set aside by George on 2026-11-13: `@main` written in Range.
  The builtin shrinks to `@builtin macro entry(): Function`, the construct C
  calls at start, and `macro main(): Block` emits
  `@entry function … (): Int { #target; return 0 }`. It needs a splice of a
  block's statements, a top-level block being only material for its macro
  and never compiled on its own, a decision on `return 0` after a block that
  already returns, and a name for the emitted function user code cannot clash
  with.
- A value holding a binding follows a conservative rule: it is never
  returned from a function, never held by a state member or @many storage,
  and assigned only to a local of the assignment's own block. Returning one
  whose bound state outlives the call needs lifetimes of what it binds.
- `@narrows` reads what a closure narrows only from a closure written at the
  call whose body is one expression; one whose body is statements narrows
  nothing, so Kept is its parameter's type. `@narrows` runs with the
  signature in shape rounds. A function emitted later by a macro body
  can still be used before its parameter's application has run.
- A form of a case whose arguments are values, as in `a = .degrees(0)`, is
  typed from its left side, so one compared with a value known only at macro
  time is reported: "'.degrees' needs a context that names its enum". Bind the
  field and compare it: `a = .degrees(let d) & d = 0`.
- A value generic holds a literal or a `.case`; `Int<signed: Bool.true>` is
  reported: "Int is a scalar, so its generic 'signed' must be a boolean".
- `let s: make(1)`, where `make` is a closure parameter, is not compiled
  natively ("native values of <unknown> are not implemented").
- Values of a macro's types (`@fruit`):
  - only top-level types applying the macro are its types; a nested one,
    as `Basket.Fig`, is not, and a generic one is reported as not
    implemented;
  - a value is narrowed once, so an optional `@fruit` narrowed to its
    `@fruit` is not narrowed again by `head = Apple`, and `@fruit?` does not
    compare with an Apple: promotion goes one step;
  - a face function that changes its receiver is not called through a
    `@fruit` value: each case's arm holds a copy;
  - `Array<@fruit>` is not compiled when a type applying `@fruit` holds
    `@fruit` values itself.
  - Array's `drop`, written in Range, moves each later element with a
    `write`, and writing another type into a position is O(n), so
    `fruits.remove(at: 0)` on mixed types is O(n²); the C `drop` it replaced
    moved the order entries once.

- A float as a value generic is reported as not implemented: value generics
  compare as written, so `1.5` and `1.50` would be different specializations.
- A trap in an interpolated expression reports the right line, but its column
  counts from the start of the interpolation.

### Macro gaps
- In Frontier, making both `queueAction` and `resumeQueue` members of
  `Progress` hits the C evaluator's 100,000 step limit during `@scene`.
  The macro scans the function list for each member. `resumeQueue`
  currently takes the scene as a binding.
- `@holding(type: Array<@nominal>)` does not parse.
- Splicing a specialization of a macro type is not implemented; nothing can
  write one yet.
- When one macro emits a second application of another, the first
  application may already have run in that round; the emitted one never runs.
- `--match-literal` does not run typing, so a wrong `@literal` label is
  caught only when compiling.

### `Never`
- An `@extern` or `@builtin` function returning `Never` is trusted.

### C shortcuts to replace
- Builtins are selected by name, each in one row of the table in
  `builtins.c`: its name, where it is declared, what it takes, and what C
  says it does. The passes ask for a row by its id. Names still written
  elsewhere in C:
  - `@many`, `@environment` and `@specializes`, which the parser and the
    shape pass read before any declaration is found;
  - operators: the table says which C provides for which layout, and the
    evaluator, codegen and gpu.c each still compare the symbol to compute it;
  - a scalar's generics `bits` and `signed`: a construct applying the macro
    integer literals select is a scalar, and C reads its width and
    signedness from those two generics; one applying the macro float
    literals select is a float scalar, and C reads `bits`;
  - the labels `lower` and `upper`, which `..<` fills;
  - `arguments`, a Range function typing calls to fill the entry block's
    open slot.
- `@literal` patterns are registered by C while reading, before typing.
- The condition type: conditions branch on a tag and comparisons produce one,
  so C finds this type as the enum the literal `true` selects
  (`literalFamily(typer,"true")`) and requires case false as tag 0 and case true
  as tag 1. That is the one place C spells either word. The parser and the
  rest of the compiler read `true` through its literal rule.
- A word is a literal only after the literal rules are registered, so the parser
  marks names written as expressions, and `readLiteralWord` turns those a rule
  selects into cases, and `let c: true` from a type position into a value.
- Float literals are read by `strtof` and `strtod`, and floats are written with
  libc's `snprintf`, trying digit counts until `strtod` reads the same value
  back, both at macro time and in a helper native code calls.
- setjmp/longjmp in the resolver and typer.
- Partitioned `@many` storage grows each type's block by doubling from
  four slots, a policy C holds.

### Code generation
- Speed, after the first pass (held values and scalar locals in x19-x28,
  constant and register operands, comparisons that branch on flags, small
  functions inlined three deep). Measured losses still open, largest first:
  - A switch over one call compiled inline branches from each return of a
    known case straight to the arm that takes it, payload in a register
    (built 2026-12-01; `for x in xs` is the case that matters). A return of
    any other value, and a switch whose subject is not inlined, still builds
    the optional in memory. Array iteration is still about 2 times slower
    than C at -O0: the receiver, `count` and the block are loaded again for
    each element, and the bounds check stays.
  - A local construct of at most four scalar members, never passed with
    `$`, lives in one register per member (Unpacked.range); so do an
    inlined function's parameters and results of such a type, and an
    inlined method that only reads its receiver reads those registers.
    Any other construct is in memory, copied whole through x10-x12, and a
    member of a larger construct is loaded on each read.
  - A local a method is called on, or that is passed with `$`, stays in
    its frame slot. A receiver's address is kept in a register, but each
    member read loads the member again.
  - Every function keeps a full frame and five no-ops where the registers it
    uses are saved. A branch to a branch is sent to the last target, but
    the skipped branch stays in the code.
  - `Bounds.range` proves float arithmetic and comparisons from intervals
    and path order. Integer analysis is still limited to guarded 64-bit
    counter steps: if the only write is a final immediate addition or
    subtraction, the guard can prove the step fits. Carry integer bounds
    through ordinary expressions and outcomes too. With i starting at a
    literal of zero or more, changing nowhere else in the function, and
    `while i < text.count` over bytes the loop never changes,
    `text.byte(at: i)` drops its bounds check (ProvenChecks.range). The
    same rules hold for the condition-and-block loop form (`i < n { … }`).
    For-in and array reads keep both checks: dropping them needs the fact
    that a collection's `count` never exceeds its storage, which only
    `@collection`'s code makes true. Open for George: whether Range states
    such a fact (a law the macro declares and C trusts, or one C proves
    from the emitted code), or the checks stay.
  - Instruction selection covers only comparisons and 64-bit `+`/`-` on a
    register local: other operators still move both operands through x0
    and x1, and there is no multiply-add or indexed load.
  - Inlining is by size alone (64 nodes, three deep); it does not weigh how
    often a call runs, and a function that reads a derived value is never
    inlined.
- Jump tables for the branches of a block given as a value over one
  subject's cases.
- Flat, numbered storage.
- A float operator moves its operands between x and d registers and checks its
  result each time. The cost is unmeasured. A chain of `+ - *` needs one check
  at its end, since NaN and infinity never turn back into a finite value through
  those; `/` needs its own.
- A derived value whose expression calls a function keeps its result
  beside a mark that a write to a state it reads clears: a member in the
  value, a local in the frame. What is left:
  - Which are kept is a policy C holds: "calls a function". One made of
    operators, member reads and constructions is computed on each read.
  - A local is kept only when it reads the body's own lets, states, derived
    values and value parameters. One that reads the receiver's members or a
    binding parameter, or calls a closure parameter, is computed on each
    read.
  - Neither is kept when it reads a binding, @many storage, a value
    holding a binding, or a state given with `$` to a binding member: a
    write through a stored binding is not followed to what reads the state.
    Keeping these needs the binding to carry where its state is derived
    from, which waits on lifetimes for values holding bindings.
  - A write marks every kept result that reads the state written, whichever
    field of it changed, and a result computed again to an equal value
    still leaves the results that read it marked.
  - A result read on a `let` parameter is kept in the function's copy, not
    in the caller's value.
  - `--check-derived` computes every kept result again where it is read and
    traps on one out of date. No test makes it trap, since no write is known
    to go unmarked; it was seen to trap with the marks disabled by hand.
  - `--trace-derived` writes `File.range:12:5: computed total` to standard
    error at each computation of a kept result; the kept-derived tests
    assert those lines interleaved with the program's own output.
- Array's `drop` empties the slot the last element held by `resize(to:
  count - 1)` then `resize(to: capacity)`: two reallocations per `remove`,
  and correct only while `capacity` is the slot count, which `append` keeps
  and a direct `xs.capacity: 3` can break. No primitive empties one slot.

### GPU code
C emits the ordinary Range functions reached from @vertex and @fragment
in the Metal Shading Language (gpu.c). @gpu checks an otherwise unused
function; it does not schedule work. The program reads `metalSource()`.
- Keep platform bindings out of drawing code. A general checked conversion
  with explicit rounding is still missing: Math.truncated bridges lroundf
  and Metal's int conversion for signed 32-bit values.
- `Fragment` is a View rectangle with a named quad shader. Check the name
  and stage signature before Metal runs, and share quad coverage with custom
  shaders: the shader currently has to respect the clip and cuts itself.
- Mandelbrot navigation scans a 49 × 37 grid of the visible rectangle.
  The fragment returns only color; sharing its escape counts with the
  navigator instead of sampling on the CPU needs a GPU output buffer.
- Writing it is a C pass, not a Range macro: `Expression` has no fields,
  so a macro cannot read a function body. Moving it to Range waits on
  expression kinds in the grammar.
- Metal compiles the text only when the program runs, so a mistake C did
  not catch surfaces there. Not checked by C: names, which are Range's as
  written, so a local that is a Metal keyword or that hides a Metal
  function such as `length` breaks the text; that the members and derived
  members of a type applying @metal (`xy`) exist in Metal.
- Float literals are written as spelled, without `f`; Metal has no double,
  but whether it rounds such a literal to float exactly as Range does is
  unverified.
- Not in GPU code yet: for loops, break, continue, derived locals, enums other than Bool, case
  tests, optionals, struct members with defaults left out. Ordinary helpers can
  specialize on types and integer values. Generic receivers and generic stage
  entries are still unsupported.
- `Int` (64-bit) is allowed, written `long`, only because `read(at:)` takes
  an Int; a buffer position type, or Int<bits: 32> positions, would remove it.
- A buffer's construct elements hold 32-bit scalars, or constructs of them
  (a Quad holding a Color), only: Metal aligns float2 to 8 bytes and float4
  to 16, Range to 4. Range would need an alignment it can declare.
- GPU code reads derived members only of types applying @metal, so a
  shader writes `Vector<dimensions: 4>(x: color.red, …)` where
  `color.vector` would do.
- No overloading by parameter type, so vector math is methods
  (`v.larger(than:)`, `v.scaled(by:)` for a vector times a number), apart
  from Math's scalar functions.
- Scalar math lives in Math (Language/Core/Math.range). `log<base: 2>` uses
  one Range body on CPU and GPU. Improve the native cost of checked float
  arithmetic and measure against libSystem before migrating more functions.
  absolute, smaller, larger, clamp and saturate are generic; GPU
  code calls them by Metal's name without specializing them, so a call
  Metal has no overload for surfaces only when Metal compiles the text.
  sine, cosine, squareRoot, power, cubeRoot and arcTangent take
  Float<bits: 32> only: on the CPU they wrap libSystem's sinf, cosf, sqrtf,
  powf, cbrtf and atan2f, which are top-level @extern declarations because
  a function another language provides takes no receiver, and a space's
  function has one. cubeRoot has no Metal function and runs on the CPU only.
- GPU code calls a space's function without a receiver, through the space's
  name or, after an import, by its own. A literal `diagnostic` traps in
  Metal without reporting its message.
- Inside generic `saturate<T: @float>`, a call of `clamp<T: @integer |
  @float>` is refused ("T does not satisfy it"): a constraint does not yet
  count as satisfying a wider one, so saturate repeats clamp's body.
- Language/Core and Language/Gpu are among the folders `range` compiles
  every program with, so their top-level names (sinf, cosf, sqrtf, powf,
  cbrtf, atan2f, pixelChange, metalSource, Math, Vector, Color,
  OKLab, OKLCH, Colors) are taken in every program. Core uses @metal and
  @gpu, so it is loaded with Gpu.
- `metalSource` is a @builtin function: nothing yet gives a declaration a
  member filled at compile time.
- The pipeline names its stages by text (`"quadVertex"`); a reference to the
  function would let C check it.

### View
- Clipping (2026-12-18, `Stack(clips: true)`, Layout.range Clip and Cut):
  only the innermost clipping stack's shape cuts; outer ones cut by their
  frames alone. A path-shaped stack clips to its frame. Scroll thumbs
  (Scroll.range) are not cut. No native test covers clipping yet; it was
  checked by rendering an icon.
- Metal names: a Range local called `half` in @gpu code broke the shaders
  ("the shaders did not compile", no detail). The compiler should rename
  locals that are Metal type names and keywords, and say Metal's error.
- `RadialLight(adds: true)` adds in sRGB, not in linear light.
- In the retired Frontier chat UI, passing a ChatBubble directly to aView in
  chatLine can recurse in resolve until the stack runs out. Seen in the
  native offscreen preview with a selected multiline draft and a 70-message
  transcript. Passing the bubble's body to aView works.
- TextField borrows a String locally and returns a Lens. Storing the bound
  control in Array<@view> depends on the binding lifetime work above.
  Caret movement uses UTF-8 scalar boundaries. Composed characters, IME
  composition and undo still need support.

View (the folder at the repository's root) is Range's GPU UI framework:
AppKit for the window and events, the quad renderer and its @gpu shader.
- `range` compiles every program with View, as it does with Core and
  Gpu, so its names (Quad, Renderer, renderer, Rect, send…) are taken in
  every program. `import` cannot scope it yet: it brings a space's functions
  into a file, and View is mostly types, and types nested in a space
  are open (see Namespacing).
- Scenes, views and renderers: a view (View.range) is a construct that
  applies @view, with data, one `derived body`, and the `position` and
  `magnification` @view brings; Stack (x, y or z), Rectangle and Lens
  (View/UI/Layout and View/UI/Shapes) are the primitives layout knows, and any other view is
  laid out as its body.
  A scene (Scene.range) applies @scene: unbounded, with the state, the
  `click` that answers input, and a body. Renderer2D (Renderer2D.range)
  lays a scene's body out through its lenses, flattens it to quads by z and
  draws it; Present.range runs a scene in a window: `@main { return
  present(scene: Counter()) }`.
  Open:
  - `present` is generic, `present<S: @scene>`: a method that changes its
    receiver cannot yet be called on a @scene value, so a scene cannot be
    held as one. It opens a 520 by 360 window titled "Range"; a scene does
    not yet say its title or a preferred size.
  - A scene answers clicks through `click(id:)`, which @scene's `respond`
    calls; one without it fails where respond is emitted. Keys and pointer
    movement are not there yet.
  - Magnification grows a view about its center in x and y; its z is
    carried but unused, as is z in drawing beyond ordering. Rotation is not
    there yet.
  - Spaces (Space.range): `@space(dimensions: "xy") Plane {}`. The dimensions are a word in that one declaration until
    @list takes letters (`Space<dimensions: .x, .y>`); `dimensions` and
    `dimensionCount` are derived, because a `let` a macro splices in has no
    runtime layout yet. A user type cannot take a generic type's place
    (`Plane: Space<dimensions: "xy">`), so @space is applied instead. Axes is fixed x and y: @list of Bool fails on the math
    @list gives every list.
  - A scene declares `state space: Plane()`; `@scene(space: Plane())` does not
    work yet: a #graph block that splices code (here the space's type) makes
    the macro unusable as a constraint, and `present<S: @scene>` needs that.
    Views cannot read an implicit `space`: that needs the compiler to bind a
    name for every view built under a scene, though views are built in plain
    functions the scene calls, not lexically inside it.
  - A Lens is the camera: it looks into its space from `focus`, at its
    magnification, through Lens.shown(at:) and seen(at:), the one place a
    distorting mapping would go. Its look lives on while the body is built
    again only because present keeps each lens's look by its id: a lens
    without an id shares one, and nothing checks ids are unique. A view
    cannot hold state of its own that survives a rebuild; present does it
    for lenses. A scene with no lens is shown through one the size of the
    window that scrolls along no axis. A lens cuts to its frame with hard
    edges in the shader; rounded and smooth clips are not there yet. Pinch
    zooms about the lens's focus, not the pointer. For a lens,
    magnification is its zoom, not its own growth, and it reads x alone.
  - Compiler: a Placed holding a Lens? (the lens with its children, a
    Array<@view>) crashed the layout test compiled --as-written (exit 139),
    in quads over the placed views; compiled normally it ran. Placed holds
    the lens's Looking instead. The crash itself is not found.
  - A local such as `let count: directory.entries.count` inside an
    extension of Progress was parsed as a parameter, then moved into the
    body by C. The written-code check rejected the change. DirectoryView
    reads the count directly until the compiler resolves it in place.
  - In `Stack.configured`, a method input default such as `let horizontal:
    width` triggered the written-code check. Using the @view member `fill`
    as a default also produced an undeclared-name error. Stack modifiers
    pass the unchanged values explicitly until these defaults resolve.
  - `Stack<axis: .x>` is a factory returning the same Stack as the runtime
    initializer. A generic construct applying @view still cannot join
    Array<@view>. The compiler diagnoses this now.
  - Every view has a `position`, a Position<points: 3> that @view emits at
    zero: x and y move it from where its stack places it, and z is depth,
    added down the tree, which orders drawing and clicks for now. @list
    gives it a member per point; its `+` is written for three.
  - `@view` and `@scene` filter for `member = Derived & member.name = "body"`.
    `viewBody(body:)` checks the inferred result is a `@view` and returns
    it as one. Layout stops at primitives.
  - No text, images or scrolling; no min/max sizes; `fill` children get no
    less than nothing, not their fitted size, when space runs out.
  - Ids are plain integers the program picks; nothing checks they are
    unique, and a handler is a branch on the id in the program's `click`.
  - Every frame builds and lays out the whole tree again; nothing is kept
    or diffed, and only the changed parts should be laid out again.
  - The visual examples share the Range app's event loop. Live resizing
    redraws only once the resize ends, since AppKit runs its own loop meanwhile.
  - RANGE_BACKGROUND=1 opens a window behind everything without activating
    the app. For an offscreen capture use RANGE_PICTURE with `--example Layout`;
    RANGE_CLICK="x,y" sends one click in window coordinates before capture.
  - Mouse positions are converted from AppKit's doubles to 32-bit floats,
    which traps if one has no exact float, as a fraction finer than
    float precision would.
  - GPU code may not name a local or parameter after a Metal type (`half`
    broke the shader); C does not check this yet.
- The environment in layout (View/Environment.range): what a scene or a
  view holds of an @environment type is provided to its body and children,
  and layout fills each `@environment` member with the nearest one of its
  type. Open:
  - A value given to a reader at construction is replaced by the nearest
    provider's; it is kept only where nothing provides the type. Nothing at
    run tells a given value from the default.
  - A view is resolved again each time layout measures it, its body with it.
  - Copying what is provided costs its length at each provider.
- `@environment` checks defaults in Range after macros emit their members.
  C still recognizes the attribute while parsing, finds providers and
  readers, and schedules the check. A missing default names the member
  but points to the macro application, not the member's declaration.
- `each = T` for a type parameter: checked once, it narrows to T's face
  without checking that T's constraint admits the tested macro type; each
  use reports a T that does not apply it.
- Glow and distance-contour styling: an exact distance field of a composed
  shape (GPU jump flooding) colored by ranges of distance; tried 2026-12-01
  for the icon, parked (patch kept outside the repository).

### Grad
The folder Grad is micrograd's design in Range: values that get their
gradients, and a small network; App/Examples/Moons trains one. The name is
provisional. What writing it met, smallest case each:
- What a receiver is while its arguments change it depends on how it is
  written. `log.item(at: log.renew())` and `items.read(at: renew())` read
  the value from before `renew`; `item(at: renew())` inside a method of the
  same type reads the one after. So `graph.number(of: output(graph: $graph))`
  asks the graph from before `output`, which Grad reports.
- A tree that holds itself is released by recursion: an enum
  `case link: { let next: List }` 100000 long ends the program with a
  segmentation fault and no message, as deep recursion of any function does.
  Grad asks for long sums to be recorded as they grow.
- An enum's method cannot give its receiver as a value: `return
  Value.sum(left: Value, right: other)` is refused, "'Value' names a type,
  not a value". Grad's Value is a construct around its enum for that reason,
  and rebuilds itself from its member.
- An operator is declared once per type, so `x * 2.0` beside `x * y` is
  refused; Grad writes `x * constant(number: 2.0)`.
- An operator cannot add to a graph its values hold with `binding`: what it
  returns would hold the binding too, which is refused. Grad's operators
  build a tree instead, and record(value:) computes it.
- A method written in Range on Float cannot read its receiver: "native
  access to 'value' is not implemented". Grad's 64-bit power and root are
  functions of Math, under names of their own (`raised`, `rooted`), since
  Math's `power` and `squareRoot` take 32 bits. Math has no 64-bit sine,
  cosine or random numbers either.
- Arrays are not joined with `+`, and one field of an element is changed only
  by writing the whole element back.

### Server
Server/ answers HTTP, and HTTPS through the system's TLS
(Server/Native/SecureListener.c), on 127.0.0.1; App/Examples/Server uses it.
Names are provisional. Open:
- Not for the internet: it has no limit per client address, so 64 silent
  clients keep every other one waiting for up to 10 seconds; no log; and a
  trap in an answer, such as an integer overflow, ends the whole program.
  Only 127.0.0.1 can be listened on, on purpose.
- One thread: an answer that takes long holds every client up. More needs
  async.
- One request per connection: no keep-alive, so each HTTPS request pays for
  a handshake. No HTTP/2, no chunked bodies (501), no streamed answers, and
  `%20` in a path is left as it is.
- A key is read as SecItemImport reads PEM: RSA in both forms, an elliptic
  key only as BEGIN EC PRIVATE KEY, none that is encrypted.
- The C is a library beside the program, which `range build` neither builds
  nor copies: a project cannot say that it has C of its own.
- The language gaps it met:
  - C writes in a collection it is given (recv, poll, getsockname), and
    the copies that share its storage change with it: `let b: a` then
    `memset(a, …)` changes b. C is said to only read. The server gives C
    collections made just before; a way to say "C fills this" would copy
    shared storage first, as a write in Range does.
  - Text cannot be made from bytes, nor cut: the server has strstr give the
    bytes back as text, which a zero byte ends.
  - Text has no escape for a carriage return, `"\r"`.
  - A variadic C function cannot be called, so no fcntl, and a socket cannot
    be set not to wait. The server sends only what poll says fits.
  - A closure is not kept, so a table of paths and what answers each cannot
    be held; the program branches on the path in one closure.

### Tooling and site
- The Website's Range samples are still written in the earlier
  `#environment` dialect: `#environment.target.Declaration`, `if`,
  `switch x { case … }`, and `#name` splices of macro locals such as
  `#fields.map` and `#property.identity`. Rewriting them is a choice
  between updating dated essays and keeping them as written.
- `--roles` writes a function's parameter as a variable: in
  `grow { let by: Int; … }`, `by` is `variable declaration 2`, where the
  parser makes it a parameter (Roles.range reads tokens, not the tree).
- The intro post under a phone's bars. It scrolls in Sveltely's scroll
  view, a fixed box, so Safari's bars showed the white page behind it. On a
  touch phone PageScrollView.svelte now reaches 140px past the window's top
  and bottom (`pageScroll.bleed`; the chip's pin and what is fixed are that
  much lower). Places in the page are unchanged in a phone-size Chromium;
  whether Safari draws there is not seen on an iPhone. If it does, remove
  the stopgap in SpaceBall.svelte (`data-range-space`: the page's background
  turns the sky's dark while space fills the window). Either way the reach
  belongs in Sveltely's scroll view as an option of its own.
- On a phone the frame rate drops where the ball grows out of the
  whirlpool, and the scroll's glide lags near the page's end, where space
  fills the window over the processor. Not measured on a phone. In headless
  Chromium (software drawing, so only a hint) script time there is small and
  the drawing is the cost: 9 frames a second with everything, 20 without
  the window's sky (a window-sized shader blended with `screen`), 10 without
  the inverting backdrop, 10 without the processor's canvas, 37 with none
  of them. The sky's cost was all in drawing its shader over the whole
  window every frame, none in the blend. It now draws only the part the
  ball shows (SkyShader's `seen`): 10 to 18 frames a second mid-page and 9
  to 15 near the end, in the same measure. Where space fills the window the
  whole sky is still drawn; whether a phone still lags there is not seen.
  The local preview's switches (`?no=sky`, …, local-perf.ts) can tell, on
  the phone.
- The introduction as one flat list (accepted design, 2026-12-06; done). `Introduction` holds the scroll view;
  each child is a `Text` or a figure component, never both. Left over:
  TryRange.svelte still holds two captions of its own; the three "today"
  code pieces sit in a `<section>` rather than directly in the list; the
  text under Thing is a sibling placed by a measured gap (`--thing-code`,
  `--thing-text`), which a layout construct should replace. The rest of the
  site is not on Sveltely yet. Whether a phone scrolls natively is a
  separate question.
