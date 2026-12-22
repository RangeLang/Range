// Opposing pairs keep the chord's average pitch centred. Bass stays fixed.
export const colorDriftCents = [-4, 7, -7, 4] as const;

// Thing's progress stays at one after its centre passes. Measure the ink
// instead, in either direction, with a soft edge over a third of a screen.
export function thingWindow(top: number, bottom: number, height: number) {
  if (height <= 0 || bottom <= top) return 0;
  const t = Math.min(1, Math.max(0, 3 * Math.min(bottom, height - top) / height));
  return t * t * (3 - 2 * t);
}

export function colorPresence(normal: number, thing: number) {
  // The normal score is silent at Thing. Let just the quiet chord through.
  return Math.max(normal, 0.28 * thing);
}
