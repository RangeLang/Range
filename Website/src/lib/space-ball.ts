/** The white ball on the processor, in window px (SpaceBall.svelte places it). */
export const spaceBall = { x: 0, y: 0, radius: 0 };

/** The ball of space itself while it is a plain circle, in window px
    (radius 0 otherwise). What it lies over is seen inverted: white as dark. */
export const spaceCircle = { x: 0, y: 0, radius: 0 };

// Where the ball of space is across the window: -1 its left edge, 1 its right.
let side = 0;
const listeners = new Set<(side: number) => void>();

export function setSpacePan(next: number) {
  next = Math.max(-1, Math.min(1, next)) || 0;
  if (next === side || (Math.abs(next - side) < 0.005 && next !== 0)) return;
  side = next;
  for (const listener of listeners) listener(side);
}

export function onSpacePan(listener: (side: number) => void) {
  listeners.add(listener);
  listener(side);
  return () => void listeners.delete(listener);
}

// A circle as an SVG path, in four quarters. Not in two halves: a half's ends
// are a whole diameter apart, and where rounding brings them 0.01px nearer
// than that, the arc must move its middle to fit: by 2px for a circle of 400,
// back and forth as the digits fall while the circle slowly grows.
export function circlePath(x: number, y: number, radius: number) {
  const r = radius.toFixed(2);
  const arc = `a${r} ${r} 0 0 1`;
  return `M${(x - Number(r)).toFixed(2)} ${y.toFixed(2)}${arc} ${r} -${r}${arc} ${r} ${r}${arc} -${r} ${r}${arc} -${r} -${r}Z`;
}
