// Examples/RangeApp/Samples/Mandelbrot.range again, line for line, so the page can print what the
// program would print for other numbers. Change one only together with the
// other, and check both against the compiler's program.
export type Picture = { width: number; height: number; centerX: number; centerY: number; zoom: number; detail: number; limit: number };

function flight(x: number, y: number, most: number) {
  let a = 0;
  let b = 0;
  for (let step = 0; step < most; step++) {
    if (a * a + b * b >= 4) return step;
    const next = a * a - b * b + x;
    b = 2 * a * b + y;
    a = next;
  }
  return most;
}

// Keep the opening in the editor palette, then blend in the moving
// colours. Reach full strength while the last lines are still on screen.
export function hueMix(progress: number) {
  const t = Math.max(0, Math.min(1, (progress - 0.12) / 0.75));
  return t * t * (3 - 2 * t);
}

// Let the choir's pitch lift the pace without changing the palette's range.
// Even at the highest pitch a full rotation takes at least eight seconds.
export function advanceHue(angle: number, seconds: number, progress: number, pitch: number) {
  // On the way back, settle on the original hues by the shortest arc.
  // Mixing opposite colours directly would turn the whole palette grey.
  if (progress <= 0.12) {
    const remaining = (angle + 540) % 360 - 180;
    const next = remaining * Math.exp(-14 * seconds);
    return Math.abs(next) < 0.1 ? 0 : next;
  }
  const degreesPerSecond = (12 + 33 * pitch) * (0.5 + 0.5 * hueMix(progress));
  return (angle + seconds * degreesPerSecond) % 360;
}

function shade(steps: number, of: number) {
  if (steps === of) return " ";
  if (steps > 20) return "@";
  if (steps > 10) return "#";
  if (steps > 6) return "*";
  if (steps > 3) return ":";
  return ".";
}

export function mandelbrot(picture: Picture) {
  const wide = 3.2 / picture.zoom;
  const tall = 2.4 / picture.zoom;
  let fewest = picture.limit;
  for (let row = 0; row < picture.height; row++) {
    for (let column = 0; column < picture.width; column++) {
      const x = picture.centerX + (column / picture.width - 0.5) * wide;
      const y = picture.centerY + (row / picture.height - 0.5) * tall;
      const steps = flight(x, y, fewest);
      if (steps < fewest) fewest = steps;
    }
  }
  const lines: string[] = [];
  for (let row = 0; row < picture.height; row++) {
    let line = "";
    for (let column = 0; column < picture.width; column++) {
      const x = picture.centerX + (column / picture.width - 0.5) * wide;
      const y = picture.centerY + (row / picture.height - 0.5) * tall;
      const steps = flight(x, y, fewest + picture.detail);
      line += shade(steps - fewest, picture.detail);
    }
    lines.push(line);
  }
  return lines.join("\n");
}

/** A number as Range reads a Float: always with a decimal point. */
export function float(value: number) {
  const text = String(value);
  return text.includes(".") ? text : `${text}.0`;
}

// --- Procedural infinite-depth renderer (BigInt reference + perturbation + rebasing) ---

export type DeepView = {
  cx: bigint;
  cy: bigint;
  shift: number;
  log2Zoom: number;
  width: number;
  height: number;
  detail: number;
  limit: number;
};

export type DeepFrame = {
  text: string;
  steps: Int32Array;
  fewest: number;
  limit: number;
};

export type SolverMomentum = {
  nx: number;
  ny: number;
  biasX: number;
  biasY: number;
};

const BASE_SHIFT = 64;

function numberToFixed(value: number, shift: number): bigint {
  // Split into integer + fractional part in float64 precision, then shift up.
  const scaled = Math.round(value * 2 ** 52);
  const delta = shift - 52;
  return delta >= 0 ? BigInt(scaled) << BigInt(delta) : BigInt(scaled) >> BigInt(-delta);
}

function addFloatToFixed(fixed: bigint, shift: number, offset: number): bigint {
  if (offset === 0) return fixed;
  // Convert small float64 offset cleanly into fixed-point at `shift` bits.
  const exp = Math.floor(Math.log2(Math.abs(offset)));
  const mantissa = Math.round(offset * 2 ** (52 - exp));
  const bitShift = shift + exp - 52;
  if (bitShift >= 0) {
    return fixed + (BigInt(mantissa) << BigInt(bitShift));
  }
  const rshift = -bitShift;
  if (rshift > 60) return fixed;
  return fixed + (BigInt(mantissa) >> BigInt(rshift));
}

function fixedToFloat(value: bigint, shift: number): number {
  const drop = shift - 53;
  if (drop <= 0) return Number(value) * 2 ** -shift;
  return Number(value >> BigInt(drop)) * 2 ** -53;
}

function ensurePrecision(view: DeepView) {
  const needed = Math.max(BASE_SHIFT, Math.ceil(view.log2Zoom) + 64);
  if (needed > view.shift) {
    const grow = BigInt(needed - view.shift);
    view.cx <<= grow;
    view.cy <<= grow;
    view.shift = needed;
  }
}

export function createDeepView(picture: Picture): DeepView {
  const shift = BASE_SHIFT;
  return {
    cx: numberToFixed(picture.centerX, shift),
    cy: numberToFixed(picture.centerY, shift),
    shift,
    log2Zoom: Math.log2(picture.zoom),
    width: picture.width,
    height: picture.height,
    detail: picture.detail,
    limit: picture.limit,
  };
}

function computeReferenceOrbit(cx: bigint, cy: bigint, shift: number, maxIter: number) {
  const refX = new Float64Array(maxIter + 1);
  const refY = new Float64Array(maxIter + 1);
  const shiftBig = BigInt(shift);
  const shiftMinusOne = shiftBig - 1n;
  let zx = 0n;
  let zy = 0n;
  let length = 1;
  for (let n = 0; n < maxIter; n++) {
    const rx = fixedToFloat(zx, shift);
    const ry = fixedToFloat(zy, shift);
    refX[n] = rx;
    refY[n] = ry;
    length = n + 1;
    if (rx * rx + ry * ry >= 4) break;
    const nextX = ((zx * zx - zy * zy) >> shiftBig) + cx;
    const nextY = ((zx * zy) >> shiftMinusOne) + cy;
    zx = nextX;
    zy = nextY;
  }
  return { refX, refY, length };
}

function perturbedFlight(
  refX: Float64Array,
  refY: Float64Array,
  refLen: number,
  dcx: number,
  dcy: number,
  most: number,
): number {
  let dzx = 0;
  let dzy = 0;
  let ref = 0;
  const lastRef = refLen - 1;
  for (let step = 0; step < most; step++) {
    const rx = refX[ref]!;
    const ry = refY[ref]!;
    const zx = rx + dzx;
    const zy = ry + dzy;
    const z2 = zx * zx + zy * zy;
    if (z2 >= 4) return step;
    if (ref > 0 && (z2 < dzx * dzx + dzy * dzy || ref >= lastRef)) {
      dzx = zx;
      dzy = zy;
      ref = 0;
      const nx = dzx * dzx - dzy * dzy + dcx;
      const ny = 2 * dzx * dzy + dcy;
      dzx = nx;
      dzy = ny;
      ref = 1;
    } else {
      const nx = 2 * (rx * dzx - ry * dzy) + (dzx * dzx - dzy * dzy) + dcx;
      const ny = 2 * (rx * dzy + ry * dzx) + 2 * dzx * dzy + dcy;
      dzx = nx;
      dzy = ny;
      ref++;
    }
  }
  return most;
}

export function renderDeep(view: DeepView): DeepFrame {
  ensurePrecision(view);
  const { width, height, detail } = view;
  const invZoom = 2 ** -view.log2Zoom;
  const wide = 3.2 * invZoom;
  const tall = 2.4 * invZoom;

  // Dynamic iteration budget grows smoothly with zoom depth so filaments stay sharp.
  const depthBudget = Math.min(view.limit, Math.max(200, Math.round(160 + view.log2Zoom * 42)));

  // Compute one high-precision reference orbit at the current center.
  const { refX, refY, length: refLen } = computeReferenceOrbit(view.cx, view.cy, view.shift, depthBudget + detail);

  // First pass: find the earliest escape in the frame (same adaptive shading as Mandelbrot.range).
  const raw = new Int32Array(width * height);
  let fewest = depthBudget;
  for (let row = 0; row < height; row++) {
    const dcy = (row / height - 0.5) * tall;
    const rowOffset = row * width;
    for (let col = 0; col < width; col++) {
      const dcx = (col / width - 0.5) * wide;
      const steps = perturbedFlight(refX, refY, refLen, dcx, dcy, fewest);
      raw[rowOffset + col] = steps;
      if (steps < fewest) fewest = steps;
    }
  }

  const limit = fewest + detail;
  const steps = new Int32Array(width * height);
  const lines: string[] = [];

  for (let row = 0; row < height; row++) {
    const dcy = (row / height - 0.5) * tall;
    const rowOffset = row * width;
    let line = "";
    for (let col = 0; col < width; col++) {
      const dcx = (col / width - 0.5) * wide;
      const prev = raw[rowOffset + col]!;
      const s = prev < fewest ? prev : perturbedFlight(refX, refY, refLen, dcx, dcy, limit);
      steps[rowOffset + col] = s;
      line += shade(s - fewest, detail);
    }
    lines.push(line);
  }

  return { text: lines.join("\n"), steps, fewest, limit };
}

function shadeBucket(relative: number, detail: number): number {
  if (relative >= detail) return 5;
  if (relative > 20) return 4;
  if (relative > 10) return 3;
  if (relative > 6) return 2;
  if (relative > 3) return 1;
  return 0;
}

/**
 * Constant-cost O(width * height) local information solver.
 * Inspects only the current frame's iteration grid, scores each cell's 3x3
 * neighborhood for boundary presence + local shade variety + gradient, and
 * steers the camera smoothly into the richest fractal boundary. Returns
 * mean visual saliency before the camera's position and heading biases.
 */
export function stepLocalSolver(view: DeepView, frame: DeepFrame, dt: number, momentum: SolverMomentum) {
  const { width, height, detail } = view;
  const { steps, fewest, limit } = frame;

  let bestScore = 0;
  let bestCol = width * 0.5;
  let bestRow = height * 0.5;
  let boundaryCells = 0;
  let saliency = 0;

  for (let row = 2; row < height - 2; row++) {
    for (let col = 2; col < width - 2; col++) {
      let hasInterior = false;
      let hasExterior = false;
      let bucketMask = 0;
      const centerStep = steps[row * width + col]!;

      for (let dr = -1; dr <= 1; dr++) {
        const rOff = (row + dr) * width;
        for (let dc = -1; dc <= 1; dc++) {
          const s = steps[rOff + col + dc]!;
          if (s >= limit) hasInterior = true;
          else hasExterior = true;
          bucketMask |= 1 << shadeBucket(s - fewest, detail);
        }
      }

      // Count distinct shade buckets in the 3x3 neighborhood.
      let distinct = 0;
      for (let m = bucketMask; m; m &= m - 1) distinct++;

      const grad =
        Math.abs(steps[row * width + col + 1]! - centerStep) +
        Math.abs(steps[row * width + col - 1]! - centerStep) +
        Math.abs(steps[(row + 1) * width + col]! - centerStep) +
        Math.abs(steps[(row - 1) * width + col]! - centerStep);

      let info = distinct * 7 + Math.min(36, grad * 0.45);
      if (hasInterior && hasExterior) {
        info += 42;
        boundaryCells++;
      } else if (distinct <= 1) {
        info = 0;
      }

      if (info <= 0) continue;
      saliency += info;

      // Normalized coordinates in [-1, 1] relative to frame center.
      const nx = (col / width - 0.5) * 2;
      const ny = (row / height - 0.5) * 2;
      const dist2 = nx * nx + ny * ny;
      const centerWeight = 1 / (1 + 2.4 * dist2);
      // Slight directional continuity breaks exact top/bottom symmetry cleanly.
      const align = 1 + 0.14 * (nx * momentum.biasX + ny * momentum.biasY);
      const score = info * centerWeight * align;

      if (score > bestScore) {
        bestScore = score;
        bestCol = col;
        bestRow = row;
      }
    }
  }

  const invZoom = 2 ** -view.log2Zoom;
  const wide = 3.2 * invZoom;
  const tall = 2.4 * invZoom;

  if (bestScore <= 0) {
    // Self-correct if we ever drifted into uniform space: pull back gently.
    view.log2Zoom = Math.max(Math.log2(1.3), view.log2Zoom - 2.4 * dt);
    return 0;
  }

  const targetNx = bestCol / width - 0.5;
  const targetNy = bestRow / height - 0.5;
  const smooth = 1 - Math.exp(-3.5 * dt);
  momentum.nx += (targetNx - momentum.nx) * smooth;
  momentum.ny += (targetNy - momentum.ny) * smooth;

  // Steer center smoothly toward the local maximum-information boundary cell.
  const steer = Math.min(0.45, 2.2 * dt);
  view.cx = addFloatToFixed(view.cx, view.shift, momentum.nx * wide * steer);
  view.cy = addFloatToFixed(view.cy, view.shift, momentum.ny * tall * steer);

  // Zoom faster when locked tightly onto boundary, slower while centering a target.
  const offCenter = Math.hypot(targetNx, targetNy);
  const zoomRate = boundaryCells > 0 ? Math.max(0.55, 1.45 - offCenter * 1.4) : 0.4;
  view.log2Zoom += zoomRate * dt;

  // Keep within float64 normal offset range (~1e280); practically endless (~10 min continuous).
  if (view.log2Zoom > 920) {
    view.log2Zoom = Math.log2(1.3);
    view.shift = BASE_SHIFT;
    view.cx = numberToFixed(-0.6, BASE_SHIFT);
    view.cy = numberToFixed(0, BASE_SHIFT);
    const angle = Math.atan2(momentum.biasY, momentum.biasX) + 1.1;
    momentum.biasX = Math.cos(angle);
    momentum.biasY = Math.sin(angle);
  }
  // Six possible shades, a capped gradient and the boundary bonus.
  return saliency / ((width - 4) * (height - 4) * (6 * 7 + 36 + 42));
}

/** Format a high-precision fixed-point coordinate as a decimal string for display. */
export function formatDeepCoord(value: bigint, shift: number, log2Zoom: number): string {
  const decimals = Math.max(2, Math.ceil(log2Zoom * Math.LOG10E * Math.LN2) + 3);
  const neg = value < 0n;
  const abs = neg ? -value : value;
  const scale = 10n ** BigInt(decimals);
  const scaled = (abs * scale + (1n << BigInt(shift - 1))) >> BigInt(shift);
  const intPart = scaled / scale;
  const fracPart = (scaled % scale).toString().padStart(decimals, "0").replace(/0+$/, "");
  const sign = neg && scaled !== 0n ? "-" : "";
  return `${sign}${intPart}.${fracPart || "0"}`;
}

/** Format 2^log2Zoom cleanly for display. */
export function formatDeepZoom(log2Zoom: number): string {
  const log10 = log2Zoom * Math.LOG10E * Math.LN2;
  if (log10 < 15) {
    const val = Number((2 ** log2Zoom).toPrecision(3));
    return float(val);
  }
  const exp = Math.floor(log10);
  const mantissa = (10 ** (log10 - exp)).toFixed(2);
  return `${mantissa}e${exp}`;
}
