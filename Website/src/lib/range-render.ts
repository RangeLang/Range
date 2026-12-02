// The site's one Range highlighter for code blocks (RangeCode, CodeBlock,
// design knots, the Codability sheet, the syntax figures). Each snippet's
// roles come from the compiler (`compiler --roles`), gathered at build time
// by scripts/generate-code-roles.ts into src/lib/generated/snippet-roles.json,
// and the colours from the shared table (src/lib/generated/colors.json, a
// copy of Editor/Highlighting/colors.json).
//
// A snippet is found by a hash of its text with the whitespace removed, and
// its roles are stored as the sequence of tokens in order, so a snippet that
// a component re-indents still matches. A snippet the build did not see (or
// whose tokens no longer line up) falls back to a plain rendering with only
// comments, strings and keywords marked.

import snippetRoles from "$lib/generated/snippet-roles.json";
import colors from "$lib/generated/colors.json";

type StoredToken = [text: string, role: string, modifier?: string, depth?: string | number];
type Tone = { oklch: string; hex: string };
type RoleStyle = { use: Tone; declaration: Tone; weight: number; declarationWeight: number; italic: boolean };
const table = colors.web.roles as Record<string, RoleStyle>;

// The CSS variables a token reads: its role's use colour and weight, or,
// for a name being declared, the palette's colour and weight for its
// declaration depth (0 at the top level, 1 inside one declaration, 2 and
// deeper share the last).
export function roleVariables(role: string, declaration = false, depth = 0) {
  const key = role in table ? role : "plain";
  if (declaration) {
    const level = Math.max(0, Math.min(2, Math.floor(Number(depth) || 0)));
    return `--token-color: var(--declared-${level}); font-weight: var(--declared-${level}-weight); font-style: var(--role-${key}-style)`;
  }
  return `--token-color: var(--role-${key}); font-weight: var(--role-${key}-weight); font-style: var(--role-${key}-style)`;
}
const stored = snippetRoles as Record<string, StoredToken[]>;

// The same hash the generator uses: FNV-1a over the text without whitespace.
export function snippetKey(source: string) {
  let hash = 0x811c9dc5;
  for (const character of source.replace(/\s+/g, "")) {
    hash ^= character.codePointAt(0) ?? 0;
    hash = Math.imul(hash, 0x01000193) >>> 0;
  }
  return hash.toString(16).padStart(8, "0");
}

// The web palettes in the shared table: "web" for code on the white page and
// any other web* palette (e.g. "webPanel" for the #F2F5F9 code panels), each
// computed for its own background.
type Palette = {
  background: string;
  roles: Record<string, RoleStyle>;
  declared?: { colour: Tone; weight: number }[];
};
const palettes = Object.entries(colors as unknown as Record<string, Palette>)
  .filter(([name, palette]) => name.startsWith("web") && palette?.roles);

// One palette's CSS custom properties: the background (--code-background)
// and for every role the use colour and weight (--role-X, --role-X-weight),
// the declaration colour and weight (--role-X-declaration,
// --role-X-declaration-weight) and the slant. Colours are hex here; the oklch
// values follow in an @supports block.
function paletteVariables(palette: Palette) {
  const declared = (palette.declared ?? []).map((level, depth) =>
    `--declared-${depth}: ${level.colour.hex}; --declared-${depth}-weight: ${level.weight};`);
  return [`--code-background: ${palette.background};`, ...declared, ...Object.entries(palette.roles).map(([key, value]) => [
    `--role-${key}: ${value.use.hex};`,
    `--role-${key}-weight: ${value.weight};`,
    `--role-${key}-declaration: ${value.declaration.hex};`,
    `--role-${key}-declaration-weight: ${value.declarationWeight};`,
    `--role-${key}-style: ${value.italic ? "italic" : "normal"};`,
  ].join(" "))].join(" ");
}

function paletteOklch(palette: Palette) {
  return (palette.declared ?? []).map((level, depth) => `--declared-${depth}: ${level.colour.oklch};`).join(" ") + " " + Object.entries(palette.roles)
    .map(([key, value]) => `--role-${key}: ${value.use.oklch}; --role-${key}-declaration: ${value.declaration.oklch};`)
    .join(" ");
}

// A stylesheet giving every palette a scope: code takes the palette of the
// nearest ancestor with data-code-palette="<name>" (a container sets its
// background from --code-background), and "web" is also the page default.
// Each colour is set twice: its hex first, then, where the browser has
// oklch, the oklch value. (A custom property keeps whatever it is given,
// valid or not, so the fallback lives in @supports.)
export const rangeRoleStylesheet = palettes.map(([name, palette]) => {
  const scope = name === "web" ? `:root, [data-code-palette="web"]` : `[data-code-palette="${name}"]`;
  return `${scope} { ${paletteVariables(palette)} }\n@supports (color: oklch(0 0 0)) { ${scope} { ${paletteOklch(palette)} } }`;
}).join("\n");

export function escapeHtml(value: unknown): string {
  return String(value)
    .replaceAll("&", "&amp;")
    .replaceAll("<", "&lt;")
    .replaceAll(">", "&gt;")
    .replaceAll('"', "&quot;")
    .replaceAll("'", "&#39;");
}

function span(text: string, role: string, extra = "", declaration = false, depth = 0) {
  const key = role in table ? role : "plain";
  return `<span class="token ${key}${declaration ? ` declaration depth-${Math.min(2, depth)}` : ""}"${extra} style="${roleVariables(key, declaration, depth)}; color: var(--token-color)">${escapeHtml(text)}</span>`;
}

// Comments between tokens: from // to the end of the line.
function gap(text: string) {
  return text.replace(/\/\/[^\n]*/g, "\u0000$&\u0000").split("\u0000")
    .map((part) => (part.startsWith("//") ? span(part, "comment") : escapeHtml(part)))
    .join("");
}

const fallbackKeywords = new Set([
  "let", "state", "binding", "derived", "return", "enum", "case", "function",
  "construct", "switch", "if", "else", "for", "in", "import", "macro",
]);

function fallback(source: string, indexedKeywords: ReadonlySet<string>) {
  let keywordIndex = 0;
  return source.replace(/(\/\/[^\n]*)|("(?:\\.|[^"\\])*")|\b([A-Za-z_]\w*)\b|([^"/A-Za-z_]+|\/)/g,
    (whole, comment, string, word) => {
      if (comment) return span(comment, "comment");
      if (string) return span(string, "string");
      if (word && fallbackKeywords.has(word)) {
        const index = indexedKeywords.has(word) ? ` data-keyword-index="${keywordIndex++}"` : "";
        return span(word, "keyword", index);
      }
      return escapeHtml(whole);
    });
}

// Highlighted HTML for a Range snippet. Keywords listed in
// `indexedKeywords` carry data-keyword-index (the design-knot figure animates
// them in order).
export function renderRange(source: string, indexedKeywords: ReadonlySet<string> = new Set()): string {
  const tokens = stored[snippetKey(source)];
  if (!tokens) return fallback(source, indexedKeywords);
  let output = "";
  let cursor = 0;
  let keywordIndex = 0;
  for (const [text, role, modifier, depth] of tokens) {
    const at = source.indexOf(text, cursor);
    // The stored tokens must line up with this text, separated only by
    // whitespace or comments; otherwise render the plain fallback.
    if (at < 0 || source.slice(cursor, at).replace(/\/\/[^\n]*/g, "").trim()) {
      return fallback(source, indexedKeywords);
    }
    output += gap(source.slice(cursor, at));
    const index = role === "keyword" && indexedKeywords.has(text) ? ` data-keyword-index="${keywordIndex++}"` : "";
    output += span(text, role, index, modifier === "declaration", Number(depth ?? 0));
    cursor = at + text.length;
  }
  return output + gap(source.slice(cursor));
}
