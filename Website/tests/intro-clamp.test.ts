import { expect, test } from "bun:test";
import { RANGE_RHYTHM_SUBDIVISION_MS } from "../src/lib/audio/sound-manager";
import { clampEntrance, clampFrame } from "../src/lib/intro/clamp";
import { returningLine } from "../src/lib/intro/line";

const lineTicks = 6;
const frame = (tick: number) => clampFrame(tick, lineTicks);

test("each phrase plays one call, keeping both long calls between short ones", () => {
  expect(returningLine.slice(0, 2)).toEqual([1, 2]);
  const inputs = [-3, 7, 12, -3, 7, 12, -3, 7, 12];
  for (const [call, value] of inputs.entries()) {
    const start = call * 48;
    expect(frame(start).example).toEqual({ value, low: 0, high: 10 });
    const hits = [];
    for (let tick = 0; tick < 48; tick++) {
      const view = frame(start + tick);
      if (!view.strike) continue;
      expect(view.strike).toBe(view.steps[view.activeStep]);
      expect(view.landed).toBe(view.strike.returns !== undefined);
      hits.push([tick * RANGE_RHYTHM_SUBDIVISION_MS, view.strike.returns ?? "check"]);
    }
    expect(hits).toEqual(value === -3
      ? [[0, "check"], [300, "check"], [600, 0]]
      : [[0, "check"], [300, "check"], [600, "check"], [900, value === 7 ? 7 : 10]]);
  }
});

test("the short call strikes its three steps and returns low without testing high", () => {
  expect(frame(0).steps.map(step => step.line)).toEqual([0, 1, 1]);
  expect(frame(0).strike).toMatchObject({ line: 0, part: "condition", holds: false });
  expect(frame(2).strike).toMatchObject({ line: 1, part: "condition", holds: true });
  expect(frame(4).strike).toMatchObject({ line: 1, part: "outcome", returns: 0 });
  expect(frame(6).activeStep).toBe(-1);
  expect(frame(6).landed).toBe(true);
  expect(frame(54).strike?.part).toBe("whole");
  expect(frame(102).strike?.part).toBe("outcome");
});

test("late entry waits for a complete group and reentry can start on tick zero", () => {
  for (let arrival = 0; arrival < 48; arrival++) {
    let tick = arrival;
    while (tick < arrival + 48 && clampEntrance(tick, lineTicks) === undefined) tick++;
    const start = clampEntrance(tick, lineTicks);
    expect(start).toBe(Math.ceil(arrival / 48) * 48);
    expect(frame(tick - start!).strike !== undefined).toBe(tick === start);
  }
  expect(clampEntrance(0, lineTicks)).toBe(0);
});
