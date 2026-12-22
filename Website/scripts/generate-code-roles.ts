// Asks the Range compiler what every token in the intro's code pieces is
// (`compiler --roles`), and copies the shared colour table
// (Editor/Highlighting/colors.json). Writes, both committed so the site
// builds without the compiler:
//   src/lib/generated/code-roles.json  per piece: [line, column, length, role, modifier?]
//   src/lib/generated/colors.json      the table as is (zedDark, zedLight, web: { background,
//                                      roles: role -> { use, declaration, weight,
//                                      declarationWeight, italic } }), plus _source
// Runs before `vite build`; by hand: `bun scripts/generate-code-roles.ts`.
//
// Where things come from (each can be overridden):
//   RANGE_HIGHLIGHT_SOURCE  a checkout with Editor/Highlighting and the
//                           compiler sources; default: this repo.
//   RANGE_COMPILER          a built compiler with --roles; default: built
//                           from that checkout into a cache in the system
//                           temporary folder (outside the repository).
//   RANGE_COLORS            the colours JSON; default: that checkout's
//                           Editor/Highlighting/colors.json.
// If anything is missing or fails, the committed JSON stays as it is and a
// note is printed: the site build never fails here.

import { existsSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, rmSync, statSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { spawnSync } from "node:child_process";
import { fileURLToPath } from "node:url";
import { readNumericGraph } from "./numeric-graph";
import { codePieces } from "../src/lib/code-pieces";

const here = dirname(fileURLToPath(import.meta.url));
const website = resolve(here, "..");
const repo = resolve(website, "..");
const generated = join(website, "src/lib/generated");
const rolesOutput = join(generated, "code-roles.json");
const snippetsOutput = join(generated, "snippet-roles.json");
const manualFile = join(website, "src/lib/code-roles.manual.json");
const colorsOutput = join(generated, "colors.json");
const source = process.env.RANGE_HIGHLIGHT_SOURCE ?? repo;

type Role = [line: number, column: number, length: number, role: string, modifier?: string, depth?: number];

function compilerPath(): string | undefined {
  if (process.env.RANGE_COMPILER) return process.env.RANGE_COMPILER;
  const build = join(source, "Range/Compiler/Tools/build-range");
  if (!existsSync(build)) return undefined;
  const cache = join(tmpdir(), "range-code-roles", "compiler");
  // Rebuild when any file of the compiler's sources is newer than the cache
  // (a folder's own time only changes when files are added or removed).
  const newestIn = (folder: string): number => {
    if (!existsSync(folder)) return 0;
    let newest = 0;
    for (const entry of readdirSync(folder, { withFileTypes: true })) {
      const path = join(folder, entry.name);
      newest = Math.max(newest, entry.isDirectory() ? newestIn(path) : statSync(path).mtimeMs);
    }
    return newest;
  };
  const newest = Math.max(...["Range/Compiler", "Range/Language", "Range/Highlighting", "Range/CLI", "Range/Core", "Range/Files", "Range/Gpu", "Range/JSON"]
    .map((folder) => newestIn(join(source, folder))));
  if (!existsSync(cache) || statSync(cache).mtimeMs < newest) {
    mkdirSync(dirname(cache), { recursive: true });
    const run = spawnSync(build, [cache], { encoding: "utf8" });
    if (run.status !== 0) {
      console.log(`code roles: could not build the compiler from ${source}.`);
      return undefined;
    }
  }
  return cache;
}

function copyColors() {
  const colors = process.env.RANGE_COLORS ?? join(source, "Editor/Highlighting/colors.json");
  if (!existsSync(colors)) {
    console.log(`code roles: no colours at ${colors}; keeping ${colorsOutput}.`);
    return;
  }
  const table = JSON.parse(readFileSync(colors, "utf8"));
  writeFileSync(colorsOutput, `${JSON.stringify({ _source: colors.replace(repo, "<repo>"), ...table }, null, 1)}\n`);
  console.log(`code roles: copied colours from ${colors}`);
}

function generateRoles(): string | undefined {
  const compiler = compilerPath();
  if (!compiler || !existsSync(compiler)) {
    console.log(`code roles: no compiler with --roles; keeping ${rolesOutput}.`);
    return undefined;
  }
  const previous = existsSync(rolesOutput) ? JSON.parse(readFileSync(rolesOutput, "utf8")) : {};
  const result: Record<string, Role[]> = { ...previous };
  const scratch = mkdtempSync(join(tmpdir(), "range-code-roles-"));
  try {
    for (const [name, piece] of Object.entries(codePieces)) {
      if (!piece.compiled) continue;
      const wrap = "wrap" in piece ? piece.wrap : undefined;
      const body = wrap
        ? `${wrap.before}\n${piece.source.split("\n").map((line) => " ".repeat(wrap.indent) + line).join("\n")}\n${wrap.after}\n`
        : `${piece.source}\n`;
      const file = join(scratch, `${name}.range`);
      writeFileSync(file, body);
      const run = spawnSync(compiler, ["--roles", file], { encoding: "utf8" });
      if (run.status !== 0 || !run.stdout.trim()) {
        console.log(`code roles: ${name} gave no roles; keeping its committed roles.`);
        continue;
      }
      const roles: Role[] = [];
      const sourceLines = piece.source.split("\n");
      for (const line of run.stdout.trim().split("\n")) {
        const [row, column, length, role, modifier, depth] = line.trim().split(/\s+/);
        if (!role || Number.isNaN(Number(row))) continue;
        let r = Number(row);
        let c = Number(column);
        if (wrap) {
          r -= 1;
          c -= wrap.indent;
          if (r < 1 || c < 1 || r > sourceLines.length) continue;
        }
        // The compiler reports a multiline string as one span. CodePiece
        // renders each line independently, so carry its colour across breaks.
        if (role === "string" && c - 1 + Number(length) > (sourceLines[r - 1]?.length ?? 0)) {
          let remaining = Number(length);
          while (remaining > 0 && r <= sourceLines.length) {
            const part = Math.min(remaining, sourceLines[r - 1]!.length - c + 1);
            if (part > 0) roles.push([r, c, part, role]);
            remaining -= part + 1 + (wrap?.indent ?? 0);
            r++;
            c = 1;
          }
          continue;
        }
        // A declaration carries its depth (0 at the top level).
        roles.push(modifier
          ? (depth !== undefined ? [r, c, Number(length), role, modifier, Number(depth)] : [r, c, Number(length), role, modifier])
          : [r, c, Number(length), role]);
      }
      roles.sort((a, b) => a[0] - b[0] || a[1] - b[1]);
      result[name] = roles;
    }
  } finally {
    rmSync(scratch, { recursive: true, force: true });
  }
  writeFileSync(rolesOutput, `${JSON.stringify(result, null, 1)}\n`);
  console.log(`code roles: wrote ${rolesOutput}`);
  // An override that matches what the compiler now says is stale: say so.
  if (existsSync(manualFile)) {
    const manual = JSON.parse(readFileSync(manualFile, "utf8"));
    for (const [name, overrides] of Object.entries(manual.overrides ?? {}) as [string, Role[]][]) {
      for (const override of overrides) {
        const same = (result[name] ?? []).some((role) =>
          role[0] === override[0] && role[1] === override[1] && role[2] === override[2]
          && role[3] === override[3] && (role[4] ?? "") === (override[4] ?? ""));
        if (same) console.log(`code roles: override ${name} ${override.join(" ")} now matches the compiler; it can be removed.`);
      }
    }
  }
  return compiler;
}

// Every other Range snippet the site renders: .range files, Range sources in
// src/lib/benchmarks.data.json, and multi-line template strings in the components
// and pages. Each is keyed by a hash of its text without whitespace (the
// same hash src/lib/range-render.ts uses) and stored as its tokens in order.
function snippetKey(text: string) {
  let hash = 0x811c9dc5;
  for (const character of text.replace(/\s+/g, "")) {
    hash ^= character.codePointAt(0) ?? 0;
    hash = Math.imul(hash, 0x01000193) >>> 0;
  }
  return hash.toString(16).padStart(8, "0");
}

function walk(folder: string, keep: (path: string) => boolean, out: string[] = []) {
  for (const entry of readdirSync(folder, { withFileTypes: true })) {
    const path = join(folder, entry.name);
    if (entry.isDirectory()) {
      if (!["generated", "frameworks", "node_modules"].includes(entry.name)) walk(path, keep, out);
    } else if (keep(path)) out.push(path);
  }
  return out;
}

function harvestSnippets() {
  const snippets = new Map<string, { text: string; from: string }>();
  const add = (text: string, from: string) => {
    if (!text.trim()) return;
    snippets.set(snippetKey(text), { text: text.replace(/\s+$/, ""), from });
  };
  const src = join(website, "src");
  for (const file of walk(src, (path) => path.endsWith(".range"))) {
    add(readFileSync(file, "utf8"), file.replace(website, ""));
  }
  const benchmarks = join(website, "src/lib/benchmarks.data.json");
  if (existsSync(benchmarks)) {
    const visit = (value: unknown) => {
      if (Array.isArray(value)) value.forEach(visit);
      else if (value && typeof value === "object") {
        const record = value as Record<string, unknown>;
        if (record.syntax === "range" && typeof record.source === "string") {
          add(record.source, `src/lib/benchmarks.data.json ${record.filename ?? ""}`);
        }
        Object.values(record).forEach(visit);
      }
    };
    visit(JSON.parse(readFileSync(benchmarks, "utf8")));
  }
  // (Shader components hold GLSL, not Range.)
  for (const file of walk(src, (path) => /\.(svelte|ts)$/.test(path) && !path.endsWith("code-pieces.ts") && !/Shader\.svelte$/.test(path))) {
    const text = readFileSync(file, "utf8");
    for (const match of text.matchAll(/`((?:\\.|[^`\\])*)`/g)) {
      const body = match[1];
      // Multi-line, no interpolation, and Range-looking: braces, an arrow or
      // a declaring keyword.
      if (body.includes("${") || !body.includes("\n")) continue;
      if (!/[{}]|->|\b(macro|let|state|construct|enum|function|return)\b/.test(body)) continue;
      add(body.replace(/\\`/g, "`").replace(/\\\\/g, "\\"), file.replace(website, ""));
    }
  }
  return snippets;
}

function generateSnippetRoles(compiler: string | undefined) {
  if (!compiler || !existsSync(compiler)) {
    console.log(`code roles: no compiler; keeping ${snippetsOutput}.`);
    return;
  }
  const snippets = harvestSnippets();
  const result: Record<string, [string, string][]> = {};
  const failed: string[] = [];
  const unclean: string[] = [];
  const scratch = mkdtempSync(join(tmpdir(), "range-snippet-roles-"));
  try {
    for (const [key, snippet] of snippets) {
      const file = join(scratch, `${key}.range`);
      writeFileSync(file, `${snippet.text}\n`);
      const run = spawnSync(compiler, ["--roles", file], { encoding: "utf8" });
      // --roles reports every token even when the snippet has errors (old
      // or sketch syntax); a non-zero exit marks it as not parsing cleanly.
      if (!/^\d+ \d+ \d+ \w+/m.test(run.stdout)) {
        failed.push(`${snippet.from}: no roles`);
        continue;
      }
      if (run.status !== 0) {
        unclean.push(`${snippet.from}: ${run.stderr.trim().split("\n")[0]?.replaceAll(scratch + "/", "") ?? ""}`);
      }
      const lines = snippet.text.split("\n").map((line) => Buffer.from(line));
      // [text, role] or [text, role, "declaration", depth].
      const tokens: string[][] = [];
      const rows = run.stdout.trim().split("\n")
        .map((line) => line.trim().split(/\s+/))
        .filter((parts) => parts.length >= 4 && !Number.isNaN(Number(parts[0])))
        .map(([row, column, length, role, modifier, depth]) => [Number(row), Number(column), Number(length), role, modifier, depth] as const)
        .sort((a, b) => a[0] - b[0] || a[1] - b[1]);
      for (const [row, column, length, role, modifier, depth] of rows) {
        const line = lines[row - 1];
        if (!line) continue;
        const text = line.subarray(column - 1, column - 1 + length).toString();
        tokens.push(modifier === "declaration" ? [text, role, "declaration", depth ?? "0"] : [text, role]);
      }
      result[key] = tokens;
    }
  } finally {
    rmSync(scratch, { recursive: true, force: true });
  }
  writeFileSync(snippetsOutput, `${JSON.stringify(result)}\n`);
  console.log(`code roles: ${snippets.size} snippets: ${Object.keys(result).length} with compiler roles (${unclean.length} of them with errors), ${failed.length} without.`);
  for (const line of unclean) console.log(`  errors: ${line}`);
  for (const line of failed) console.log(`  no roles: ${line}`);
}

// The lexer's tokens of the pieces the lexer section shows
// (`compiler --lexed`): per piece, [offset, length, kind], kind as the lexer
// names it (name, integer, float, string, symbol).
function generateLexed(compiler: string | undefined) {
  const lexedOutput = join(generated, "lexed.json");
  if (!compiler) {
    console.log(`code roles: no compiler; keeping ${lexedOutput}.`);
    return;
  }
  const result: Record<string, [number, number, string][]> = {};
  const scratch = mkdtempSync(join(tmpdir(), "range-lexed-"));
  try {
    for (const name of ["holeMath", "holeInterval", "directionToday", "colorToday", "holeMl", "holeView"] as const) {
      const piece = (codePieces as Record<string, { source: string }>)[name];
      if (!piece) continue;
      const file = join(scratch, `${name}.range`);
      writeFileSync(file, `${piece.source}\n`);
      // Its last line names the end of the file; output without it was cut
      // short (seen once in a build), so it is asked for again.
      const complete = (stdout: string) => stdout.trim().split("\n").at(-1)?.trim().split(/\s+/)[1] === "end";
      let run = spawnSync(compiler, ["--lexed", file], { encoding: "utf8" });
      for (let attempt = 0; attempt < 3 && run.status === 0 && !complete(run.stdout); attempt += 1) {
        run = spawnSync(compiler, ["--lexed", file], { encoding: "utf8" });
      }
      if (run.status !== 0 || !complete(run.stdout)) {
        console.log(`code roles: ${name} was not lexed; keeping its committed tokens.`);
        continue;
      }
      result[name] = run.stdout.trim().split("\n")
        .map((line) => line.trim().split(/\s+/))
        .filter((parts) => parts.length >= 4 && parts[1] !== "end")
        .map((parts) => [Number(parts[2]), Number(parts[3]), parts[1]] as [number, number, string]);
    }
  } finally {
    rmSync(scratch, { recursive: true, force: true });
  }
  const previous = existsSync(lexedOutput) ? JSON.parse(readFileSync(lexedOutput, "utf8")) : {};
  writeFileSync(lexedOutput, `${JSON.stringify({ ...previous, ...result })}\n`);
  console.log(`code roles: wrote ${lexedOutput}`);
}

mkdirSync(generated, { recursive: true });
// Keep the compiler's source identities, not a join by spelling. A use in
// a known block links the declaration carrying that block to its referent.
function generateRangeGraph(compiler: string | undefined) {
  if (!compiler) return;
  // Index each target in its own namespace (e.g. View and MachO both
  // declare Extent). Shared declarations keep the same source identity.
  const core = ["Functions", "Grammar", "Macros", "Types"].map(dir => `Language/${dir}`);
  const reports: string[] = [];
  for (const target of [["Core", "Gpu", "View"],
    ["Compiler", "CLI", "Core", "Files", "Gpu", "JSON", "Highlighting"]]) {
    const run = spawnSync(compiler, ["--tree", "--names-all", ...core, ...target],
      { cwd: join(source, "Range"), encoding: "utf8", maxBuffer: 32 * 1024 * 1024 });
    if (run.status !== 0 || !run.stdout.includes(" sources, ")) {
      console.warn("Keeping the Range graph:", run.error ?? run.stderr);
      return;
    }
    // Preserve the diagram's module identifiers across the folder move.
    reports.push(run.stdout.replaceAll(join(source, "Range") + "/", "/")
      .replace(/\/(Core|Gpu)\//g, "/Language/$1/")
      .replaceAll("/CLI/", "/Language/Command/")
      .replaceAll("/Compiler/", "/Language/Compiler/Range/")
      .replaceAll("/Highlighting/Roles.range", "/Language/Compiler/Range/Roles.range")
      .replaceAll("/Highlighting/", "/Language/Command/"));
  }
  const nodes: { file: string; line: number; name: string; parent: number; refs: number[] }[] = [];
  const identities = new Map<string, number>();
  const blocks = new Map<string, number>();
  const links: { from: number; target: string; parent: boolean }[] = [];
  let from: number | undefined;
  for (const row of reports.join("\n").split("\n")) {
    if (row.startsWith("names:")) {
      from = undefined;
      const match = row.match(/\/((?:Language|View)\/.+\.range):(\d+):(\d+): (\w+) '([^']+)' in block (\d+)$/);
      if (!match) continue;
      const [, file, line, col, role, name, block] = match;
      if (role === "declaration") {
        const key = `${file}:${line}:${col}`;
        from = identities.get(key);
        if (from === undefined) {
          from = nodes.length;
          identities.set(key, from);
          nodes.push({ file, line: Number(line), name, parent: -1, refs: [] });
        }
      } else {
        from = blocks.get(`${file}:${block}`);
      }
    } else if (from !== undefined) {
      const block = row.match(/^    carries block (\d+)$/);
      if (block) blocks.set(`${nodes[from].file}:${block[1]}`, from);
      const link = row.match(/^    (belongs|refers) to .*\/((?:Language|View)\/.+\.range:\d+:\d+)$/);
      if (link) links.push({ from, target: link[2], parent: link[1] === "belongs" });
    }
  }
  for (const { from, target, parent } of links) {
    const to = identities.get(target);
    if (to === undefined || to === from) continue;
    const node = nodes[from];
    if (parent) node.parent = to;
    else if (!node.refs.includes(to)) node.refs.push(to);
  }
  if (!nodes.length || !nodes.some(node => node.refs.length)) {
    console.warn("No Range references found; keeping the committed graph.");
    return;
  }
  writeFileSync(join(generated, "view-graph.json"), JSON.stringify(nodes) + "\n");
}

if (process.argv.includes("--view-only")) {
  generateRangeGraph(compilerPath());
} else {
  copyColors();
  const compiler = generateRoles();
  // Standalone Website builds use the checked-in relationship snapshot.
  if (existsSync(join(source, "Range/Core/Math.range"))) {
    const numbers = readNumericGraph(join(source, "Range"));
    writeFileSync(join(generated, "numeric-graph.json"), JSON.stringify(numbers, null, 2) + "\n");
  }
  generateSnippetRoles(compiler);
  generateLexed(compiler);
}
