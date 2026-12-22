import { test, expect } from "bun:test";
import { SourceGraph } from "../scripts/range-graph/model";
import { router } from "../scripts/range-graph/routing";
import { layout } from "../scripts/range-graph/layout";
import { entryMacro, graphRoutes, runnerFlow, shortestExit } from "../src/lib/intro/graph-ink.js";
import snapshot from "../src/lib/intro/declarations.json";

test("the Introduction centers the single @main declaration and links it to its Block target", () => {
  const { labels, routes, width, height, focus } = snapshot;
  expect(labels.filter(([name]) => name === "@main")).toHaveLength(1);
  expect(labels[focus].slice(0, 2)).toEqual(["@main", "macro"]);
  expect(labels[focus].slice(2, 4)).toEqual([width / 2, height / 2]);
  expect(labels[focus][5]).toBe(Math.max(...labels.map((n) => Number(n[5]))));
  const nodes = labels.map(([name, kind], id) => ({ name, kind, id }));
  expect(entryMacro(nodes)?.id).toBe(focus);
  expect(width).toBe(height);
  expect(routes.filter(([a]) => a === focus).map(([, b]) => labels[b].slice(0, 2))).toEqual([
    ["Block", "construct"],
  ]);
  const radius = width / 2;
  const inside = (x: number, y: number) => Math.hypot(x - radius, y - radius) <= radius;
  expect(labels.every((n) => inside(Number(n[2]), Number(n[3])))).toBe(true);
  expect(
    routes.every(([a, b, weight, ...points]) => {
      if (!labels[a] || !labels[b] || !weight || points.length % 2) return false;
      let x = Number(labels[a][2]),
        y = Number(labels[a][3]);
      for (let i = 0; i < points.length; i += 2) {
        const u = points[i],
          v = points[i + 1];
        if (!inside(u, v) || (u !== x && v !== y)) return false;
        x = u;
        y = v;
      }
      return y === labels[b][3];
    }),
  ).toBe(true);
});

test("the opening puts Block closest to @main and keeps click with its own macro", () => {
  const { labels, routes, focus } = snapshot;
  function closest(id: number) {
    const [, , x, y] = labels[id];
    const distances = labels.map(([, , u, v], i) =>
      i === id ? Infinity : Math.hypot(Number(u) - Number(x), Number(v) - Number(y)),
    );
    return distances.indexOf(Math.min(...distances));
  }
  const block = routes.find(([a]) => a === focus)![1];
  expect(closest(focus)).toBe(block);
  const [preview, click] = routes.find(([a, b]) => labels[a][0] === "@preview" && labels[b][0] === "click")!;
  expect(closest(click)).toBe(preview);
});

test("the @main macro anchors the disk even when another member has more links", () => {
  const data = ["block", "function", "macro", "construct"].map((kind, i) => ({
    kind,
    name: i % 2 === 0 ? "@main" : "other" + i,
    location: "test:" + i,
    parent: -1,
  }));
  const edges = [0, 2, 3].map((a) => ({ a, b: 1, count: 1, owns: false }));
  const { nodes, width, height } = layout(data, edges);
  expect(nodes.filter((n) => n.hub).map((n) => n.id)).toEqual([2]);
  expect([nodes[2].x, nodes[2].y]).toEqual([width / 2, height / 2]);
});

test("the entry pulse reaches Block before it spreads, including on a slow or reversed scroll", () => {
  const nodes = [0, 0, 0, 0, 1, 2].map((group, id) => ({ id, group, x: 0, half: 10, hub: false }));
  const exits = nodes.map(() => new Map());
  function link(a: number, b: number, side: number) {
    const route = { a, b, length: 100, points: [0, 0, side * 30, 0, 0, 0] };
    exits[a].set(b, route);
    exits[b].set(a, route);
  }
  link(0, 1, 1);
  link(1, 2, -1);
  link(1, 3, 1);
  link(2, 4, -1);
  link(3, 5, 1);
  const flow = runnerFlow(nodes, exits, nodes[0]);
  const paths = () => flow.runners.map(({ from, target }) => [from, target]);
  flow.advance(0, 1, 0);
  expect(paths()).toEqual([[0, 1]]);
  expect(flow.runners[0].distance).toBe(13);
  flow.advance(90, 1, 0.000001);
  expect(paths()).toEqual([]);
  flow.advance(10, 1, 0.2);
  expect(paths()).toEqual([
    [1, 2],
    [1, 3],
  ]);
  flow.advance(100, 1, 0.7);
  expect(paths()).toEqual([
    [2, 4],
    [3, 5],
  ]);
  flow.advance(0, 1, 0);
  expect(paths()).toEqual([[0, 1]]);
  expect(flow.fading).toHaveLength(0);
  flow.advance(90, 1, 1);
  expect(paths()).toEqual([
    [1, 2],
    [1, 3],
  ]);
  flow.reset();
  expect(flow.lit.size).toBe(0);
  flow.advance(0, 1, 0);
  expect(paths()).toEqual([[0, 1]]);
});

test("a split takes the shortest forward route including the bridge into the next cluster", () => {
  const nodes = [0, 0, 0, 1, 2, 3].map((group) => ({ group }));
  const exits = nodes.map(() => new Map<number, { length: number }>());
  function link(a: number, b: number, length: number) {
    exits[a].set(b, { length });
    exits[b].set(a, { length });
  }
  link(0, 1, 4);
  link(1, 2, 1);
  link(0, 2, 9);
  link(2, 3, 3);
  link(0, 4, 10);
  link(0, 5, 1);
  expect(shortestExit(nodes, exits, 0, 5)).toEqual([1, 2, 3]);
  const lit = new Map([[1, 0.5]]);
  expect(shortestExit(nodes, exits, 0, 5, lit)).toEqual([4]);
  lit.set(2, 1);
  expect(shortestExit(nodes, exits, 0, 5, lit)).toEqual([1, 2, 3]);
  expect(shortestExit(nodes, exits, 0, 1)).toEqual([5]);
  expect(shortestExit(nodes, exits, 3, 2)).toEqual([]);
  expect(
    shortestExit(
      nodes.slice(0, 3),
      exits.slice(0, 3).map((links) => new Map([...links].filter(([id]) => id < 3))),
      0,
      1,
    ),
  ).toEqual([]);
});

test("runners use real connections shared by the explorer and Introduction", () => {
  const nodes = [0, 0, 1].map((group, x) => ({ group, x, y: 0 }));
  const edges = [
    { a: 0, b: 1, owns: true, count: 1 },
    { a: 0, b: 2, owns: false, count: 1 },
    { a: 2, b: 1, owns: false, count: 3 },
  ];
  const routes = graphRoutes(nodes, edges);
  expect(routes).toHaveLength(2);
  expect(routes[0]).toMatchObject({ index: 0, local: true });
  expect(routes[1]).toMatchObject({ index: 2, local: false, weight: 2 });
});

test("target reports share identities and fold local uses into the owner", () => {
  const graph = new SourceGraph();
  const outline = `A.range:1:1 line construct
A.range:1:11   name Float
A.range:2:1 line function
A.range:2:10   name draw
A.range:3:3   line let
A.range:3:7     name x
A.range:3:10     value Float
B.range:1:1 line construct
B.range:1:11   name Float`;
  for (let i = 0; i < 2; i++) {
    graph.outline(outline);
    graph.means("A.range:3:10 Float means A.range:1:1\nA.range:3:7 x waits");
  }
  expect(graph.nodes.map((n) => n.name)).toEqual(["Float", "draw", "Float"]);
  expect(graph.nodes[1].locals).toEqual(["x"]);
  expect(graph.edges).toEqual([{ a: 1, b: 0, owns: false, count: 1 }]);
  expect(graph.waits.size).toBe(1);
});
test("the packed layout keeps both local and distant routes off labels", () => {
  const data = Array.from({ length: 160 }, (_, i) => ({
    name: "value" + i,
    kind: "function",
    location: "test:" + i,
    parent: -1,
  }));
  const edges = data.map((_, i) => ({
    a: i,
    b: (i * 37 + 11) % data.length,
    count: (i % 5) + 1,
    owns: false,
  }));
  const map = layout(data, edges);
  const { nodes } = map;
  expect(map.width).toBe(map.height);
  const radius = map.width / 2;
  const route = router(map);
  for (const n of nodes) {
    const half = n.hub ? (n.half * n.maxFont) / 24 : n.half;
    expect(Math.hypot(Math.abs(n.x - radius) + half, Math.abs(n.y - radius) + n.maxFont / 2)).toBeLessThan(
      radius,
    );
    expect(
      nodes.some((b) => b !== n && Math.abs(b.y - n.y) < 18 && Math.abs(b.x - n.x) < n.half + b.half),
    ).toBe(false);
  }
  for (const { a, b } of edges) {
    const points = route(nodes[a], nodes[b]);
    for (const [x, y] of points) expect(Math.hypot(x - radius, y - radius)).toBeLessThanOrEqual(radius);
    for (let i = 1; i < points.length; i++) {
      const [x, y] = points[i - 1],
        [u, v] = points[i];
      expect(x === u || y === v).toBe(true);
      expect(
        nodes.some(
          (n) =>
            Math.min(x, u) < n.x + n.half &&
            Math.max(x, u) > n.x - n.half &&
            Math.min(y, v) < n.y + 9 &&
            Math.max(y, v) > n.y - 9,
        ),
      ).toBe(false);
    }
  }
});
test("changing relationship counts regroups identical declarations", () => {
  const data = Array.from({ length: 16 }, (_, i) => ({
    name: "n" + i,
    kind: "function",
    location: "a:" + i,
    parent: -1,
  }));
  function solve(first: number, second: number) {
    const edges = [];
    for (let i = 0; i < 16; i++)
      for (let j = i + 1; j < 16; j++) {
        if (i < 8 === j < 8) edges.push({ a: i, b: j, count: 10, owns: false });
      }
    edges.push({ a: 0, b: 8, count: 1, owns: false });
    // A seventeenth declaration used by both families.
    edges.push({ a: 16, b: 0, count: first, owns: false }, { a: 16, b: 8, count: second, owns: false });
    const { nodes } = layout([...data, { ...data[0], name: "shared", location: "a:16" }], edges);
    expect(nodes[0].group).not.toBe(nodes[8].group);
    expect(nodes[16].group).toBe(nodes[first > second ? 0 : 8].group);
  }
  solve(100, 1);
  solve(1, 100);
});

test("a group's centre has the most relationships, even when a type has more use sites", () => {
  const data = Array.from({ length: 12 }, (_, i) => ({
    name: i === 0 ? "Waiting" : "name" + i,
    kind: i === 1 ? "construct" : "function",
    location: "test:" + i,
    parent: -1,
  }));
  const edges = data.slice(1).map((_, i) => ({ a: i + 1, b: 0, count: 1, owns: false }));
  edges.push({ a: 1, b: 2, count: 90, owns: false });
  const { nodes } = layout(data, edges);
  expect(nodes.filter((n) => n.hub).map((n) => n.name)).toEqual(["Waiting"]);
  const x = nodes.reduce((sum, n) => sum + n.x, 0) / nodes.length;
  const y = nodes.reduce((sum, n) => sum + n.y, 0) / nodes.length;
  const distance = (n: (typeof nodes)[number]) => Math.hypot(n.x - x, n.y - y);
  expect(distance(nodes[0])).toBe(Math.min(...nodes.map(distance)));
  for (const m of nodes.slice(1)) {
    const hub = nodes[0];
    expect(
      Math.abs(m.x - hub.x) > m.half + (hub.half * hub.maxFont) / 24 ||
        Math.abs(m.y - hub.y) > (m.maxFont + hub.maxFont) / 2,
    ).toBe(true);
  }
});
