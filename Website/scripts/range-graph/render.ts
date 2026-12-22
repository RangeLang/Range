// bun scripts/range-graph/render.ts <directory filled by collect.ts>
import { readFileSync, writeFileSync, mkdirSync } from "node:fs";
import { resolve } from "node:path";
import { entryMacro, graphRoutes, labelHalfWidth, labelSize } from "../../src/lib/intro/graph-ink.js";
import { layout } from "./layout";
import { router } from "./routing";
import { SourceGraph } from "./model";
const out = resolve(process.argv[2]);
const read = (file: string) => readFileSync(resolve(out, file), "utf8");
const graph = new SourceGraph();
const targets = JSON.parse(read("targets.json")) as string[];
for (const name of targets) graph.outline(read(name + ".outline"));
for (const name of targets) graph.means(read(name + ".means"));
const { nodes, edges } = graph;
console.log(targets.length, graph.files.size, nodes.length, edges.length, graph.open.size, graph.waits.size);
const map = layout(nodes, edges);
console.log(map.width, map.height, new Set(map.nodes.map((n) => n.group)).size, "groups");
const rows = new Map<number, { left: number; right: number; location: string }[]>();
for (const n of map.nodes) {
  const half = labelHalfWidth(n) + 3;
  const box = { left: n.x - half, right: n.x + half, location: n.location };
  const reach = Math.floor((labelSize(n) / 2 + 2) / 8) * 8;
  for (let y = n.y - reach; y <= n.y + reach; y += 8) {
    const row = rows.get(y) ?? [];
    if (row.some((b) => box.left < b.right && box.right > b.left))
      throw Error("Overlapping labels at " + n.location);
    row.push(box);
    rows.set(y, row);
  }
}
const route = router(map);
const paths: number[][] = [];
let runs = 0;
for (const { a, b } of edges) {
  const path = route(map.nodes[a], map.nodes[b]);
  paths.push(path.flat());
  for (let i = 1; i < path.length; i++) {
    const [x, y] = path[i - 1],
      [u, v] = path[i];
    if (x !== u && y !== v) throw Error("Diagonal connector");
    const left = Math.min(x, u),
      right = Math.max(x, u);
    const top = Math.min(y, v),
      bottom = Math.max(y, v);
    for (let pos = top; pos <= bottom; pos += 8) {
      for (const n of rows.get(pos) ?? []) {
        if (left < n.right && right > n.left) throw Error("Connector intersects " + n.location);
      }
    }
    runs++;
  }
}
console.log(runs, "runs checked. No label or connector / label overlaps.");
mkdirSync(resolve(out, "public"), { recursive: true });
const content = JSON.stringify({
  ...map,
  paths,
  edges,
  files: graph.files.size,
  targets: targets.length,
  open: graph.open.size,
  waits: graph.waits.size,
}).replaceAll("<", "\\u003c");
// Publish only the visible paths and labels, without source locations,
// locals or the explorer's full adjacency lists.
const intro = resolve(import.meta.dir, "../../src/lib/intro");
if (process.argv.includes("--site")) {
  const focus = entryMacro(map.nodes);
  if (!focus) throw Error("Missing @main macro declaration");
  const labels = map.nodes.map((n) => [n.name, n.kind, n.x, n.y, n.half, labelSize(n), n.group, n.degree]);
  const routes = graphRoutes(map.nodes, edges).map(({ index, weight }) => {
    const { a, b } = edges[index];
    const points = paths[index];
    return [a, b, weight, ...points.slice(2, -2)];
  });
  writeFileSync(
    resolve(intro, "declarations.json"),
    JSON.stringify({ width: map.width, height: map.height, focus: focus.id, labels, routes }) + "\n",
  );
}
const engine = readFileSync(resolve(intro, "graph-ink.js"), "utf8");
const html = readFileSync(resolve(import.meta.dir, "viewer.html"), "utf8");
writeFileSync(
  resolve(out, "public/index.html"),
  html.replace("/* GRAPH_INK */", () => engine).replace("GRAPH_DATA", () => content),
);
