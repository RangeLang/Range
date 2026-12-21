// Partition the hierarchy once. Range projects the 3D coordinates live.
type Declaration = { file: string; parent: number; refs: number[] };

// Allocate adjacent sectors in source order. Square-root weighting gives
// large subtrees room without letting them crowd out smaller neighbors.
function fan<T>(items: T[], center: number, span: number, weight: (item: T) => number,
    place: (item: T, angle: number, width: number) => void) {
  if (!items.length) return;
  const weights = items.map(weight);
  const unit = span / weights.reduce((sum, w) => sum + w, 0);
  let left = center - span / 2;
  items.forEach((item, i) => {
    const width = unit * weights[i];
    place(item, left + width / 2, width);
    left += width;
  });
}

export function declarationTree(nodes: Declaration[]) {
  const children = nodes.map(() => [] as number[]);
  const modules = nodes.map(({ file, parent }, i) => {
    const [root, folder] = file.split("/");
    if (parent >= 0) children[parent].push(i);
    return root === "View" ? root : folder === "Gpu" ? "GPU" : folder;
  });
  const groups = Map.groupBy(nodes.map((_, i) => i), i => modules[i]);
  const mass = nodes.map(() => 0);
  function measure(i: number): number {
    return mass[i] = 1 + children[i].reduce((sum, child) => sum + measure(child), 0);
  }
  const points = [{ x: 0, y: 0, z: 0, parent: 0, depth: 0, name: "Range" }];
  const hubs = new Map<string, number>();
  function add(parent: number, angle: number, radius: number, name = "", elevation = 0) {
    points.push({ x: radius * Math.cos(angle), y: radius * Math.sin(angle),
      z: elevation, parent, depth: points[parent].depth + 1, name });
    return points.length - 1;
  }
  // Seeded variation stays stable as the camera moves.
  function noise(i: number) {
    const n = Math.sin(i * 127.1 + 311.7) * 43758.5453;
    return n - Math.floor(n);
  }
  function branch(parent: number, ids: number[], center: number, span: number, radius: number) {
    // A fork opens in two dimensions. Distribute its tips across the
    // depth of an elliptical bundle, tapering at the sides of the fan.
    let index = 0;
    fan(ids, center, span, i => Math.sqrt(mass[i]), (i, mid, width) => {
      const across = 2 * (mid - center) / span;
      const section = Math.sqrt(Math.max(0, 1 - across * across));
      const phase = index++ * 2.399963 + parent + noise(i);
      const thickness = Math.min(38, 7 + 6 * Math.sqrt(ids.length));
      const lift = section * Math.sin(phase) * thickness;
      const bearing = mid + (noise(i + 1) - 0.5) * Math.min(width * 0.55, 0.06);
      const id = add(parent, bearing, radius + 21 * Math.cos(phase), "", lift);
      branch(id, children[i], mid, width * 0.94, radius + 59);
    });
  }
  fan([...groups], Math.PI / 2, 2 * Math.PI, ([, ids]) => 12 + Math.sqrt(ids.length),
    ([name, members], center, arc) => {
      const hub = add(0, center, 195, name);
      hubs.set(name, hub);
      const roots = members.filter(i => nodes[i].parent < 0);
      roots.forEach(measure);
      const files = Map.groupBy(roots, i => nodes[i].file);
      fan([...files.values()], center, arc * 0.92,
        ids => Math.sqrt(ids.reduce((sum, i) => sum + mass[i], 0)),
        (ids, mid, width) => {
          const base = 271 + 12 * Math.sin(mid * 9);
          const file = add(hub, mid, base);
          branch(file, ids, mid, width * 0.9, base + 73);
        });
    });
  if (points.filter(p => p.depth >= 3).length !== nodes.length) throw Error("Incomplete declaration tree");

  // Lift neighboring fibers together. Long radial folds pass through a
  // raised inner collar and an uneven outer band, falling away at the rim.
  for (const point of points) {
    const r = Math.hypot(point.x, point.y);
    const a = Math.atan2(point.y, point.x);
    const fold = a + 0.022 * Math.sin(r / 46 + 5 * a);
    const ridge = 0.5 + 0.5 * Math.cos(12 * fold + Math.sin(5 * fold));
    const collar = Math.exp(-(((r - 235 - 14 * Math.sin(9 * a)) / 48) ** 2));
    const outer = Math.exp(-(((r - 357 - 24 * Math.cos(6 * a)) / 76) ** 2));
    const relief = 54 * collar + outer * (24 + 85 * ridge ** 2) - 24 * Math.min(1, r / 200);
    point.z = point.depth < 3 ? relief : 0.68 * relief + 0.32 * points[point.parent].z + point.z;
  }
  // Separate *projected* junctions, not just their world coordinates.
  // Work in the graph camera's fixed roll and tilt, before perspective.
  // Preserve the relief by moving points along the camera plane.
  const roll = -25 * Math.PI / 180, tilt = 0.96;
  const cr = Math.cos(roll), sr = Math.sin(roll), cp = Math.cos(tilt), sp = Math.sin(tilt);
  const projected = points.map(({ x, y, z, depth }) => {
    // Keep the projection near the original angular lane. Retain all of
    // the camera depth, but limit the sideways displacement of tall folds.
    const u = x * cr - y * sr, v = (x * sr + y * cr) * cp - z * sp;
    return { u, v, x: u, y: v, radius: depth <= 2 ? 13 : depth === 3 ? 8 : 4 };
  });
  for (let pass = 0; pass < 42; pass++) {
    const grid = new Map<number, number[]>();
    for (const [i, p] of projected.entries()) {
      const node = points[i];
      if (node.depth < 2) continue;
      const relax = 0.08 * (1 - pass / 42);
      p.x += (p.u - p.x) * relax;
      p.y += (p.v + node.z * sp * 0.62 - p.y) * relax;
      const cell = Math.floor(p.x / 26) + 128 * Math.floor(p.y / 26);
      for (let y = -1; y <= 1; y++) for (let x = -1; x <= 1; x++) {
        for (const j of grid.get(cell + 128 * y + x) ?? []) {
          const q = projected[j], dx = p.x - q.x, dy = p.y - q.y;
          const d = Math.hypot(dx, dy);
          if (!d || d >= p.radius + q.radius) continue;
          const k = 0.45 * (p.radius + q.radius - d) / d;
          p.x += k * dx; p.y += k * dy;
          q.x -= k * dx; q.y -= k * dy;
        }
      }
      if (!grid.has(cell)) grid.set(cell, []);
      grid.get(cell)!.push(i);
    }
    // Each fork needs a run of clear space before the next turn.
    for (const [i, p] of projected.entries()) {
      const node = points[i];
      if (node.depth < 2) continue;
      const parent = projected[node.parent];
      const r = Math.hypot(parent.x, parent.y);
      const run = (p.x * parent.x + p.y * parent.y) / r - r;
      const lateral = (p.y * parent.x - p.x * parent.y) / r;
      // Correct a sideways fork mostly by steering it, not by pushing
      // the entire subtree beyond the rim of the graph.
      const slope = node.depth === 2 ? 0.6 : 1.1;
      const advance = Math.max(0, p.radius + parent.radius + 6 - run,
        (Math.abs(lateral) * slope - run) * 0.35);
      const limit = (run + advance) / slope;
      const steer = Math.max(-limit, Math.min(limit, lateral)) - lateral;
      p.x += (parent.x * advance - parent.y * steer) / r;
      p.y += (parent.y * advance + parent.x * steer) / r;
    }
  }
  for (const [i, p] of projected.entries()) {
    const dx = p.x - p.u, dy = p.y - p.v;
    points[i].x += cr * dx + sr * cp * dy;
    points[i].y += cr * cp * dy - sr * dx;
    points[i].z -= sp * dy;
  }
  // One weighted chord per pair rather than hundreds of coincident lines.
  const links = new Map<string, number>();
  nodes.forEach(({ refs }, i) => {
    for (const ref of refs) {
      const a = hubs.get(modules[i])!, b = hubs.get(modules[ref])!;
      if (a === b) continue;
      const key = `${Math.min(a, b)} ${Math.max(a, b)}`;
      links.set(key, (links.get(key) ?? 0) + 1);
    }
  });
  return [
    `${groups.size} modules · ${nodes.length} declarations`,
    ...points.map(p => [p.parent, p.depth, Math.round(p.x + 500), Math.round(p.y + 500),
      Math.round(p.z + 500), p.name].join(" ").trim()),
    ...Array.from(links, ([pair, count]) => `${pair} ${count}`),
  ].join("\n");
}
