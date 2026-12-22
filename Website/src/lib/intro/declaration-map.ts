import { createGraphInk, trace } from "./graph-ink.js";

// Produced from compiler reports by scripts/range-graph/render.ts --site.
// The site needs only the displayed routes and the labels at their ends.
type Snapshot = {
  width: number;
  height: number;
  focus: number;
  labels: [string, string, number, number, number, number, number, number][];
  routes: number[][];
};

export function declarationMap(data: Snapshot, canvas: HTMLCanvasElement, lights: HTMLCanvasElement) {
  const { width, height } = data;
  const nodes = data.labels.map(([name, kind, x, y, half, maxFont, group, degree], id) => ({
    id,
    name,
    kind,
    x,
    y,
    half,
    maxFont,
    group,
    degree,
    hub: maxFont > 14,
    entry: id === data.focus,
  }));
  const routes = data.routes.map(([a, b, weight, ...waypoints]) => {
    const start = nodes[a],
      end = nodes[b];
    const points = [start.x, start.y, ...waypoints, end.x, end.y];
    return { a, b, weight, points, local: start.group === end.group, path: trace(points) };
  });
  const ctx = canvas.getContext("2d")!;
  const ink = createGraphInk(nodes, routes, width, height, ctx, lights.getContext("2d")!);
  const colors: Record<string, string> = ink.colors;
  const focus = nodes[data.focus];
  const target = nodes[routes.find((route) => route.a === focus.id)!.b];
  const targetDistance = Math.hypot(target.x - focus.x, target.y - focus.y);
  let speed = 0;

  // Cache each octave once. All layers use graph coordinates, including
  // the extra margin needed while the next wider view fades in.
  const layers = new Map<number, { image: HTMLCanvasElement; left: number; top: number; step: number }>();
  let w = 0,
    h = 0,
    density = 1,
    diameter = 0,
    opening = 1,
    fit = 0,
    steps = 0;

  function measure() {
    if (w === canvas.clientWidth && h === canvas.clientHeight) return;
    w = canvas.clientWidth;
    h = canvas.clientHeight;
    layers.clear();
    density = Math.min(devicePixelRatio, 2, 3072 / Math.max(w, h));
    canvas.width = lights.width = Math.round(w * density);
    canvas.height = lights.height = Math.round(h * density);
    diameter = Math.min(w * 0.96, h * 0.96, 1080);
    // Keep the macro's Block target inside the opening vignette after each repack.
    opening = Math.min(2.5, (Math.min(250, diameter / 2) * 0.7) / targetDistance);
    // Keep the outermost labels inside the soft edge of the lens.
    fit = (diameter * 0.89) / width;
    steps = Math.max(1, Math.ceil(Math.log2(opening / fit)));
  }

  // The solver packs the entire disk around @main. Zoom without panning.
  function camera(t: number) {
    return { x: focus.x, y: focus.y, scale: opening ** (1 - t) * fit ** t };
  }

  function layer(index: number) {
    const cached = layers.get(index);
    if (cached) return cached;
    const { scale } = camera(index / steps);
    const far = camera(Math.min(1, (index + 1) / steps));
    const radius = (diameter / 2 + 1) / far.scale;
    const left = Math.max(0, far.x - radius),
      top = Math.max(0, far.y - radius);
    const right = Math.min(width, far.x + radius),
      bottom = Math.min(height, far.y + radius);
    const step = Math.min(scale * density, 2048 / Math.max(right - left, bottom - top));
    const image = document.createElement("canvas");
    image.width = Math.ceil((right - left) * step);
    image.height = Math.ceil((bottom - top) * step);
    const pen = image.getContext("2d")!;
    pen.scale(step, step);
    pen.translate(-left, -top);
    pen.lineCap = pen.lineJoin = "round";
    pen.lineWidth = 1 / scale;
    pen.strokeStyle = ink.wireColor;
    pen.stroke(ink.wires);
    pen.textAlign = "center";
    pen.textBaseline = "middle";
    pen.textRendering = "geometricPrecision";
    for (const n of nodes) {
      const size = ink.fontSize(n),
        half = ink.halfWidth(n, size) + 3;
      if (n.x + half < left || n.x - half > right || n.y + size < top || n.y - size > bottom) continue;
      pen.clearRect(n.x - half, n.y - size / 2 - 1.8, half * 2, size + 3.6);
      pen.font = (n.hub || n.degree >= 24 ? "bold " : "") + size + "px Menlo,monospace";
      pen.fillStyle = n.hub && !n.entry ? "#e1f2ff" : colors[n.kind] || "#acbfd7";
      if (n.entry) {
        const bounds = pen.measureText(n.name);
        const dy = (bounds.actualBoundingBoxAscent - bounds.actualBoundingBoxDescent) / 2;
        pen.fillText(n.name, n.x, n.y + dy);
      } else pen.fillText(n.name, n.x, n.y);
    }
    const result = { image, left, top, step };
    layers.set(index, result);
    return result;
  }

  function prepare(reduced: boolean, signal: AbortSignal) {
    measure();
    let index = reduced ? steps : 0;
    function next() {
      if (signal.aborted || index > steps) return;
      layer(index++);
      if (index <= steps) requestAnimationFrame(next);
    }
    requestAnimationFrame(next);
  }

  function project(t: number) {
    measure();
    const { x, y, scale } = camera(t);
    const lens = Math.min(250, diameter / 2) * (1 - t) + (diameter / 2) * t;
    ink.setView(x, y, scale, w, h, density, lens);
    speed = Math.min(4.2, (0.19 + 0.19 * t) / scale);
    ctx.setTransform(density, 0, 0, density, 0, 0);
    ctx.clearRect(0, 0, w, h);
    ctx.translate(w / 2, h / 2);
    ctx.scale(scale, scale);
    ctx.translate(-x, -y);
    const position = t * steps;
    const index = Math.floor(position);
    function draw(i: number, opacity: number) {
      if (opacity < 0.001) return;
      const { image, left, top, step } = layer(i);
      ctx.globalAlpha = opacity;
      ctx.drawImage(image, left, top, image.width / step, image.height / step);
    }
    ctx.globalCompositeOperation = "source-over";
    draw(index, 1 - (position - index));
    ctx.globalCompositeOperation = "lighter";
    draw(index + 1, position - index);
    return lens;
  }
  return {
    prepare,
    project,
    reset: ink.reset,
    tick: (elapsed: number, zoom: number) => ink.tick(elapsed, speed, zoom),
  };
}
