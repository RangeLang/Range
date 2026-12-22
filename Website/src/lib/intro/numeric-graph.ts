import { relaxColumns } from "./graph-layout";
import graph from "../generated/numeric-graph.json";

type Point = { x: number; y: number };
type Node = Point & { name: string; half: number; rank: number };
type Link = { from: Node; to: Node; weight: number };
const mean = (values: number[]) => values.reduce((a, b) => a + b, 0) / values.length;

// A horizontal run, a vertical branch, then a horizontal run again.
// Both elbows shrink together on short detours. Reverse runs join the
// same way that forward runs split.
function branch(a: Point, b: Point, x = (a.x + b.x) / 2) {
  if (a.y === b.y) return `M${a.x} ${a.y} H${b.x}`;
  const r = Math.min(13, Math.abs(b.y - a.y) / 2, Math.min(Math.abs(x - a.x), Math.abs(x - b.x)) - 2);
  const dx = Math.sign(b.x - a.x) * r;
  const dy = Math.sign(b.y - a.y) * r;
  return `M${a.x} ${a.y} H${x - dx} Q${x} ${a.y} ${x} ${a.y + dy} V${b.y - dy} Q${x} ${b.y} ${x + dx} ${b.y} H${b.x}`;
}

export function layoutNumericGraph(data = graph) {
  const { types, operators, uses } = data;
  const macros = [...new Set(types.map(t => t.macro))];
  const functions = [...new Set(uses.map(u => u.name))];
  // Order consumers by the centre of their operator neighbourhood.
  const centre = (name: string) => mean(uses.filter(u => u.name === name).map(u => operators.indexOf(u.op)));
  functions.sort((a, b) => centre(a) - centre(b));
  const groups = [types.map(t => t.name), macros, operators, functions];
  let width = 0;
  const columns = groups.map((group, rank) => {
    const half = (name: string) => rank === 2 ? 10 : Math.ceil(name.length * [6.1, 6.1, 0, 5.3][rank]);
    const widest = Math.max(...group.map(half));
    const start = width;
    width += 2 * widest + [54, 84, 84, 0][rank];
    return group.map((name, i) => ({
      name, rank, half: half(name), x: start + (rank === 3 ? half(name) : widest),
      y: (i - (group.length - 1) / 2) * 76,
    }));
  });
  const nodes = columns.flat();
  const find = (name: string) => nodes.find(n => n.name === name)!;
  const links: Link[] = [];
  function link(a: string, b: string, weight = 1) {
    links.push({ from: find(a), to: find(b), weight });
  }
  for (const { name, macro } of types) link(name, macro);
  for (const macro of macros) for (const op of operators) link(macro, op);
  for (const { op, name, count } of uses) link(op, name, count);

  // Frequent uses draw a function closer. Keep a common fork lane
  // clear on the left so even the longest label can move independently.
  for (const fn of columns[3]) {
    const weight = links.filter(l => l.to === fn).reduce((sum, l) => sum + l.weight, 0);
    fn.x += Math.round(36 / Math.sqrt(weight)) - 18;
  }
  width = Math.max(...nodes.map(n => n.x + n.half));

  relaxColumns(columns, links);
  for (const n of nodes) n.y = Math.round(n.y);
  const left = (n: Node) => ({ x: n.x - n.half - 8, y: n.y });
  const right = (n: Node) => ({ x: n.x + n.half + 8, y: n.y });
  // Give each use a separate horizontal lane between the two forks.
  const consumers = links.filter(l => l.from.rank === 2)
    .sort((a, b) => a.from.y - b.from.y || a.to.y - b.to.y);
  const lanes = consumers.map(l => Math.round((l.from.y + l.to.y) / 2));
  for (let i = 1; i < lanes.length; i++) lanes[i] = Math.max(lanes[i], lanes[i - 1] + 54);
  // Centre a fork between its outer lanes. A lone connection runs straight.
  for (const node of [...columns[2], ...columns[3]]) {
    const rows = lanes.filter((_, i) => consumers[i].from === node || consumers[i].to === node);
    node.y = rows.length % 2 ? rows[Math.floor(rows.length / 2)] : mean([rows[0], rows[rows.length - 1]]);
  }

  const attached = links.filter(l => l.from.rank === 0);
  for (const macro of columns[1]) {
    macro.y = mean(attached.filter(l => l.to === macro).map(l => l.from.y));
  }
  const attachments = attached.map(({ from, to }) => {
    const split = (left(to).x + Math.max(...columns[0].map(n => right(n).x))) / 2;
    return branch(left(to), right(from), split);
  });

  // Both macros provide every operator in this projection. Merge that
  // complete set of links once, then fan out from the common spine.
  const merge = Math.max(...columns[1].map(n => right(n).x));
  const hub = {
    x: (merge + left(columns[2][0]).x) / 2,
    y: Math.round(mean([...columns[1], ...columns[2]].map(n => n.y))),
  };
  const shared = [...columns[1].map(n => branch(hub, right(n), (merge + hub.x) / 2)), ...columns[2].map(n => branch(hub, left(n)))];

  const channelX = (right(columns[2][0]).x + Math.min(...columns[3].map(n => left(n).x))) / 2;
  const routes = consumers.flatMap((l, i) => {
    const a = right(l.from), b = left(l.to);
    const middle = { x: channelX, y: lanes[i] };
    return [branch(a, middle), branch(b, middle)];
  });
  const top = Math.min(...nodes.map(n => n.y), ...lanes) - 32;
  const bottom = Math.max(...nodes.map(n => n.y), ...lanes) + 32;
  return { nodes, links, attachments, shared, routes, viewBox: `-8 ${top} ${width + 16} ${bottom - top}` };
}
