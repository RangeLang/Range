// The processor section's code. Before the processor a strip is only
// characters. After it, the same code is words, each in the colour of what it is
// (the compiler's roles, range-highlight.ts), and then one file of lines.

import type { CodePieceName } from "$lib/code-pieces";
import { highlightPiece } from "$lib/range-highlight";
import type { CodeLine } from "$lib/components/CodePiece.svelte";
import type { StripName } from "$lib/black-hole-strip";

export type Word = { text: string; role?: string; declaration?: boolean; depth?: number };

const sources: Record<StripName, CodePieceName[]> = {
  math: ["holeMath", "holeInterval", "directionToday", "colorToday"],
  ml: ["holeMl"],
  view: ["holeView"],
};

// A piece's words, without its spaces and comments.
function wordsOf(name: CodePieceName): Word[] {
  return highlightPiece(name)
    .flatMap((line) => line.tokens)
    .filter((token) => token.role !== "comment" && token.text.trim())
    .map(({ text, role, declaration, depth }) => ({ text, role, declaration, depth }));
}

export const processorStrips: Record<StripName, Word[]> = {
  math: sources.math.flatMap(wordsOf),
  ml: sources.ml.flatMap(wordsOf),
  view: sources.view.flatMap(wordsOf),
};

// The three strips' code as one file, a blank line between pieces.
export const processorFile: CodeLine[] = [...sources.math, ...sources.ml, ...sources.view]
  .flatMap((name) => [...highlightPiece(name), { indent: 0, tokens: [] }]);
