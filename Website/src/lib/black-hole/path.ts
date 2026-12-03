// The whirlpool's path (BlackHole.range): each arm is r = e^(-PITCH * angle), in
// plane units (PLANE_RADIUS window widths), turning inward SPIN-wise.
export const PITCH = 0.38; // how fast it winds in: higher is looser, with fewer turns
export const DEPTH = 0.25; // how far the strips sway toward the viewer and away (keep DEPTH * SWAY under PITCH)
export const SWAY = 1; // how many times a turn they do
export const SPIN = -1; // inward anticlockwise, so the upper half reads upright
export const START_DEG = 200; // where the first arm's spiral starts (plane angle)
export const TILT_X_DEG = 12; // the plane's tilt away from the viewer: almost head-on
export const TILT_Z_DEG = 0; // and its turn in the page
export const PERSPECTIVE = 3; // camera distance, in plane radii
export const PLANE_RADIUS = 0.5; // the plane's unit, in window widths (capped by height)
export const PLANE_RADIUS_HEIGHT = 0.8;

const radians = Math.PI / 180;

/** A point of an arm (0, 1 or 2), in px from the centre, in a window of this size. */
export function armPoint(arm: number, angle: number, width: number, height: number) {
  const plane = Math.min(width * PLANE_RADIUS, height * PLANE_RADIUS_HEIGHT);
  const r = Math.exp(-PITCH * angle) / (1 + DEPTH * Math.cos(angle * SWAY));
  const turn = START_DEG * radians + (arm * 2 * Math.PI) / 3 + SPIN * angle + TILT_Z_DEG * radians;
  const y = r * Math.sin(turn);
  const scale = PERSPECTIVE / (PERSPECTIVE + y * Math.sin(TILT_X_DEG * radians));
  return { x: r * Math.cos(turn) * scale * plane, y: y * Math.cos(TILT_X_DEG * radians) * scale * plane };
}
