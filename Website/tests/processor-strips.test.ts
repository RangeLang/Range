import { expect, test } from "bun:test";
import { strips, type StripName } from "../src/lib/black-hole-strip";
import { processorStrips } from "../src/lib/processor-strips";

test("the processor reads each character of the black hole strips exactly once", () => {
  for (const name of Object.keys(strips) as StripName[]) {
    const glyphs = strips[name].map(({ ch }) => ch).join("");
    const words = processorStrips[name].map(({ text }) => text).join("");
    expect(words.replace(/\s/g, "")).toBe(glyphs.replace(/\s/g, ""));
  }
});

test("the processor preserves declaration roles, including after string interpolation", () => {
  const declarations = (name: StripName) => processorStrips[name]
    .filter(word => word.declaration)
    .map(word => word.text);
  expect(declarations("view")).toContain("Plane");
  expect(declarations("view")).toContain("keeping");
  expect(declarations("math")).toEqual(expect.arrayContaining([
    "Interval", "element", "Direction", "north", "east", "south", "west", "Color", "alpha",
  ]));
});
