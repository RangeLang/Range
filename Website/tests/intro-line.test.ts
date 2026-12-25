import { expect, test } from "bun:test";
import { directionOnset, linePosition, openingLine, returningLine } from "../src/lib/intro/line";

test("the opening line crosses both silent beats without stopping or snapping", () => {
  expect(openingLine).toEqual([1, 0, 2, 0]);
  expect(Array.from({ length: 9 }, (_, i) => linePosition(openingLine, i / 2)))
    .toEqual([0, 0.25, 0.5, 0.75, 1, 0.75, 0.5, 0.25, 0]);
});

test("the return follows each strike, the Identity echo and the two closing rests", () => {
  expect(returningLine).toEqual([1, 2, 0, 1, 1, 2, 0, 0]);
  expect(linePosition(returningLine, -0.05)).toBe(0);
  expect(linePosition(returningLine, 3.5)).toBe(0);
  expect(linePosition(returningLine, 6)).toBeCloseTo(2 / 3);
  expect(linePosition(returningLine, 7)).toBeCloseTo(1 / 3);
  for (const phrase of [openingLine, returningLine]) {
    for (let beat = 0; beat <= 2 * phrase.length; beat++) {
      const note = phrase[beat % phrase.length];
      if (note) expect(linePosition(phrase, beat)).toBe(note - 1);
      expect(linePosition(phrase, beat - 0.0001)).toBeCloseTo(linePosition(phrase, beat), 3);
    }
  }
});

test("Direction stays in the rests after Value wherever the count begins", () => {
  const lineTicks = 6;
  const ticks = Array.from({ length: 144 }, (_, tick) => tick);
  for (let start = 0; start < 48; start++) {
    const hits = ticks.filter(tick => directionOnset(tick - start, lineTicks));
    expect(hits.slice(0, 4)).toEqual([12, 36, 60, 84].map(offset => start + offset));
    for (const hit of hits) {
      const beat = (hit - start) / lineTicks % returningLine.length;
      expect(returningLine[beat - 1]).toBe(2);
      expect(returningLine[beat]).toBe(0);
    }
  }
  expect(ticks.slice(37).filter(tick => directionOnset(tick, lineTicks))).toEqual([60, 84, 108, 132]);
});

test("the clock begins anew with the line, so its first pair closes before the next opens", async () => {
  // Counted from the first tick, each 1 opens a pair, its echo does not, and each 2 closes it.
  const seen = Array.from({ length: 8 }, (_, beat) => beat).filter(beat => returningLine[beat] !== 0)
    .map(beat => returningLine[beat] === 2 ? "close" : returningLine[beat - 1] === 1 ? "echo" : "open");
  expect(seen).toEqual(["open", "close", "open", "echo", "close"]);

  const song = await Bun.file(new URL("../src/lib/intro/song.svelte.ts", import.meta.url)).text();
  // Out of Thing the one clock begins again, for every voice; the line has no start of its own.
  expect(song).toMatch(/if \(exitingThing && playing && audioEnabled\) beginClock\(\);/);
  const begin = song.slice(song.indexOf("function beginClock()"), song.indexOf("function startRhythm()"));
  for (const line of ["clearTimeout(loopTimer)", "step = -1;", "rhythmTick = 0;", "functionStartTick = undefined;", "playStep();"]) {
    expect(begin).toContain(line);
  }
  const step = song.slice(song.indexOf("function playStep()"), song.indexOf("function beginClock()"));
  expect(step).toContain("const lineTick = rhythmTick - 1;");
  expect(step).toContain("stepMacroTracks(rhythmTick);");
});
