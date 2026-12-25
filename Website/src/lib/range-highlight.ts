// Highlights the intro's code pieces from one source of truth: what the
// compiler says every token is (beside the app's samples, and for the page's
// own pieces in src/lib/generated/code-roles.json, made by
// scripts/generate-code-roles.ts), with the colours, weights and italics
// `range colors` gives (in src/lib/generated/colors.json, by the same script,
// and set on :root by rangeRoleStylesheet in range-render.ts). Comments are
// not tokens: text between tokens that starts with // is a comment.

import { codePieces, type CodePieceName, type CodePieceSource } from "$lib/code-pieces";
import generated from "$lib/generated/code-roles.json";
import colors from "$lib/generated/colors.json";
import type { CodeLine, CodeToken } from "$lib/components/CodePiece.svelte";

type Role = [number, number, number, string, string?, number?];
const table = colors.web.roles as Record<string, unknown>;

// The colour key a role is shown with (modifiers such as "declaration" share
// their role's colour in the table).
export function roleKey(role: string) {
  return role in table ? role : "plain";
}

function rolesFor(name: CodePieceName): Role[] {
  const piece: CodePieceSource = codePieces[name];
  if (piece.roles === undefined) return (generated as unknown as Record<string, Role[]>)[name] ?? [];
  const lines = piece.source.split("\n").map((line) => new TextEncoder().encode(line));
  return piece.roles.trim().split("\n").map((row) => {
    const [line, column, length, role, modifier, depth] = row.split(" ");
    // Range counts bytes, the page characters.
    const characters = (bytes: number) => new TextDecoder().decode(lines[Number(line) - 1]!.subarray(0, bytes)).length;
    const start = characters(Number(column) - 1);
    const end = characters(Number(column) - 1 + Number(length));
    return [Number(line), start + 1, end - start, role!, modifier, Number(depth ?? 0)];
  });
}

// One line's tokens, from the roles: each role's span in its colour; the
// text between roles is plain (or a comment, from // on).
function lineTokens(text: string, lineNumber: number, roles: Role[]): CodeToken[] {
  const tokens: CodeToken[] = [];
  let cursor = 0;
  const gap = (to: number) => {
    if (to <= cursor) return;
    const between = text.slice(cursor, to);
    const comment = between.indexOf("//");
    if (comment >= 0) {
      if (comment > 0) tokens.push({ text: between.slice(0, comment), kind: "plain" });
      tokens.push({ text: between.slice(comment), kind: "plain", role: "comment" });
    } else {
      tokens.push({ text: between, kind: "plain" });
    }
    cursor = to;
  };
  for (const [line, column, length, role, modifier, depth] of roles) {
    if (line !== lineNumber) continue;
    const start = column - 1;
    if (start < cursor) continue;
    gap(start);
    tokens.push({
      text: text.slice(start, start + length),
      kind: "plain",
      role: roleKey(role),
      declaration: modifier === "declaration" || undefined,
      depth: modifier === "declaration" ? depth ?? 0 : undefined,
    });
    cursor = start + length;
  }
  gap(text.length);
  return tokens;
}

// A piece's lines, ready for CodePiece, each token carrying its role.
export function highlightPiece(name: CodePieceName): CodeLine[] {
  const roles = rolesFor(name);
  return codePieces[name].source.split("\n").map((line, index) => {
    const indent = line.length - line.trimStart().length;
    const tokens = lineTokens(line, index + 1, roles);
    // Drop the leading indentation (CodePiece draws it).
    let skip = indent;
    const trimmed: CodeToken[] = [];
    for (const token of tokens) {
      if (skip >= token.text.length) { skip -= token.text.length; continue; }
      trimmed.push(skip ? { ...token, text: token.text.slice(skip) } : token);
      skip = 0;
    }
    return { indent, tokens: trimmed };
  });
}

// Splits a line's tokens at character ranges and tags each piece with the
// part of the line it belongs to (a condition, its outcome, or the whole
// return), so the stepping can light parts while the roles keep colour.
export type LinePart = "condition" | "outcome" | "whole";

export function clampLineParts(text: string): { start: number; end: number; part: LinePart }[] {
  if (text.startsWith("return")) return [{ start: 0, end: text.length, part: "whole" }];
  if (text.startsWith("if ")) {
    const open = text.indexOf(" {");
    const close = text.lastIndexOf(" }");
    return [
      { start: 0, end: open, part: "condition" },
      { start: open + 3, end: close, part: "outcome" },
    ];
  }
  const arrow = text.indexOf(" -> ");
  if (arrow >= 0) {
    return [
      { start: 0, end: arrow, part: "condition" },
      { start: arrow + 4, end: text.length, part: "outcome" },
    ];
  }
  return [];
}

export function tagParts(
  tokens: CodeToken[],
  ranges: { start: number; end: number; part: LinePart }[],
): (CodeToken & { part?: LinePart })[] {
  const cuts = new Set<number>();
  for (const range of ranges) { cuts.add(range.start); cuts.add(range.end); }
  const out: (CodeToken & { part?: LinePart })[] = [];
  let offset = 0;
  for (const token of tokens) {
    let piece = token.text;
    let pieceStart = offset;
    const inner = [...cuts].filter((cut) => cut > offset && cut < offset + token.text.length).sort((a, b) => a - b);
    for (const cut of [...inner, offset + token.text.length]) {
      const text = piece.slice(0, cut - pieceStart);
      piece = piece.slice(cut - pieceStart);
      const part = ranges.find((range) => pieceStart >= range.start && pieceStart < range.end)?.part;
      if (text) out.push({ ...token, text, part });
      pieceStart = cut;
    }
    offset += token.text.length;
  }
  return out;
}

// A stepped line in the three looks of a stepped piece: unreached grey,
// lit (fade 1, the role colours), or fading toward the grey (fade 1 to 0).
export function steppedLine(line: CodeLine, fade: number): CodeLine {
  const lit = fade > 0.001;
  return {
    ...line,
    dim: true,
    partial: true,
    tokens: line.tokens.map((token) => ({
      ...token,
      lit,
      fade: lit ? Math.min(1, fade) : undefined,
    })),
  };
}

// How lit a code highlight is, `since` seconds after its trigger (the beat,
// the strum crossing it, the step of the call): full colour at the trigger
// itself, with no rise, then only easing out (fast at first, then slow).
// The fade is fitted to the space it has: it always runs its whole curve and
// reaches the unreached grey by `finish` of the `interval` to the next
// trigger that relights or resets it, however short that is, so it never
// snaps; on a long interval it is capped at `longest` seconds.
export function triggerFade(since: number, interval: number, finish = 0.8, longest = 3) {
  if (!(since >= 0)) return 0;
  const t = since / Math.min(interval * finish, longest);
  return t >= 1 ? 0 : (1 - t) ** 2;
}
