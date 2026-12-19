// The processor section's code. Before the processor a strip is only
// characters. After it, the same code is words (the compiler's tokens,
// `compiler --lexed`, generated/lexed.json), each in the colour of what it is
// (the compiler's roles, range-highlight.ts), and then one file of lines.

import lexed from "$lib/generated/lexed.json";
import { codePieces, type CodePieceName } from "$lib/code-pieces";
import { highlightPiece } from "$lib/range-highlight";
import type { CodeLine } from "$lib/components/CodePiece.svelte";
import type { StripName } from "$lib/black-hole-strip";

export type Word = { text: string; role?: string; declaration?: boolean; depth?: number };

const sources: Record<StripName, CodePieceName[]> = {
  math: ["holeMath", "holeInterval", "directionToday", "colorToday"],
  ml: ["holeMl"],
  view: ["holeView"],
};

// A piece's words: the compiler's tokens, each with the role its first
// character has in the highlighted source.
function wordsOf(name: CodePieceName): Word[] {
  const bytes = new TextEncoder().encode(codePieces[name].source);
  const decoder = new TextDecoder();
  const looks = highlightPiece(name)
    .flatMap((line) => line.tokens)
    .filter((token) => token.role !== "comment")
    .flatMap((token) => [...token.text].filter((ch) => ch.trim()).map(() => token));
  let at = 0;
  let end = 0;
  const words: Word[] = [];
  const tokens = (lexed as unknown as Record<string, [number, number, string][]>)[name] ?? [];
  for (const [offset, length] of tokens) {
    // --lexed also reports expressions inside interpolated strings. The
    // enclosing token already contains those bytes and consumed their roles.
    if (offset < end) continue;
    end = offset + length;
    const text = decoder.decode(bytes.subarray(offset, offset + length));
    const look = looks[at];
    at += [...text].filter((ch) => ch.trim()).length;
    words.push({ text, role: look?.role, declaration: look?.declaration, depth: look?.depth });
  }
  return words;
}

export const processorStrips: Record<StripName, Word[]> = {
  math: sources.math.flatMap(wordsOf),
  ml: sources.ml.flatMap(wordsOf),
  view: sources.view.flatMap(wordsOf),
};

// The three strips' code as one file, a blank line between pieces.
export const processorFile: CodeLine[] = [...sources.math, ...sources.ml, ...sources.view]
  .flatMap((name) => [...highlightPiece(name), { indent: 0, tokens: [] }]);
