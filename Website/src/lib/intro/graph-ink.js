// The explorer and Introduction share the same visible routes. Between
// groups, use the strongest nearby link and weight it by the bundle size.
export function graphRoutes(nodes, edges) {
  const local = [],
    bridges = new Map();
  for (const [index, { a, b, owns, count }] of edges.entries()) {
    const A = nodes[a],
      B = nodes[b];
    if (A.group === B.group) {
      local.push({ index, weight: owns ? 2 : 1, local: true });
      continue;
    }
    const key = Math.min(A.group, B.group) * nodes.length + Math.max(A.group, B.group);
    const bridge = bridges.get(key) ?? { weight: 0, best: 0, local: false };
    bridge.weight++;
    const score = count / Math.max(1, Math.hypot(A.x - B.x, A.y - B.y));
    if (score > bridge.best) {
      bridge.best = score;
      bridge.index = index;
    }
    bridges.set(key, bridge);
  }
  return [...local, ...bridges.values()];
}

export function entryMacro(nodes) {
  return nodes.find((n) => n.kind === "macro" && n.name === "@main");
}

export const largestLabel = 32;
export const labelSize = (n) => (n.hub ? Math.min(n.maxFont, largestLabel) : 14);
export const labelHalfWidth = (n, size = labelSize(n)) => (n.half * size) / (n.hub ? 24 : 14);

// Dijkstra over one neighbourhood. Charge the entire rounded connector,
// including the bridge out, and never reverse the arriving edge at a fork.
export function shortestExit(nodes, exits, from, previous, lit = new Map()) {
  const group = nodes[from].group;
  const costs = new Map([[from, 0]]);
  const parents = new Map();
  const pending = new Set([from]);
  let end,
    fallback,
    best = Infinity,
    nearest = Infinity;
  while (pending.size) {
    let current,
      cost = best;
    for (const id of pending) {
      if (costs.get(id) >= cost) continue;
      current = id;
      cost = costs.get(id);
    }
    if (current === undefined) break;
    pending.delete(current);
    for (const [id, edge] of exits[current]) {
      if (current === from && id === previous) continue;
      const next = cost + edge.length;
      if (next >= best || next >= (costs.get(id) ?? Infinity)) continue;
      costs.set(id, next);
      parents.set(id, current);
      if (nodes[id].group !== group) {
        // Let recently visited clusters fade before sending a light back.
        // Keep the nearest lit exit for clusters with no other way out.
        if (lit.has(nodes[id].group)) {
          if (next < nearest) {
            fallback = id;
            nearest = next;
          }
          continue;
        }
        end = id;
        best = next;
      } else {
        pending.add(id);
      }
    }
  }
  const path = [];
  for (let id = end ?? fallback; id !== undefined && id !== from; id = parents.get(id)) path.push(id);
  return path.reverse();
}

export function trace(points) {
  const path = new Path2D();
  path.moveTo(points[0], points[1]);
  for (let i = 2; i < points.length - 2; i += 2)
    path.arcTo(points[i], points[i + 1], points[i + 2], points[i + 3], 4);
  path.lineTo(points.at(-2), points.at(-1));
  return path;
}

// Each 4-unit quarter-circle in trace replaces 8 units of straight line.
function cornerSaving(p, i, dx, dy) {
  return i + 2 < p.length && dx * (p[i + 3] - p[i + 1]) !== dy * (p[i + 2] - p[i]) ? 8 - 2 * Math.PI : 0;
}

const persistence = 340;

export function runnerFlow(nodes, exits, entry) {
  // A runner changes neighbourhood only when it reaches a declaration.
  // Intersections on the drawing are not necessarily forks in the graph.
  const runners = [],
    fading = [],
    lit = new Map();
  let maxLights = 4;
  let opening = false;
  let held;
  function reset() {
    runners.length = fading.length = 0;
    lit.clear();
    held = undefined;
  }
  function start(id) {
    reset();
    // Start at the visible edge of the word, not underneath the label.
    depart(id, -1, entry ? labelHalfWidth(entry) + 3 : 0);
  }
  function depart(from, previous = -1, distance = 0, plan = []) {
    const options = [...exits[from].keys()].filter((id) => id !== previous);
    if (!options.length && previous >= 0) options.push(previous);
    if (!options.length) return;
    const fork = previous >= 0 && options.length >= 2;
    const split = fork && (!runners.length || (runners.length + 2 <= maxLights && Math.random() < 0.5));
    if (fork && !plan.length) {
      // Keep moving at a fork even if the lens is too narrow for another
      // split. Retire excess branches at junctions when zooming back in.
      if (!split && (!entry || runners.length >= maxLights)) return;
      plan = shortestExit(nodes, exits, from, previous, lit);
    }
    const pickLocal = (ids) => {
      const local = ids.filter((id) => nodes[id].group === nodes[from].group);
      const choices = local.length ? local : ids;
      return choices[Math.floor(Math.random() * choices.length)];
    };
    const send = (target, rest) => {
      runners.push({ from, target, route: exits[from].get(target), distance, plan: rest });
    };
    const target = plan[0] ?? pickLocal(options);
    send(target, plan.slice(1));
    if (split) {
      let others = options.filter((id) => id !== target);
      if (entry && previous === entry.id) {
        // The first split should be visible on both sides of Block.
        // Prefer an onward route on the opposite arm of the fork.
        const side = (id) => {
          const edge = exits[from].get(id);
          const x = edge.a === from ? edge.points[2] : edge.points.at(-4);
          return Math.sign(x - nodes[from].x);
        };
        const across = others.filter((id) => exits[id].size > 1 && side(id) !== side(target));
        if (across.length) others = across;
      }
      send(pickLocal(others), []);
    }
  }
  function advance(elapsed, speed, zoom) {
    if (entry) maxLights = zoom < 1 / 3 ? 2 : zoom < 2 / 3 ? 3 : 4;
    // A fractional anchor offset can leave a tiny nonzero zoom at rest.
    const close = entry && zoom < 0.001;
    if (entry && ((!runners.length && !held) || (close && !opening))) start(entry.id);
    opening = close;
    for (let i = fading.length - 1; i >= 0; i--) {
      fading[i].age += elapsed;
      if (fading[i].age >= persistence) fading.splice(i, 1);
    }
    // At rest, repeat the single pulse. Release it from the junction
    // when the lens opens, even if the head has already arrived.
    if (held && !close) {
      depart(held.target, held.from);
      held = undefined;
    } else if (held && !fading.length) start(entry.id);
    for (const runner of runners) runner.distance += elapsed * speed;
    for (let i = 0; i < runners.length; ) {
      const runner = runners[i];
      if (runner.distance < runner.route.length) {
        i++;
        continue;
      }
      runners.splice(i, 1);
      const excess = runner.distance - runner.route.length;
      fading.push({ ...runner, age: excess / speed });
      if (close) held = runner;
      else depart(runner.target, runner.from, excess, runner.plan);
    }
    for (const [group, level] of lit) {
      const next = level - elapsed / 680;
      if (next <= 0) lit.delete(group);
      else lit.set(group, next);
    }
    for (const { from, target, route, distance } of runners) {
      const group = nodes[from].group;
      // Clear the wires beneath the labels but let the first pulse arrive
      // before lighting up the entire entry group.
      const rise = from === entry?.id ? 0 : elapsed / 90;
      lit.set(group, Math.min(1, (lit.get(group) ?? 0) + rise));
      const destination = nodes[target].group;
      const approach = Math.max(0, 1 - (route.length - distance) / Math.min(route.length, speed * 320));
      if (approach > 0) lit.set(destination, Math.max(lit.get(destination) ?? 0, approach));
    }
  }
  return { runners, fading, lit, start, advance, reset };
}

export function createGraphInk(nodes, routes, width, height, c, ink) {
  let x,
    y,
    k,
    W,
    H,
    radius,
    density,
    away = 0;
  const colors = {
    construct: "#62dfed",
    enum: "#68e3d1",
    macro: "#d398ff",
    block: "#daafff",
    extension: "#9fc9d5",
    function: "#e5ecff",
    case: "#ffc38e",
    derived: "#94c3ff",
    state: "#9aaeff",
  };
  const clusters = [];
  for (const n of nodes) {
    const cluster = (clusters[n.group] ??= { members: [] });
    cluster.members.push(n);
  }
  for (const [i, cluster] of clusters.entries()) {
    const hue = Math.round((185 + i * 137.508) % 360);
    cluster.tint = "hsl(" + hue + " 92% 73%)";
    cluster.tip = "hsl(" + hue + " 100% 86%)";
    cluster.wires = new Path2D();
    cluster.anchor = cluster.members.find((m) => m.hub);
  }
  // Only travel the paths that are actually drawn, including the
  // representative edge of each bundled connection between groups.
  const exits = nodes.map(() => new Map());
  for (const route of routes) {
    const { a, b, points: p } = route;
    if (route.local) clusters[nodes[a].group].wires.addPath(route.path);
    let length = 0;
    for (let i = 2; i < p.length; i += 2) {
      const dx = p[i] - p[i - 2],
        dy = p[i + 1] - p[i - 1];
      length += Math.abs(dx) + Math.abs(dy) - cornerSaving(p, i, dx, dy);
    }
    if (length <= 0 || a === b) continue;
    route.length = length;
    exits[a].set(b, route);
    exits[b].set(a, route);
  }
  // One stroke mask for the union of routes. Colour is sampled along
  // the router's eight-unit lattice, never painted behind the graph.
  const wires = new Path2D();
  const wireColor = buildWireColor();
  function buildWireColor() {
    const step = 8,
      w = Math.ceil(width / step),
      h = Math.ceil(height / step);
    const adjacent = new Uint8Array(w * h),
      strength = new Float32Array(w * h);
    const directions = [1, -1, w, -w],
      used = [];
    function connect(a, b) {
      const d = b - a;
      const direction = d === 1 ? 0 : d === -1 ? 1 : d === w ? 2 : 3;
      adjacent[a] |= 1 << direction;
      adjacent[b] |= 1 << (direction ^ 1);
    }
    for (const { points: p, path, weight, local } of routes) {
      wires.addPath(path);
      let distance = 0;
      for (let i = 2; i < p.length; i += 2)
        distance += Math.abs(p[i] - p[i - 2]) + Math.abs(p[i + 1] - p[i - 1]);
      const amount = ((local ? 1 : 0.32) * Math.log2(1 + weight)) / (1 + distance / 580);
      let prev = Math.round(p[0] / step) + Math.round(p[1] / step) * w;
      for (let i = 2; i < p.length; i += 2) {
        const end = Math.round(p[i] / step) + Math.round(p[i + 1] / step) * w;
        const stride = p[i] === p[i - 2] ? w : 1;
        const dir = Math.sign(end - prev) * stride;
        const length = Math.abs(end - prev) / stride;
        for (let j = 0; j < length; j++) {
          const next = prev + dir;
          connect(prev, next);
          strength[prev] += amount * 0.5;
          strength[next] += amount * 0.5;
          prev = next;
        }
      }
    }
    // Average over connected neighbours only. A busy trunk's colour
    // carries around each corner and tapers down both outgoing arms.
    let tone = new Float32Array(w * h),
      next = new Float32Array(w * h);
    for (let i = 0; i < adjacent.length; i++)
      if (adjacent[i]) {
        used.push(i);
        tone[i] = strength[i] / (1.3 + strength[i]);
      }
    for (let pass = 0; pass < 18; pass++) {
      for (const i of used) {
        let sum = 0,
          count = 0;
        for (let d = 0; d < 4; d++)
          if (adjacent[i] & (1 << d)) {
            sum += tone[i + directions[d]];
            count++;
          }
        next[i] = 0.45 * tone[i] + (0.55 * sum) / count;
      }
      [tone, next] = [next, tone];
    }
    const texture = document.createElement("canvas");
    texture.width = w;
    texture.height = h;
    const ctx = texture.getContext("2d"),
      image = ctx.createImageData(w, h);
    for (let i = 0; i < w * h; i++) {
      const t = tone[i];
      image.data[4 * i] = 18 + 38 * t;
      image.data[4 * i + 1] = 30 + 80 * t;
      image.data[4 * i + 2] = 51 + 106 * t;
      image.data[4 * i + 3] = 255;
    }
    ctx.putImageData(image, 0, 0);
    const pattern = c.createPattern(texture, "no-repeat");
    pattern.setTransform(new DOMMatrix().translate(-step / 2, -step / 2).scale(step));
    return pattern;
  }
  // Lay out all text in graph units. Only the canvas transform zooms.
  const fontSize = labelSize;
  const halfWidth = labelHalfWidth;
  const entry = nodes.find((n) => n.entry);
  const flow = runnerFlow(nodes, exits, entry);
  const { runners, fading, lit } = flow;
  // Each contour runs continuously to the head. Its start, width and
  // opacity follow the same envelope through every bend and fork.
  function streak(runner, speed) {
    const { route, from, distance } = runner;
    const tail = persistence * speed;
    const head = runner.age === undefined ? distance : route.length + runner.age * speed;
    const end = Math.min(route.length, head);
    const intensity = 1 - (head - end) / tail;
    if (end <= 0 || intensity <= 0) return;
    const group = clusters[nodes[from].group];
    function contour(t, width, opacity) {
      const start = Math.max(0, head - tail * (1 - t));
      if (start >= end) return;
      ink.lineWidth = width / k;
      ink.globalAlpha = opacity;
      ink.setLineDash([end - start, route.length + 1]);
      ink.lineDashOffset = -(from === route.a ? start : route.length - end);
      ink.stroke(route.path);
    }
    ink.strokeStyle = group.tint;
    for (let i = 0; i < 20; i++) {
      const t = (i + 0.5) / 20;
      contour(t, 3 + 9 * (1 - t) ** 2, 0.024 * t);
    }
    for (let i = 0; i < 64; i++) {
      const t = (i + 0.5) / 64;
      contour(t, 0.55 + 2.55 * t, 0.072 * t);
    }
    ink.strokeStyle = group.tip;
    for (let i = 0; i < 16; i++) {
      const t = (i + 0.5) / 16;
      contour(0.74 + 0.26 * t, 1.9 - t, 0.22 * t);
    }
  }
  function drawLights(speed) {
    ink.setTransform(density, 0, 0, density, 0, 0);
    ink.clearRect(0, 0, W, H);
    ink.translate(W / 2, H / 2);
    ink.scale(k, k);
    ink.translate(-x, -y);
    ink.lineJoin = ink.lineCap = "round";
    ink.setLineDash([]);
    ink.lineWidth = 1 / k;
    ink.textAlign = "center";
    ink.textBaseline = "middle";
    ink.textRendering = "geometricPrecision";
    for (const [id, level] of lit) {
      const group = clusters[id];
      ink.globalAlpha = 0.22 * level;
      ink.strokeStyle = group.tint;
      ink.stroke(group.wires);
    }
    for (const runner of fading) streak(runner, speed);
    for (const runner of runners) streak(runner, speed);
    for (const [id, level] of lit) {
      const group = clusters[id];
      for (const n of group.members) {
        const size = fontSize(n),
          half = halfWidth(n, size) + 3;
        if (Math.abs(n.x - x) > W / (2 * k) + half || Math.abs(n.y - y) > H / (2 * k) + size) continue;
        ink.clearRect(n.x - half, n.y - size / 2 - 1.8, half * 2, size + 3.6);
        // Keep the entry label in its macro colour while runners pass.
        if (n.entry) continue;
        const passing = runners.some(
          (r) =>
            (r.from === n.id && r.distance < half + 8) ||
            (r.target === n.id && r.route.length - r.distance < half + 8),
        );
        ink.fillStyle = passing ? group.tip : group.tint;
        ink.globalAlpha = (passing || n.hub ? 1 : 0.55) * level;
        ink.font = (n.hub || n.degree >= 24 ? "bold " : "") + size + "px Menlo,monospace";
        ink.fillText(n.name, n.x, n.y);
      }
    }
  }
  function visible(px, py) {
    return (
      Math.abs(px - x) * k <= W / 2 &&
      Math.abs(py - y) * k <= H / 2 &&
      Math.hypot(px - x, py - y) * k <= radius
    );
  }
  // The ends of a long bridge can stay in the lens long after its light
  // has left. Locate the tip along the run, allowing for the rounded bends.
  function tipVisible({ route, from, distance }) {
    const p = route.points;
    let left = from === route.a ? distance : route.length - distance;
    for (let i = 2; i < p.length; i += 2) {
      const dx = p[i] - p[i - 2],
        dy = p[i + 1] - p[i - 1];
      const span = Math.abs(dx) + Math.abs(dy);
      if (span && left <= span) return visible(p[i - 2] + (dx * left) / span, p[i - 1] + (dy * left) / span);
      left -= span - cornerSaving(p, i, dx, dy);
    }
    return visible(p.at(-2), p.at(-1));
  }
  function startNearby() {
    let nearest,
      best = Infinity;
    for (const n of nodes) {
      if (!visible(n.x, n.y) || !exits[n.id].size) continue;
      const d = (n.x - x) ** 2 + (n.y - y) ** 2;
      if (d < best) {
        best = d;
        nearest = n;
      }
    }
    if (!nearest) return;
    flow.start(nearest.id);
  }

  function tick(elapsed, speed, zoom = 1) {
    if (runners.some(tipVisible)) away = 0;
    else away += elapsed;
    if (away > 900 || (!runners.length && !entry)) {
      if (entry) flow.start(entry.id);
      else startNearby();
      away = 0;
    }
    flow.advance(elapsed, speed, zoom);
    drawLights(speed);
  }
  function reset() {
    away = 0;
    flow.reset();
    ink.setTransform(1, 0, 0, 1, 0, 0);
    ink.clearRect(0, 0, ink.canvas.width, ink.canvas.height);
  }
  function setView(cx, cy, scale, w, h, pixels, lens = Infinity) {
    x = cx;
    y = cy;
    k = scale;
    W = w;
    H = h;
    radius = lens;
    density = pixels;
  }
  return { clusters, colors, fontSize, halfWidth, wires, wireColor, tick, reset, setView };
}
