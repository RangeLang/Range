<script module lang="ts">
  import nodes from "$lib/generated/view-graph.json";

  import { project, drop } from "./graph-lights";

  // Keep View at the centre of the lens. Within the compiler, place related
  // sources together, leaving the independent output code farther away.
  // Equal displacement along both isometric axes moves the compiler straight up.
  const gap = 24;
  const size = 201 + gap;
  const middle = 100;
  const span = 2 * (middle + 1);
  const x = (cell: number) => cell % size;
  const y = (cell: number) => Math.floor(cell / size);
  const compiler = [
    { name: "MachO", left: 2, top: 4, cols: 16, rows: 16 },
    { name: "Sha256", left: 6, top: 46, cols: 11, rows: 8 },
    { name: "Names", left: 42, top: 24, cols: 18, rows: 17 },
    { name: "Lexer", left: 86, top: 30, cols: 12, rows: 11 },
    { name: "GraphIndex", left: 74, top: 4, cols: 10, rows: 8 },
    { name: "Outline", left: 44, top: 2, cols: 10, rows: 9 },
    { name: "Driver", left: 102, top: 4, cols: 10, rows: 9 },
    { name: "Project", left: 114, top: 34, cols: 6, rows: 7 },
    { name: "Roles", left: 12, top: 76, cols: 10, rows: 8 },
    { name: "Checks", left: 40, top: 72, cols: 6, rows: 17 },
  ];
  for (const island of compiler) {
    island.left -= gap;
    island.top -= gap;
  }
  const islands = [
    ...compiler,
    { name: "View", left: 54, top: 68, cols: 46, rows: 32 },
    { name: "Core", left: 14, top: 128, cols: 16, rows: 14 },
    { name: "Types", left: 64, top: 156, cols: 6, rows: 6 },
    { name: "GPU", left: 30, top: 178, cols: 6, rows: 4 },
    { name: "Macros", left: 148, top: 30, cols: 16, rows: 12 },
    { name: "Grammar", left: 164, top: 76, cols: 10, rows: 7 },
    { name: "Functions", left: 164, top: 114, cols: 5, rows: 4 },
    { name: "Command", left: 126, top: 16, cols: 6, rows: 6 },
  ];
  // Frame the full footprint, including the compiler heading above View.
  const compilerY = project(-middle - gap, -middle - gap, 0)[1] - 4;
  const leftX = Math.min(...islands.map(({ left, top, rows }) =>
    project(left - middle, top + 2 * rows - middle, 0)[0]));
  const rightX = Math.max(...islands.map(({ left, top, cols }) =>
    project(left + 2 * cols - middle, top - middle, 0)[0]));
  const mapCenterX = (leftX + rightX) / 2;
  const bottomY = Math.max(...islands.map(({ left, top, cols, rows }) =>
    project(left + 2 * cols - middle, top + 2 * rows - middle, drop)[1]));
  const mapCenterY = (compilerY + bottomY) / 2;
  function moduleFor(file: string) {
    if (file.startsWith("View/")) return "View";
    const group = file.split("/")[1];
    if (group !== "Compiler") return group === "Gpu" ? "GPU" : group;
    const source = file.split("/").pop()!.replace(".range", "");
    if (source === "Main") return "Driver";
    if (["Adjacent", "Pairs", "Separators", "Seen"].includes(source)) return "Checks";
    return source;
  }
  const groups = nodes.map(n => moduleFor(n.file));
  const members = new Map(islands.map(island => [island.name, [] as number[]]));
  groups.forEach((name, i) => members.get(name)!.push(i));
  // Minimize the length of cross-module references without overlapping
  // rectangles or moving the central cutout. Swaps must fit both plots.
  const compilerNames = new Set(compiler.map(island => island.name));
  const links = nodes.flatMap((node, i) => node.refs
    .filter(j => groups[i] !== groups[j] && compilerNames.has(groups[i]) && compilerNames.has(groups[j]))
    .map(j => [groups[i], groups[j]]));
  function cost() {
    const locations = new Map(islands.map(island => [island.name, island]));
    let total = 0;
    for (const [from, to] of links) {
      const a = locations.get(from)!, b = locations.get(to)!;
      total += Math.abs(a.left + a.cols - b.left - b.cols)
        + Math.abs(a.top + a.rows - b.top - b.rows);
    }
    return total;
  }
  let best = cost();
  for (const [i, a] of compiler.entries()) {
    for (const b of compiler.slice(i + 1)) {
      if (members.get(a.name)!.length > b.cols * b.rows ||
          members.get(b.name)!.length > a.cols * a.rows) continue;
      [a.name, b.name] = [b.name, a.name];
      const next = cost();
      if (next < best) best = next;
      else [a.name, b.name] = [b.name, a.name];
    }
  }
  const cells = new Array<number>(nodes.length);
  const closed = new Uint8Array(size * size).fill(1);
  const index = (u: number, v: number) => (v + gap) * size + u + gap;
  function open(left: number, top: number, right: number, bottom: number) {
    for (let row = top; row <= bottom; row++) {
      closed.fill(0, index(left, row), index(right, row) + 1);
    }
  }
  open(36, 42, 170, 42);
  open(36, 42, 36, 178);
  open(36, 118, 170, 118);
  open(36, 162, 70, 162);
  open(170, 42, 170, 118);
  open(132, 28, 132, 68);
  // Internal lanes move with the compiler. Bridges span the open space.
  function compilerLane(left: number, top: number, right: number, bottom: number) {
    open(left - gap, top - gap, right - gap, bottom - gap);
  }
  compilerLane(36, 42, 126, 42);
  compilerLane(36, 42, 36, 84);
  compilerLane(22, 54, 36, 54);
  compilerLane(22, 84, 52, 84);
  compilerLane(18, 36, 18, 46);
  compilerLane(54, 20, 54, 24);
  compilerLane(84, 20, 84, 42);
  compilerLane(112, 22, 112, 42);
  open(126 - gap, 42 - gap, 126, 42 - gap);
  open(64 - gap, 54 - gap, 64 - gap, 68);
  open(52 - gap, 84 - gap, 52 - gap, 118);
  const hubs: number[] = [];
  const cutout = (u: number, v: number) => Math.abs(u - middle) <= 25 && Math.abs(v - middle) <= 13;
  for (const { name, left, top, cols, rows } of islands) {
    const ids = members.get(name)!;
    open(left, top, left + 2 * cols, top + 2 * rows);
    const slots: number[] = [];
    for (let slot = 0; slot < cols * rows; slot++) {
      const row = Math.floor(slot / cols);
      const col = row % 2 ? cols - 1 - slot % cols : slot % cols;
      const u = left + col * 2 + 1, v = top + row * 2 + 1;
      if (!cutout(u, v)) slots.push(index(u, v));
    }
    if (ids.length > slots.length) throw new Error(`Expand ${name} on the Range map`);
    // Each patch of the surface shares one interior junction. Choose an
    // open lane near its centre, even where View wraps around the opening.
    const patches = new Map<number, number[]>();
    const across = Math.ceil(cols / 9), down = Math.ceil(rows / 9);
    ids.forEach((id, i) => {
      const cell = slots[Math.floor(i * slots.length / ids.length)];
      cells[id] = cell;
      const col = Math.floor((x(cell) - gap - left) * across / (2 * cols));
      const row = Math.floor((y(cell) - gap - top) * down / (2 * rows));
      const key = row * across + col;
      if (!patches.has(key)) patches.set(key, []);
      patches.get(key)!.push(id);
    });
    for (const patch of patches.values()) {
      const cx = patch.reduce((sum, id) => sum + x(cells[id]), 0) / patch.length;
      const cy = patch.reduce((sum, id) => sum + y(cells[id]), 0) / patch.length;
      const distance = (cell: number) => Math.hypot(x(cell) - cx, y(cell) - cy);
      const hub = patch.map(id => cells[id] - size - 1)
        .reduce((a, b) => distance(a) < distance(b) ? a : b);
      for (const id of patch) hubs[id] = hub;
    }
  }
  for (let i = 0; i < closed.length; i++) if (cutout(x(i) - gap, y(i) - gap)) closed[i] = 1;
  for (const cell of cells) closed[cell] = 1;
  const previous = new Int32Array(size * size);
  const queue = new Int32Array(size * size);

  // Shortest orthogonal route, never through another declaration or #graph.
  function route(start: number, end: number) {
    previous.fill(-1);
    previous[start] = start;
    queue[0] = start;
    let count = 1;
    for (let i = 0; i < count && previous[end] < 0; i++) {
      const cell = queue[i];
      for (const step of directions) {
        const next = cell + step;
        if (previous[next] !== -1 || (next !== end && closed[next])) continue;
        if (Math.abs(x(next) - x(cell)) > 1) continue;
        previous[next] = cell;
        queue[count++] = next;
      }
    }
    if (previous[end] < 0) throw new Error("Disconnected Range map layout");
    const path = [end];
    for (let cell = end; cell !== start;) {
      const step = previous[cell] - cell;
      do cell += step; while (previous[cell] - cell === step);
      path.push(cell);
    }
    return path;
  }

  const directions = [-size, size, -1, 1];
  // Root declarations below, members above. Only the shared junctions
  // descend into the middle of the volume, not every individual link.
  const plane = size * size;
  const position = (cell: number) => project(
    x(cell % plane) - gap - middle, y(cell % plane) - gap - middle,
    Math.floor(cell / plane) * drop / 2,
  );
  const branches = nodes.map((node, id) => {
    const surface = node.parent < 0 ? 2 * plane : 0;
    // route returns its destination first.
    const branch = route(hubs[id], cells[id]).map(cell => cell + surface);
    branch.push(hubs[id] + plane);
    return branch;
  });
  const trunks = new Map<number, number[]>();
  function spatialRoute(from: number, to: number) {
    const a = branches[from], b = branches[to];
    const start = hubs[from], end = hubs[to];
    if (start === end) {
      // Turn at the first common branch rather than retracing the stem.
      let shared = 1;
      while (a[a.length - shared - 1] === b[b.length - shared - 1]) shared++;
      return [...a.slice(0, a.length - shared + 1), ...b.slice(0, -shared).reverse()];
    }
    const key = start * plane + end;
    if (!trunks.has(key)) {
      const trunk = route(end, start).slice(1, -1).map(cell => cell + plane);
      trunks.set(key, trunk);
      trunks.set(end * plane + start, trunk.slice().reverse());
    }
    return [...a, ...trunks.get(key)!, ...b.slice().reverse()];
  }
  const neighbors = nodes.map(() => new Map<number, number[]>());
  const paths = { holds: "", uses: "", bridges: "", links: 0 };
  for (const [i, node] of nodes.entries()) {
    for (const j of [node.parent, ...node.refs]) {
      if (j < 0 || neighbors[i].has(j)) continue;
      const reference = j !== node.parent && nodes[j].parent !== i;
      const path = spatialRoute(j, i);
      neighbors[i].set(j, path.slice().reverse());
      neighbors[j].set(i, path);
      const d = `M${path.map(cell => position(cell).join(" ")).join(" ")}`;
      if (groups[i] !== groups[j]) paths.bridges += d;
      else if (reference) paths.uses += d;
      else paths.holds += d;
      paths.links++;
    }
  }

  // Start in the largest connected component. A spelling like "present"
  // can also name an unrelated declaration in a different source.
  const seen = new Set<number>();
  let component: number[] = [];
  for (const root of nodes.keys()) {
    if (seen.has(root)) continue;
    const group = [root];
    seen.add(root);
    for (const i of group) {
      for (const j of neighbors[i].keys()) {
        if (seen.has(j)) continue;
        seen.add(j);
        group.push(j);
      }
    }
    if (group.length > component.length) component = group;
  }
  function length(a: number, b: number) {
    const [ax, ay] = position(a), [bx, by] = position(b);
    return Math.hypot(ax - bx, ay - by);
  }
  const leaves = component.filter(i => neighbors[i].size === 1 && nodes[i].file.startsWith("View/"));
  function lead(i: number) {
    const [path] = neighbors[i].values();
    return path.reduce((sum, cell, k) => k ? sum + length(path[k - 1], cell) : sum, 0);
  }
  const start = leaves.sort((a, b) => lead(b) - lead(a))[0] ?? component[0];
</script>

<script lang="ts">
  import { onMount } from "svelte";
  import { pageScroll } from "$lib/layout/page-scroll";
  import { getIntroduction } from "./introduction";
  import { createGraphLights } from "./graph-lights";

  const { places, song } = getIntroduction()!;
  const maxLights = 4;
  let canvas: HTMLCanvasElement;
  let map: SVGSVGElement;
  let raster: HTMLCanvasElement;
  let graph: HTMLDivElement;
  let zoom = 1;
  let overview = 1;
  let centerX = 0;
  let centerY = 0;
  onMount(() => {
    // WebKit retessellates thousands of SVG connections on every zoom step.
    // Cache the static strokes once; labels and traveling lights stay live.
    if (pageScroll.inView) return;
    const context = raster.getContext("2d");
    if (!context) return;
    const size = Math.min(2048, Math.ceil(Math.max(screen.width, screen.height) * 2));
    raster.width = raster.height = size;
    context.translate(size / 2, size / 2);
    context.scale(size / span, size / span);
    for (const path of map.querySelectorAll("path")) {
      const style = getComputedStyle(path);
      context.strokeStyle = style.stroke;
      context.globalAlpha = Number(style.strokeOpacity);
      context.lineWidth = parseFloat(style.strokeWidth);
      context.stroke(new Path2D(path.getAttribute("d")!));
    }
    map.style.opacity = "0";
    raster.style.display = "block";
  });
  onMount(() => {
    const reduced = matchMedia("(prefers-reduced-motion: reduce)");
    let start = 0;
    let travel = 0;
    let lastOffset = -1;
    const ease = (fraction: number) => {
      const t = Math.max(0, Math.min(1, fraction));
      return t * t * (3 - 2 * t);
    };
    function draw() {
      // Spend the extra section height on zoom alone. At either end the
      // stage moves with the page again, without intercepting scroll input.
      const distance = pageScroll.y - start;
      const offset = Math.max(0, Math.min(travel, distance));
      // Open the room from the first glimpse of the stage through the full
      // overview, even while the close-up itself is still at a fixed scale.
      const viewport = window.innerHeight;
      song.setGraphSpace(ease((distance + viewport) / (viewport + travel)));
      if (offset === lastOffset) return;
      lastOffset = offset;
      graph.style.setProperty("--focus-offset", `${offset}px`);
      overview = travel ? ease(offset / travel) : 1;
      zoom = 2.55 ** (1 - overview);
      centerX = mapCenterX * overview;
      centerY = mapCenterY * overview;
      graph.style.setProperty("--shift-x", `${-100 * centerX / span}%`);
      graph.style.setProperty("--shift-y", `${-100 * centerY / span}%`);
      graph.style.setProperty("--zoom", zoom.toFixed(4));
      graph.style.setProperty("--overview", overview.toFixed(3));
    }
    function measure() {
      const box = graph.getBoundingClientRect();
      const height = canvas.getBoundingClientRect().height;
      start = box.top + pageScroll.y;
      travel = reduced.matches ? 0 : Math.max(0, box.height - height);
      lastOffset = -1;
      draw();
    }
    const sizes = new ResizeObserver(measure);
    sizes.observe(graph.closest("range-essay-page") ?? graph);
    sizes.observe(canvas);
    const unsubscribe = pageScroll.subscribe(draw);
    reduced.addEventListener("change", measure);
    measure();
    return () => {
      unsubscribe();
      song.setGraphSpace(0);
      sizes.disconnect();
      reduced.removeEventListener("change", measure);
    };
  });
  onMount(() => {
    const reduced = matchMedia("(prefers-reduced-motion: reduce)");
    const lights = createGraphLights(canvas, span);
    if (!lights) return;
    type TrailPoint = { x: number; y: number; at: number };
    type Runner = { from: number; target: number; path: number[]; segment: number; distance: number; trail: TrailPoint[] };
    const active: Runner[] = [];
    const fading: TrailPoint[][] = [];
    let clock = 0;
    const persistence = 340;
    // The arriving runner has already been removed. At a fork, only
    // allow outcomes that leave between one and maxLights runners.
    function depart(from: number, previous = -1, distance = 0, trail: TrailPoint[] = []) {
      const exits = [...neighbors[from].keys()].filter(id => id !== previous);
      if (!exits.length && previous >= 0) exits.push(previous);
      if (exits.length >= 2 && active.length > 0 &&
          (active.length + 2 > maxLights || Math.random() < 0.5)) {
        fading.push(trail);
        return;
      }
      const count = Math.min(2, exits.length);
      for (let i = 0; i < count; i++) {
        const [target] = exits.splice(Math.floor(Math.random() * exits.length), 1);
        active.push({ from, target, path: neighbors[from].get(target)!, segment: 0, distance,
          trail: i === 0 ? trail : trail.slice(-1) });
      }
    }
    const [startX, startY] = position(branches[start][0]);
    depart(start, -1, 0, [{ x: startX, y: startY, at: 0 }]);

    let frame = 0;
    let last = 0;
    let visible = false;
    const advance = (now: number) => {
      const elapsed = Math.min(50, Math.max(0, now - last));
      clock += elapsed;
      const speed = 0.019 + (0.14 - 0.019) * overview;
      const travel = elapsed * speed;
      last = now;
      lights.clear(zoom, centerX, centerY);
      // A crossing is not a junction. Split only at the end of an edge.
      for (const pulse of active) pulse.distance += travel;
      for (let i = 0; i < active.length;) {
        const pulse = active[i];
        while (pulse.segment < pulse.path.length - 1) {
          const a = pulse.path[pulse.segment];
          const b = pulse.path[pulse.segment + 1];
          const span = length(a, b);
          if (pulse.distance < span) break;
          pulse.distance -= span;
          pulse.segment++;
          const [px, py] = position(b);
          pulse.trail.push({ x: px, y: py, at: clock - pulse.distance / speed });
        }
        if (pulse.segment === pulse.path.length - 1) {
          active.splice(i, 1);
          depart(pulse.target, pulse.from, pulse.distance, pulse.trail);
        } else {
          i++;
        }
      }
      // One continuous gradient per straight segment, including corners
      // crossed between frames.
      const streak = (trail: TrailPoint[]) => {
        while (trail.length > 1 && trail[1].at < clock - persistence) trail.shift();
        for (let i = 1; i < trail.length; i++) {
          const a = trail[i - 1], b = trail[i];
          lights.draw(a.x, a.y, b.x, b.y, (clock - a.at) / persistence, (clock - b.at) / persistence);
        }
      };
      for (let i = fading.length - 1; i >= 0; i--) {
        const trail = fading[i];
        if (clock - trail[trail.length - 1].at >= persistence) fading.splice(i, 1);
        else streak(trail);
      }
      for (const pulse of active) {
        const [ax, ay] = position(pulse.path[pulse.segment]);
        const [bx, by] = position(pulse.path[pulse.segment + 1]);
        const span = Math.hypot(bx - ax, by - ay);
        const dx = (bx - ax) / span, dy = (by - ay) / span;
        const px = ax + dx * pulse.distance, py = ay + dy * pulse.distance;
        pulse.trail.push({ x: px, y: py, at: clock });
        streak(pulse.trail);
        pulse.trail.pop();
      }
      frame = requestAnimationFrame(advance);
    };
    function sync() {
      cancelAnimationFrame(frame);
      if (!visible || reduced.matches) return;
      last = performance.now();
      frame = requestAnimationFrame(advance);
    }
    const observer = new IntersectionObserver(([entry]) => {
      visible = entry.isIntersecting;
      sync();
    });
    observer.observe(canvas);
    reduced.addEventListener("change", sync);
    return () => {
      observer.disconnect();
      reduced.removeEventListener("change", sync);
      cancelAnimationFrame(frame);
      lights.destroy();
    };
  });
</script>

<div class="graph" bind:this={graph} {@attach places.at("viewGraph")}>
  <div class="stage">
  <svg bind:this={map} viewBox={`${-middle - 1} ${-middle - 1} ${span} ${span}`} role="img"
    aria-label="An isometric map of Range declarations. Light splits along containment and reference links.">
    <path class="bridges" d={paths.bridges} />
    <path class="uses" d={paths.uses} />
    <path class="holds" d={paths.holds} />
  </svg>
  <canvas class="raster" bind:this={raster} aria-hidden="true"></canvas>
  <canvas class="lights" bind:this={canvas} aria-hidden="true"></canvas>
  <svg class="labels" viewBox="-101 -101 202 202" aria-hidden="true">
    <text class="compiler" y={compilerY} text-anchor="middle">Compiler</text>
    {#each islands as island}
      {@const origin = project(island.left - middle, island.top - middle, 0)}
      <g transform={`translate(${origin.join(" ")}) rotate(30) skewX(-30) scale(1 .866)`}>
        <text y="-1.2">{island.name}</text>
      </g>
    {/each}
  </svg>
  <div class="caption">
    Range · {nodes.length} declarations · {paths.links} connections
  </div>
  </div>
</div>

<style>
  .graph {
    width: 100vw;
    margin-left: calc(50% - 50vw);
    height: calc(var(--intro-height, 100dvh) + 100svh);
    --diameter: min(98vw, var(--intro-height, 100dvh), 1080px);
  }
  .stage {
    height: var(--intro-height, 100dvh);
    display: grid;
    grid-template: 100% / 100%;
    place-items: center;
    position: relative;
    translate: 0 var(--focus-offset, 0px);
    /* Keep the lens centered in the figure. Open it as the map recedes so the
       outer modules and their labels are clear at overview scale. */
    --lens: calc(var(--diameter) * (0.50 + var(--overview, 1) * 0.18));
    mask-image: radial-gradient(circle var(--lens) at center,
      black 48%, rgb(0 0 0 / .96) 59%, rgb(0 0 0 / .8) 68%,
      rgb(0 0 0 / .48) 77%, rgb(0 0 0 / .17) 86%,
      rgb(0 0 0 / .03) 94%, transparent 100%);
  }
  :global(.nativeIntro) .stage {
    position: sticky;
    top: 0;
    translate: none;
  }
  /* Rasterize the vectors at their final size, not as a scaled-up layer.
     The light canvas covers just the window and projects the same zoom. */
  svg {
    grid-area: 1 / 1;
    translate: var(--shift-x, 0%) var(--shift-y, 0%);
    width: calc(var(--diameter) * var(--zoom, 1));
    max-width: none;
    shape-rendering: geometricPrecision;
    text-rendering: geometricPrecision;
  }
  .raster {
    display: none;
    width: var(--diameter);
    height: var(--diameter);
    transform: scale(var(--zoom, 1)) translate(var(--shift-x, 0%), var(--shift-y, 0%));
    will-change: transform;
  }
  canvas {
    grid-area: 1 / 1;
    width: 100%;
    height: 100%;
    pointer-events: none;
  }
  .labels {
    pointer-events: none;
    fill: currentColor;
    font: 600 calc(2.6px / var(--zoom, 1)) var(--font-geist-mono), monospace;
  }
  .compiler { font-size: calc(3.6px / var(--zoom, 1)); }
  path {
    fill: none;
    stroke: var(--range);
    stroke-width: 0.25;
    stroke-linejoin: miter;
    pointer-events: none;
  }
  .bridges { stroke-opacity: .13; }
  .uses { stroke-opacity: .26; }
  .holds { stroke-opacity: 0.7; }
  @media (prefers-reduced-motion: reduce) {
    .graph { height: var(--intro-height, 100dvh); }
    .lights { visibility: hidden; }
  }
  .caption {
    opacity: var(--overview, 1);
    position: absolute;
    top: calc(50% + var(--diameter) * 0.33 + 0.5em);
    font: 13px var(--font-geist-mono), monospace;
    text-align: center;
  }
</style>
