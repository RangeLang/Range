// Treat local bindings and argument labels as part of their enclosing
// declaration. Only the compiler supplies cross-declaration references.
export type Declaration = { name: string; kind: string; location: string; parent: number; locals?: string[] };
export type Edge = { a: number; b: number; count: number; owns: boolean };
export class SourceGraph {
  nodes: Declaration[] = [];
  files = new Set<string>();
  edges: Edge[] = [];
  waits = new Set<string>();
  open = new Set<string>();
  private levels: number[] = [];
  private owners = new Map<string, number>();
  private cases = new Map<string, number>();
  private refs = new Map<string, Edge>();
  private seen = new Set<string>();

  outline(report: string) {
    const stack: number[] = [];
    let file = "",
      skip = false;
    const lines = report.split("\n");
    for (let i = 0; i < lines.length; i++) {
      const row = lines[i];
      if (!row) continue;
      const path = row.slice(0, row.indexOf(":"));
      if (path !== file) {
        file = path;
        skip = this.files.has(file);
        this.files.add(file);
        stack.length = 0;
      }
      if (skip) continue;
      const match = row.match(/^(\S+) ( *)(\S+) (.*)$/);
      if (!match) continue;
      const [, location, spaces, role, kind] = match;
      const depth = spaces.length / 2;
      const parent = stack[depth - 1] ?? -1;
      let owner = parent;
      // Local names appear inside their function only at close zoom.
      // Keep their references folded into the function in the outer graph.
      if (
        role === "line" &&
        /^(let|binding|state|derived)$/.test(kind) &&
        parent >= 0 &&
        this.nodes[parent].kind === "function" &&
        this.levels[parent] === depth - 1
      ) {
        const name = lines[i + 1]?.match(/^\S+ +name (\w+)$/)?.[1];
        if (name) (this.nodes[parent].locals ??= []).push(name);
      }
      const member =
        depth === 0 ||
        (parent >= 0 &&
          /^(construct|enum|extension)$/.test(this.nodes[parent].kind) &&
          this.levels[parent] === depth - 1);
      if (
        role === "line" &&
        (/^(construct|enum|extension|macro|function)$/.test(kind) ||
          (member && /^(let|state|binding|derived|case)$/.test(kind)) ||
          (!depth && kind === "{"))
      ) {
        const child = lines[i + 1]?.match(/^\S+ +(name|of) (.+)$/);
        let name = child?.[2];
        if (kind === "{") name = "@block";
        // A computed name in a macro has no fixed spelling here.
        if (name && name !== "#" && name !== ".") {
          owner = this.nodes.length;
          this.levels.push(depth);
          if (kind === "case") this.cases.set(location + " " + name, owner);
          this.nodes.push({
            name: kind === "macro" ? "@" + name : name,
            kind: kind === "{" ? "block" : kind,
            location,
            parent,
          });
          if (parent >= 0) this.edges.push({ a: parent, b: owner, count: 1, owns: true });
        }
      }
      if (role === "applies" && depth === 1 && owner >= 0 && this.nodes[owner].name === "@block") {
        const macro = lines[i + 1]?.match(/ name (\w+)$/);
        if (macro) this.nodes[owner].name = "@" + macro[1];
      }
      stack[depth] = owner;
      if (owner >= 0) this.owners.set(location, owner);
    }
  }

  means(report: string) {
    for (const row of report.split("\n")) {
      if (row.endsWith(" waits")) this.waits.add(row);
      if (row.endsWith(" open")) this.open.add(row);
      const match = row.match(/^(\S+) (.+) means (\S+)$/);
      if (!match || this.seen.has(row)) continue;
      this.seen.add(row);
      const [, source, name, target] = match;
      const a = this.owners.get(source),
        b = this.cases.get(target + " " + name) ?? this.owners.get(target);
      if (a === undefined || b === undefined || a === b) continue;
      const key = a + ":" + b;
      const edge = this.refs.get(key);
      if (edge) edge.count++;
      else {
        const e = { a, b, count: 1, owns: false };
        this.refs.set(key, e);
        this.edges.push(e);
      }
    }
  }
}
