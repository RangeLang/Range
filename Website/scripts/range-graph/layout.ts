import type { Declaration, Edge } from "./model";
import { entryMacro, largestLabel } from "../../src/lib/intro/graph-ink.js";

type Link = { a: number; b: number; weight: number };
type Body = { x: number; y: number; radius: number; mass: number };
const turn = Math.PI * (3 - Math.sqrt(5));

// Merge neighbours by their share of one another's weighted relationships.
// Recompute after each round so small, tightly connected families get the
// first say, before ubiquitous declarations can absorb them.
function communities(size: number, links: Link[]) {
  const groups = Array.from({ length: size }, (_, i) => [i]);
  const ids = groups.map((_, i) => i);
  for (;;) {
    const ties = groups.map(() => new Map<number, number>());
    const mass = new Float64Array(size);
    for (const { a, b, weight } of links) {
      const i = ids[a],
        j = ids[b];
      mass[i] += weight;
      mass[j] += weight;
      if (i === j) continue;
      ties[i].set(j, (ties[i].get(j) ?? 0) + weight);
      ties[j].set(i, (ties[j].get(i) ?? 0) + weight);
    }
    const choices: Link[] = [];
    for (let i = 0; i < size; i++)
      for (const [j, w] of ties[i]) {
        if (i >= j || groups[i].length + groups[j].length > 160) continue;
        const score = w / Math.sqrt(mass[i] * mass[j]);
        if (score > 0.045 || Math.min(groups[i].length, groups[j].length) < 7)
          choices.push({ a: i, b: j, weight: score });
      }
    if (!choices.length) break;
    const used = new Set<number>();
    for (const { a, b } of choices.sort((u, v) => v.weight - u.weight)) {
      if (used.has(a) || used.has(b)) continue;
      for (const id of groups[b]) ids[id] = a;
      groups[a].push(...groups[b]);
      groups[b] = [];
      used.add(a);
      used.add(b);
    }
  }
  return groups.filter((g) => g.length).sort((a, b) => b.length - a.length);
}

function placeGroups(groups: Body[], links: Link[], pinned: number) {
  // Pack into a disk sized by the groups' combined footprints. Their
  // Gaussian margins can interleave, including around the perimeter.
  const radius = 0.72 * Math.sqrt(groups.reduce((sum, g) => sum + g.radius ** 2, 0));
  const dx = new Float64Array(groups.length),
    dy = new Float64Array(groups.length);
  for (let step = 0; step < 360; step++) {
    // Establish neighbourhoods first, then let the outer groups settle
    // into gaps around the circumference as the springs relax.
    const pull = Math.min(1, (360 - step) / 150);
    for (const [i, g] of groups.entries()) {
      dx[i] = -g.x * 0.007 * pull;
      dy[i] = -g.y * 0.007 * pull;
    }
    for (const { a, b, weight } of links) {
      const u = groups[a],
        v = groups[b],
        x = v.x - u.x,
        y = v.y - u.y;
      const d = Math.hypot(x, y) || 1;
      const f = 0.064 * Math.max(0, 1 - (u.radius + v.radius) / d) * weight * pull;
      dx[a] += (x * f) / u.mass;
      dy[a] += (y * f) / u.mass;
      dx[b] -= (x * f) / v.mass;
      dy[b] -= (y * f) / v.mass;
    }
    for (let i = 0; i < groups.length; i++)
      for (let j = 0; j < i; j++) {
        const a = groups[i],
          b = groups[j],
          x = a.x - b.x,
          y = a.y - b.y;
        const r = a.radius + b.radius,
          d = Math.hypot(x, y) || 1;
        const f = 0.16 * Math.exp(-1.8 * (d / r) ** 2) + 0.5 * Math.max(0, r / d - 1);
        const t = i === pinned ? 0 : j === pinned ? 1 : b.radius / r;
        dx[i] += x * f * t;
        dy[i] += y * f * t;
        dx[j] -= x * f * (1 - t);
        dy[j] -= y * f * (1 - t);
      }
    for (const [i, g] of groups.entries()) {
      if (i === pinned) continue;
      const speed = Math.min(1, 90 / (Math.hypot(dx[i], dy[i]) || 1)) * (1 - (0.85 * step) / 360);
      g.x += dx[i] * speed;
      g.y += dy[i] * speed;
      const limit = radius - 0.55 * g.radius;
      const distance = Math.hypot(g.x, g.y);
      if (distance > limit) {
        g.x *= limit / distance;
        g.y *= limit / distance;
      }
    }
  }
  return radius;
}

export function layout(data: Declaration[], edges: Edge[]) {
  const nodes = data.map((n, id) => ({
    ...n,
    id,
    x: 0,
    y: 0,
    half: Math.ceil(n.name.length * 4.4),
    hub: false,
    maxFont: 14,
    degree: 0,
    uses: 0,
    group: 0,
  }));
  for (const { a, b, count } of edges)
    for (const i of [a, b]) {
      nodes[i].degree++;
      nodes[i].uses += count;
    }
  const links = edges.map(({ a, b, count, owns }) => ({
    a,
    b,
    weight: (owns ? 5 : Math.sqrt(count)) / Math.sqrt(1 + Math.max(nodes[a].degree, nodes[b].degree) / 30),
  }));
  const members = communities(nodes.length, links);
  const entry = entryMacro(nodes);
  const pinned = entry ? members.findIndex((ids) => ids.includes(entry.id)) : -1;
  const groups = members.map((ids, i) => {
    // Count distinct incoming and outgoing links, using reference sites
    // only to break ties. The same declaration anchors every zoom level.
    ids.sort((a, b) => nodes[b].degree - nodes[a].degree || nodes[b].uses - nodes[a].uses || a - b);
    // Only the entry macro takes priority over the most connected declaration.
    if (i === pinned) ids.unshift(...ids.splice(ids.indexOf(entry.id), 1));
    const hub = nodes[ids[0]];
    hub.hub = true;
    hub.half = Math.ceil(hub.name.length * 7.5);
    hub.maxFont = Math.max(24, Math.min(88, 700 / hub.name.length));
    let area = hub.maxFont * hub.name.length * 0.62 * hub.maxFont;
    for (const id of ids) {
      nodes[id].group = i;
      area += (nodes[id].half * 2 + 52) * 55;
    }
    // Give the entry group the origin without renumbering the other groups.
    const seed = i === pinned ? 0 : i === 0 && pinned > 0 ? pinned : i;
    const r = 270 * Math.sqrt(seed);
    return {
      x: r * Math.cos(turn * seed),
      y: r * Math.sin(turn * seed),
      radius: Math.sqrt(area / Math.PI) + 60,
      mass: 0,
    };
  });
  const bridges = new Map<number, Link>();
  const mass = new Float64Array(nodes.length);
  const neighbours = nodes.map(() => new Set<number>());
  for (const { a, b, weight } of links) {
    neighbours[a].add(b);
    neighbours[b].add(a);
    mass[a] += weight;
    mass[b] += weight;
    const i = Math.min(nodes[a].group, nodes[b].group),
      j = Math.max(nodes[a].group, nodes[b].group);
    if (i === j) continue;
    const key = i * groups.length + j;
    const bridge = bridges.get(key) ?? { a: i, b: j, weight: 0 };
    bridge.weight += weight;
    bridges.set(key, bridge);
    groups[i].mass += weight;
    groups[j].mass += weight;
  }
  const spacing = 1.32;
  const disk = spacing * placeGroups(groups, [...bridges.values()], pinned);
  for (const [i, ids] of members.entries()) {
    const g = groups[i];
    g.x *= spacing;
    g.y *= spacing;
    ids.forEach((id, j) => {
      const radius = g.radius * Math.sqrt(j / ids.length);
      nodes[id].x = g.x + radius * 1.4 * Math.cos(j * turn + i);
      nodes[id].y = g.y + radius * 0.8 * Math.sin(j * turn + i);
    });
  }

  const extent = (n: (typeof nodes)[number]) => (n.hub ? (n.half * n.maxFont) / 24 : n.half);
  const adjacent = nodes.map((n) => neighbours[members[n.group][0]].has(n.id));
  // A spring cannot pull a word through a row of packed labels. Exchange
  // places inside each community if it shortens the local connections.
  // Weight each end by its share of the declaration's relationships.
  const cost = (id: number, at: number, skip: number) => {
    const n = nodes[at];
    let sum = 0;
    for (const other of neighbours[id]) {
      const m = nodes[other];
      if (other === skip || m.group !== n.group) continue;
      const weight = 1 / neighbours[id].size + 1 / neighbours[other].size;
      sum += weight * Math.hypot(n.x - m.x, n.y - m.y);
    }
    return sum;
  };
  function refine() {
    for (const ids of members)
      for (let i = 1; i < ids.length; i++)
        for (let j = 1; j < i; j++) {
          const a = ids[i],
            b = ids[j];
          if (cost(a, b, b) + cost(b, a, a) >= cost(a, a, b) + cost(b, b, a)) continue;
          [nodes[a].x, nodes[b].x] = [nodes[b].x, nodes[a].x];
          [nodes[a].y, nodes[b].y] = [nodes[b].y, nodes[a].y];
        }
  }
  // Apply local springs and the gradient of anisotropic Gaussian splats.
  // A final projection keeps labels and their horizontal ports disjoint.
  const ordered = [...nodes],
    dx = new Float64Array(nodes.length),
    dy = new Float64Array(nodes.length);
  for (let step = 0; step < 240; step++) {
    if (step === 130 || step === 165 || step === 180) refine();
    const heat = Math.max(0, 1 - step / 170);
    if (heat) {
      for (const n of nodes) {
        const g = groups[n.group];
        // Only direct neighbours get the strong pull toward a group's hub.
        const attraction = adjacent[n.id] ? 2 : 0.45;
        dx[n.id] = (g.x - n.x) * 0.038 * attraction;
        dy[n.id] = (g.y - n.y) * 0.055 * attraction;
      }
      for (const { a, b, weight } of links) {
        const u = nodes[a],
          v = nodes[b],
          x = v.x - u.x,
          y = v.y - u.y;
        const d = Math.hypot(x, y * 1.5) || 1;
        const f = weight * (u.group === v.group ? 0.48 : 0.045) * Math.min(1, 380 / d);
        dx[a] += (x * f) / mass[a];
        dy[a] += (y * f) / mass[a];
        dx[b] -= (x * f) / mass[b];
        dy[b] -= (y * f) / mass[b];
      }
    }
    // Balance the surrounding density at the hub. The weighted mean
    // displacement is the gradient of the group's Gaussian density.
    if (step < 180)
      for (const [i, ids] of members.entries()) {
        if (ids.length < 3) continue;
        const g = groups[i];
        let x = 0,
          y = 0,
          total = 0;
        for (const id of ids) {
          const n = nodes[id];
          if (n.hub) continue;
          const u = n.x - g.x,
            v = n.y - g.y;
          const w = Math.exp(-0.5 * ((u / g.radius) ** 2 + (v / (g.radius * 0.55)) ** 2));
          x += u * w;
          y += v * w;
          total += w;
        }
        if (!total) continue;
        for (const id of ids) {
          const n = nodes[id];
          if (n.hub) continue;
          n.x -= (0.5 * x) / total;
          n.y -= (0.5 * y) / total;
        }
      }
    ordered.sort((a, b) => a.y - b.y);
    for (let i = 0; i < ordered.length; i++) {
      const a = ordered[i];
      for (let j = i - 1; j >= 0; j--) {
        const b = ordered[j],
          y = a.y - b.y;
        if (y > 180) break;
        const x = a.x - b.x,
          clear = a.half + b.half + 40;
        if (Math.abs(x) > clear + 260 && !a.hub && !b.hub) continue;
        const direct = neighbours[a.id].has(b.id);
        if (heat && !direct) {
          const f = 0.21 * Math.exp(-0.5 * ((x / (clear * 0.77)) ** 2 + (y / 47) ** 2));
          dx[a.id] += x * f;
          dx[b.id] -= x * f;
          dy[a.id] += y * f;
          dy[b.id] -= y * f;
        }
        // Reserve the tightest lanes for connected pairs.
        const spaceX = extent(a) + extent(b) + 40;
        const spaceY = (direct ? 34 : 48) + (a.maxFont + b.maxFont - 28) * 0.46;
        if (Math.abs(x) < spaceX && Math.abs(y) < spaceY) {
          // The hub stays pinned even when a neighbour needs more room.
          const moveA = a.hub ? 0 : b.hub ? 1 : 0.51;
          const moveB = b.hub ? 0 : a.hub ? 1 : 0.51;
          if (spaceX - Math.abs(x) < (spaceY - Math.abs(y)) * 1.7) {
            const push = (Math.sign(x) || 1) * (spaceX - Math.abs(x));
            a.x += push * moveA;
            b.x -= push * moveB;
          } else {
            const push = (Math.sign(y) || 1) * (spaceY - Math.abs(y));
            a.y += push * moveA;
            b.y -= push * moveB;
          }
        }
      }
    }
    for (const n of nodes) {
      if (n.hub) continue;
      if (heat) {
        const f = heat * Math.min(1, 30 / (Math.hypot(dx[n.id], dy[n.id]) || 1));
        n.x += dx[n.id] * f;
        n.y += dy[n.id] * f;
      }
      // Push the outermost corner inward while the other labels can
      // still settle around it. Keep the words horizontal.
      const distance = Math.hypot(Math.abs(n.x) + n.half, Math.abs(n.y) + 14);
      if (distance > disk) {
        n.x *= disk / distance;
        n.y *= disk / distance;
      }
    }
  }
  // A label can be trapped between two fixed hubs after relaxation.
  // Find the nearest clear position for these few remaining labels.
  const placed: typeof nodes = [];
  for (const n of [...nodes].sort((a, b) => Number(b.hub) - Number(a.hub) || b.degree - a.degree)) {
    const clear = (x: number, y: number) =>
      !placed.some(
        (m) =>
          Math.abs(y - m.y) < 32 + (n.maxFont + m.maxFont - 28) * 0.46 &&
          Math.abs(x - m.x) < 32 + extent(n) + extent(m),
      );
    if (!n.hub && !clear(n.x, n.y)) {
      for (let j = 1; ; j++) {
        const r = 10 * Math.sqrt(j);
        const x = n.x + r * Math.cos(turn * j),
          y = n.y + r * 0.6 * Math.sin(turn * j);
        if (clear(x, y)) {
          n.x = x;
          n.y = y;
          break;
        }
      }
    }
    placed.push(n);
  }
  // Include the final collision corrections and leave a routing lane
  // outside the labels. Keep the origin on the router's 8-unit lattice.
  const reach = Math.max(
    0,
    ...nodes.map((n) => Math.hypot(Math.abs(n.x) + extent(n), Math.abs(n.y) + n.maxFont / 2 + 8)),
  );
  const radius = Math.ceil((reach + 48) / 8) * 8;
  for (const n of nodes) {
    n.x = radius + Math.round(n.x);
    n.y = radius + Math.round(n.y / 8) * 8;
  }
  // Two fixed centres can be closer than their largest readable sizes.
  // Cap their growth together without moving or hiding either label.
  const hubs = nodes.filter((n) => n.hub);
  for (const [i, a] of hubs.entries())
    for (const b of hubs.slice(0, i)) {
      const fit = Math.max(
        (Math.abs(a.x - b.x) - 10) / (extent(a) + extent(b)),
        (Math.abs(a.y - b.y) - 10) / ((a.maxFont + b.maxFont) * 0.51),
      );
      if (fit < 1) {
        a.maxFont = Math.max(a === entry ? largestLabel : 24, a.maxFont * fit);
        b.maxFont = Math.max(b === entry ? largestLabel : 24, b.maxFont * fit);
      }
    }
  return {
    nodes,
    width: 2 * radius,
    height: 2 * radius,
  };
}
export type MapNode = ReturnType<typeof layout>["nodes"][number];
