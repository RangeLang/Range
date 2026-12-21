# Guidance

George wants one compilation entry point: build the graph, materialize nodes,
apply macros, resolve dependencies. Range defines types and capabilities;
C implements mechanisms and explicit primitives, without hardcoded concrete types.

- Reuse the language's constructs and relationships. Use `Array<T>` for collections.
- Each attached macro declares one target type; its name and target type select
  the declaration. `#` with that type, as in
  `#Construct`, is the declaration it is attached to; `#Construct.field` reads
  its fields.
- Distinguish implemented behavior, accepted design, and proposals. Explain choices
  plainly with Range examples; report verification and remaining failures briefly.
- Report missing declarations, unimplemented behavior, and remaining C shortcuts.
  Do not invent definitions or hide gaps to make compilation appear successful.
- This is the sole repository guidance file. Keep it high-level; use source and
  tests for current behavior. Do not add duplicate READMEs, handoffs, or status docs.
- Everyone works in the one local checkout, /Users/george/Documents/Range:
  chats and the subagents they start. No separate worktrees or copies. Re-read a file just before writing
  it, change only your own lines, and keep what others have left uncommitted.
- TODO.md is the one place for open work: design discussions and implementation
  gaps. Add to it and remove finished items there, not in other files.
- Saved benchmarks are historical references, not evidence
  of current compiler support or performance.
- Commits and pull requests never credit an AI: no AI author, no `Co-Authored-By`,
  no session links or signatures. On 2026-12-01 Claude credited itself on three
  commits against George's rule, and on 2026-12-02 pushed them to `development`
  without checking first. The credits were removed on 2026-12-03 by rewriting the
  history. Check authors and messages before every push, as a step of its own.
