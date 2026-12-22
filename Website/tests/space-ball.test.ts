import { expect, test } from "bun:test";
import { circlePath } from "../src/lib/space-ball";

// The middle of a clockwise small arc from (0, 0) to (dx, dy), per the SVG spec.
function middle(r: number, dx: number, dy: number) {
  const chord = Math.hypot(dx, dy);
  const height = Math.sqrt(Math.max(0, r * r - chord * chord / 4));
  return [dx / 2 - height * dy / chord, dy / 2 + height * dx / chord];
}

test("a circle keeps its middle and its size whatever its digits round to", () => {
  for (let radius = 1; radius < 420; radius += 0.137) {
    const path = circlePath(201, 517.3333, radius);
    const [x, y] = path.match(/^M(\S+) ([\d.]+)a/)!.slice(1).map(Number);
    const arcs = [...path.matchAll(/a(\S+) \S+ 0 0 1 (\S+) (-?[\d.]+)/g)].map((arc) => arc.slice(1).map(Number));
    expect(arcs).toHaveLength(4);
    let at = [x, y];
    for (const [r, dx, dy] of arcs) {
      const [mx, my] = middle(r, dx, dy);
      expect(Math.abs(at[0] + mx - 201)).toBeLessThan(0.02);
      expect(Math.abs(at[1] + my - 517.3333)).toBeLessThan(0.02);
      expect(Math.abs(r - radius)).toBeLessThan(0.006);
      at = [at[0] + dx, at[1] + dy];
    }
  }
});
