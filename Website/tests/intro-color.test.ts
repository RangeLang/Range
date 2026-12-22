import { expect, test } from "bun:test";
import { colorDriftCents, colorPresence, thingWindow } from "../src/lib/intro/color-drift";

test("Thing fades at both edges, clearing on exit and returning on reverse scroll", () => {
  const positions = [660, 600, 500, 270, 40, -60, -90];
  const curve = positions.map(top => thingWindow(top, top + 60, 600));
  expect(curve).toEqual([0, 0, 0.5, 1, 0.5, 0, 0]);
  expect(positions.reverse().map(top => thingWindow(top, top + 60, 600))).toEqual(curve.reverse());
  expect(thingWindow(100, 100, 600)).toBe(0);
});

test("the four Color voices keep a centred chord and release the quiet window", () => {
  expect(colorDriftCents).toEqual([-4, 7, -7, 4]);
  expect(colorDriftCents.reduce<number>((sum, cents) => sum + cents, 0)).toBe(0);
  expect(colorPresence(0, 1)).toBe(0.28);
  expect(colorPresence(0, 0)).toBe(0);
  for (const normal of [0.1, 0.5, 1]) expect(colorPresence(normal, 0)).toBe(normal);
  expect(colorPresence(1, 1)).toBe(1);
});
