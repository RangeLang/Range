import { expect, test } from "bun:test";
import { directionOnset, linePosition, lineRestart, openingLine, returningLine } from "../src/lib/intro/line";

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

test("Direction stays in the rests after Value across reentry and late arrivals", () => {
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

test("the phrase comes back on the triangle's cycle wherever it is struck", () => {
  for (let tick = 0; tick < 48; tick++) {
    const start = lineRestart(tick, 12);
    expect(start % 12).toBe(0);
    // Value, half a cycle in, never crowds the strike or leaves it hanging.
    expect(start + 6 - tick).toBeGreaterThanOrEqual(3);
    expect(start + 6 - tick).toBeLessThanOrEqual(14);
  }
});
