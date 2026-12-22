import { expect, test } from "bun:test";
import { readNumericGraph } from "../scripts/numeric-graph";
import graph from "../src/lib/generated/numeric-graph.json";
import { layoutNumericGraph } from "../src/lib/intro/numeric-graph";

test("the numeric graph agrees with the Range types, macros and Math bodies", () => {
  expect(readNumericGraph()).toEqual(graph);
  expect(graph.types).toContainEqual({ name: "Float", macro: "@float" });
  expect(graph.uses.filter(u => u.name === "Math.clamp")).toEqual([
    { name: "Math.clamp", op: "<", count: 1 },
    { name: "Math.clamp", op: ">", count: 2 },
  ]);
});

test("the solver separates labels and rounds both ends of every branch", () => {
  const { nodes, links, attachments, shared, routes } = layoutNumericGraph();
  for (const [i, a] of nodes.entries()) {
    for (const b of nodes.slice(i + 1)) {
      expect(Math.abs(a.y - b.y) >= 54 || Math.abs(a.x - b.x) > a.half + b.half).toBe(true);
    }
  }
  for (const d of [...attachments, ...shared, ...routes]) {
    expect(d).not.toMatch(/NaN|Infinity/);
    expect(d.match(/Q/g)?.length ?? 0).toBe(d.includes("V") ? 2 : 0);
  }
  expect(links.filter(l => l.from.rank === 1)).toHaveLength(2 * graph.operators.length);
  expect(routes).toHaveLength(2 * graph.uses.length);
});

test("more uses pull a consumer closer without moving labels onto the shared fork", () => {
  const distance = (count: number) => {
    const { nodes } = layoutNumericGraph({
      ...graph, uses: graph.uses.map(u => u.name === "Math.add" ? { ...u, count } : u),
    });
    const add = nodes.find(n => n.name === "Math.add")!;
    const plus = nodes.find(n => n.name === "+")!;
    return Math.hypot(add.x - plus.x, add.y - plus.y);
  };
  expect(distance(4)).toBeLessThan(distance(1));
});
