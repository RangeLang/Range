// The light that runs round a figure (the triangle, the square, the macro's
// base): one edge a beat, easing into each corner, so that it is on corner n
// exactly at beat n. The figures' shader and labels both follow this.

const smooth = (t: number) => t * t * (3 - 2 * t);

// How near a corner the light still lights its name, in edges; as the
// shader's own bloom at a corner (u_shape in song.svelte.ts).
const REACH = 0.42;

// How lit a corner's name is, 0 to 1, with the light `position` edges round.
export function cornerLight(position: number, corner: number, corners: number) {
  const beat = Math.floor(position);
  const head = beat + smooth(position - beat);
  const round = (((head - corner) % corners) + corners) % corners;
  const away = Math.min(round, corners - round);
  return smooth(1 - Math.min(1, away / REACH));
}
