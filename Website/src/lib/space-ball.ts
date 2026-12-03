/** The white ball on the processor, in window px (SpaceBall.svelte places it). */
export const spaceBall = { x: 0, y: 0, radius: 0 };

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
