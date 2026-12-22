import { expect, test } from "bun:test";
import colors from "../src/lib/generated/colors.json";
import roles from "../src/lib/generated/code-roles.json";
import terminal from "../src/lib/try/Mandelbrot.range?raw";
import { createMandelbrotGlide, mandelbrotRise } from "../src/lib/audio/mandelbrot";
import { advanceHue, hueMix } from "../src/lib/try/mandelbrot";

test("the palette tracks the choir's eased destination and pitch glide", () => {
  const glide = createMandelbrotGlide();
  const first = glide(0.35, 0.65);
  expect(first.target).toBeCloseTo(1 - Math.exp(-1), 10);
  expect(first.pitch).toBe(0);
  const second = glide(0, 1.4);
  expect(second.pitch).toBeCloseTo(first.target * (1 - Math.exp(-1)), 10);
  expect(second.target).toBeLessThan(first.target);
  expect(glide(0, 1.4).pitch).toBeLessThan(second.pitch);
});

test("higher pitches speed up full rotations while preserving the opening palette", () => {
  expect(advanceHue(0, 2, 0, 1)).toBe(0);
  expect(advanceHue(330, 0, 1, 1)).toBe(330);
  expect(advanceHue(330, 1, 1, 1)).toBe(15);
  expect(advanceHue(330, 1, 0, 1)).toBe(0);
  expect(advanceHue(0, 1, 1, 0)).toBe(12);
  expect(advanceHue(0, 1, 1, 1)).toBe(45);
  expect(advanceHue(0, 1, 0.5, 1)).toBeLessThan(45);
  expect(hueMix(0.12)).toBe(0);
  expect(hueMix(0.87)).toBe(1);
});

test("the Mandelbrot music keeps its original fade", () => {
  expect(mandelbrotRise(0)).toBe(0);
  expect(mandelbrotRise(0.5)).toBeCloseTo(1 / 3);
  expect(mandelbrotRise(1)).toBe(1);
  for (let i = 0; i <= 100; i++) {
    const distance = i / 100;
    expect(mandelbrotRise(distance)).toBeCloseTo((2 ** (-2 * (1 - distance)) - 0.25) / 0.75, 12);
  }
});

test("the terminal palette groups macro markers with their names and keywords together", () => {
  const lines = terminal.split("\n");
  const tokens = roles.mandelbrot.map(([line, col, length, role]) => ({
    text: lines[Number(line) - 1]!.slice(Number(col) - 1, Number(col) - 1 + Number(length)), role,
  }));
  expect(tokens.filter(t => t.text === "@" || t.text === "extern" || t.text === "main")
    .map(t => t.role)).toEqual(Array(6).fill("decorator"));
  for (const word of ["let", "state"]) {
    expect(new Set(tokens.filter(t => t.text === word).map(t => t.role))).toEqual(new Set(["keyword"]));
  }
  const chroma = (tone: string) => Number(tone.split(" ")[1]);
  const { roles: palette, declared } = colors.web;
  for (const role of [palette.comment, palette.punctuation, palette.variable, palette.label, palette.plain]) {
    expect(chroma(role.use.oklch)).toBeLessThan(0.07);
  }
  for (const role of [palette.keyword, palette.decorator, palette.property, palette.type]) {
    expect(chroma(role.use.oklch)).toBeGreaterThan(0.07);
  }
  expect(declared.every(level => chroma(level.colour.oklch) > 0.07)).toBe(true);
});
