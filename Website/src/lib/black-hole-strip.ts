// A strip (`strips`) is what is seen: a loop of today's Range, its code whole
// and in order, its end joined to its start with the same space as anywhere
// else in it, so nothing shows where it closes.
import { highlightPiece } from "$lib/range-highlight";
import type { CodePieceName } from "$lib/code-pieces";

export type StripGlyph = {
  ch: string;
  role?: string;
  declaration?: boolean;
  depth?: number;
  side: number; // -1 leaves the entire strip unaccented
};

const mathSources: CodePieceName[] = ["holeMath", "holeInterval", "directionToday", "colorToday"];
const viewSources: CodePieceName[] = ["holeView"];
const mlSources: CodePieceName[] = ["holeMl"];

type Chunk = { glyphs: Omit<StripGlyph, "side">[] };

// Chunks: runs of lines that each start with a declaration (a macro line is
// kept with the declaration it marks), flattened, words kept whole.
function chunks(sources: CodePieceName[]): Chunk[] {
  const result: Chunk[] = [];
  for (const name of sources) {
    let current: Chunk | undefined;
    let pendingMacro: Chunk["glyphs"] = [];
    for (const line of highlightPiece(name)) {
      const tokens = line.tokens.filter((token) => token.text.trim() !== "");
      if (tokens.length === 0) continue;
      const glyphs: Chunk["glyphs"] = [];
      line.tokens.forEach((token, index) => {
        const text = index === 0 ? token.text.trimStart() : token.text;
        [...text].forEach((ch) => glyphs.push({
          ch,
          role: token.role,
          declaration: token.declaration,
          depth: token.depth,
        }));
      });
      const startsDeclaration = tokens.some((token) => token.declaration) && !tokens[0].text.startsWith("}");
      const macroOnly = tokens.length <= 2 && tokens[0].text.startsWith("@");
      if (macroOnly) {
        pendingMacro = [...pendingMacro, ...glyphs, { ch: " " }];
        continue;
      }
      if (startsDeclaration || !current) {
        current = { glyphs: [...pendingMacro, ...glyphs] };
        pendingMacro = [];
        result.push(current);
      } else {
        current.glyphs.push({ ch: " " }, ...glyphs);
      }
    }
  }
  return result;
}

// Every chunk once, two spaces after each, the last one too: there the loop
// starts again.
function loop(sources: CodePieceName[]): StripGlyph[] {
  const glyphs: StripGlyph[] = [];
  for (const chunk of chunks(sources)) {
    for (const glyph of chunk.glyphs) glyphs.push({ ...glyph, side: -1 });
    glyphs.push({ ch: " ", side: -1 }, { ch: " ", side: -1 });
  }
  return glyphs;
}

export type StripName = "math" | "view" | "ml";
export const strips: Record<StripName, StripGlyph[]> = {
  math: loop(mathSources),
  view: loop(viewSources),
  ml: loop(mlSources),
};
