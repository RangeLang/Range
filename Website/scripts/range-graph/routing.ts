import type { layout, MapNode } from "./layout";
import { labelHalfWidth, labelSize } from "../../src/lib/intro/graph-ink.js";
export type Point = [number, number];

// Weighted A* through the free space between labels. Reuse existing
// corridors at a discount and charge for corners so forks share trunks.
export function router({ nodes, width, height }: ReturnType<typeof layout>) {
  const step = 8,
    w = Math.ceil(width / step),
    h = Math.ceil(height / step),
    size = w * h;
  const closed = new Int32Array(size),
    visited = new Int32Array(size);
  const cost = new Int32Array(size),
    parent = new Int32Array(size);
  const blocked = new Uint8Array(size),
    traffic = new Uint8Array(size);
  // Route within the disk so a right-angle turn between two edge
  // groups cannot protrude past the circular boundary.
  const radius = width / 2;
  for (let y = 0; y < h; y++) {
    const dy = y * step - radius;
    const span = Math.sqrt(radius ** 2 - dy ** 2);
    blocked.fill(1, y * w, y * w + Math.ceil((radius - span) / step));
    blocked.fill(1, y * w + Math.floor((radius + span) / step) + 1, (y + 1) * w);
  }
  for (const n of nodes) {
    const depth = Math.ceil(labelSize(n) / (2 * step));
    const half = labelHalfWidth(n) + 9;
    for (let y = n.y / step - depth; y <= n.y / step + depth; y++) {
      for (let x = Math.ceil((n.x - half) / step); x <= (n.x + half) / step; x++) blocked[y * w + x] = 1;
    }
  }
  const directions = [1, -1, w, -w];
  const heap: number[] = [],
    priority: number[] = [];
  let stamp = 0;
  function push(cell: number, value: number) {
    let at = heap.length;
    while (at) {
      const up = (at - 1) >> 1;
      if (priority[up] <= value) break;
      heap[at] = heap[up];
      priority[at] = priority[up];
      at = up;
    }
    heap[at] = cell;
    priority[at] = value;
  }
  function pop() {
    const cell = heap[0],
      tail = heap.pop()!,
      value = priority.pop()!;
    if (heap.length) {
      let at = 0;
      while (2 * at + 1 < heap.length) {
        let child = 2 * at + 1;
        if (priority[child + 1] < priority[child]) child++;
        if (priority[child] >= value) break;
        heap[at] = heap[child];
        priority[at] = priority[child];
        at = child;
      }
      heap[at] = tail;
      priority[at] = value;
    }
    return cell;
  }
  const port = (n: MapNode, s: number) =>
    (n.y / step) * w + s * Math.ceil((s * n.x + labelHalfWidth(n) + 11) / step);
  return function route(a: MapNode, b: MapNode): Point[] {
    const sign = b.x >= a.x ? 1 : -1;
    // Stacked words can share a side instead of crossing the full width
    // of both labels. Take the side of the wider word nearer its neighbour.
    const halfA = labelHalfWidth(a),
      halfB = labelHalfWidth(b);
    const stacked = Math.abs(a.x - b.x) < Math.max(halfA, halfB);
    const from = stacked && halfB > halfA ? -sign : sign;
    const to = stacked ? from : -sign;
    const start = port(a, from),
      end = port(b, to);
    const gx = end % w,
      gy = Math.floor(end / w);
    stamp++;
    heap.length = priority.length = 0;
    push(start, 0);
    cost[start] = 0;
    visited[start] = stamp;
    parent[start] = -1;
    while (heap.length) {
      const cell = pop();
      if (cell === end) break;
      if (closed[cell] === stamp) continue;
      closed[cell] = stamp;
      for (const dir of directions) {
        const next = cell + dir;
        if (
          next < w ||
          next >= size - w ||
          next % w === 0 ||
          next % w === w - 1 ||
          blocked[next] ||
          closed[next] === stamp
        )
          continue;
        const bend = cell === start ? Math.abs(dir) !== 1 : dir !== cell - parent[cell];
        const d = cost[cell] + (traffic[next] ? 8 : 10) + (bend ? 27 : 0);
        if (visited[next] === stamp && cost[next] <= d) continue;
        cost[next] = d;
        visited[next] = stamp;
        parent[next] = cell;
        const distance = Math.abs((next % w) - gx) + Math.abs(Math.floor(next / w) - gy);
        push(next, d + distance * 14);
      }
    }
    if (visited[end] !== stamp) throw Error("No path from " + a.location + " to " + b.location);
    const path: Point[] = [[b.x + to * (halfB + 5), b.y]];
    let previous = 0;
    for (let p = end; p !== -1; p = parent[p]) {
      traffic[p] = 1;
      const dir = p - parent[p];
      if (p === start || p === end || dir !== previous) path.push([(p % w) * step, Math.floor(p / w) * step]);
      previous = dir;
    }
    path.push([a.x + from * (halfA + 5), a.y]);
    return path.reverse();
  };
}
