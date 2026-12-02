// The black hole's strip: one closed loop of today's Range code that is also
// the song's score. Each side of the walk (song-walk.ts) owns a stretch
// of the strip, STEP_GLYPHS glyphs per walk step, so one turn of the loop is
// one period of the walk; every stretch starts with a declaration.

import { highlightPiece } from "$lib/range-highlight";
import { walkLoop } from "$lib/audio/song-walk";
import type { CodePieceName } from "$lib/code-pieces";

// Glyphs the strip moves per walk step (3 triangle beats).
export const STEP_GLYPHS = 36;

export type StripGlyph = {
  ch: string;
  role?: string;
  declaration?: boolean;
  depth?: number;
  side: number; // which side of the walk loop owns this glyph
  pin: boolean; // the first glyph of a declared name: a pin of the music box
};

// The real code each strip is made of, in today's spelling. Math is the
// score; View and ML are two more music box tracks on the same clock.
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
        [...text].forEach((ch, at) => glyphs.push({
          ch,
          role: token.role,
          declaration: token.declaration,
          depth: token.depth,
          pin: Boolean(token.declaration) && at === 0,
        }));
      });
      const startsDeclaration = tokens.some((token) => token.declaration) && !tokens[0].text.startsWith("}");
      const macroOnly = tokens.length <= 2 && tokens[0].text.startsWith("@");
      if (macroOnly) {
        pendingMacro = [...pendingMacro, ...glyphs, { ch: " ", pin: false }];
        continue;
      }
      if (startsDeclaration || !current) {
        current = { glyphs: [...pendingMacro, ...glyphs] };
        pendingMacro = [];
        result.push(current);
      } else {
        current.glyphs.push({ ch: " ", pin: false }, ...glyphs);
      }
    }
  }
  return result;
}

function build(): StripGlyph[] {
  const pool = chunks(mathSources);
  const strip: StripGlyph[] = [];
  let next = 0;
  walkLoop.forEach((side, sideIndex) => {
    const length = side.steps * STEP_GLYPHS;
    const start = strip.length;
    let tries = 0;
    // Fill the stretch with whole chunks, in order, skipping one that would
    // overrun it; then pad with spaces up to the boundary.
    while (tries < pool.length) {
      const chunk = pool[next % pool.length];
      const used = strip.length - start;
      const gap = used > 0 ? 2 : 0;
      if (used + gap + chunk.glyphs.length <= length) {
        for (let space = 0; space < gap; space += 1) strip.push({ ch: " ", side: sideIndex, pin: false });
        for (const glyph of chunk.glyphs) strip.push({ ...glyph, side: sideIndex });
        next += 1;
        tries = 0;
      } else {
        next += 1;
        tries += 1;
      }
    }
    while (strip.length - start < length) strip.push({ ch: " ", side: sideIndex, pin: false });
  });
  return strip;
}

export const strip = build();

// A plain loop (View, ML): every chunk once, two spaces apart, padded to a
// whole number of walk steps so it stays locked to the song.
function loop(sources: CodePieceName[]): StripGlyph[] {
  const glyphs: StripGlyph[] = [];
  for (const chunk of chunks(sources)) {
    if (glyphs.length > 0) glyphs.push({ ch: " ", side: -1, pin: false }, { ch: " ", side: -1, pin: false });
    for (const glyph of chunk.glyphs) glyphs.push({ ...glyph, side: -1 });
  }
  glyphs.push({ ch: " ", side: -1, pin: false }, { ch: " ", side: -1, pin: false });
  while (glyphs.length % STEP_GLYPHS !== 0) glyphs.push({ ch: " ", side: -1, pin: false });
  return glyphs;
}

export type StripName = "math" | "view" | "ml";
export const strips: Record<StripName, StripGlyph[]> = {
  math: strip,
  view: loop(viewSources),
  ml: loop(mlSources),
};
