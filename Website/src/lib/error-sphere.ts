/** Seconds the sphere takes to go round the error number once. */
const ROUND = 11;
/** Seconds its path takes to tilt from one way to the other and back. */
const TILT = 47;

/** Where the sphere is kept when nothing should move: out of sight. */
export const SPHERE_AWAY = { x: -2, y: 0 };

/**
 * Where the sphere on the error page is, measured from the number's centre in
 * widths and heights of the number (y grows upwards). It never stops: it goes
 * from one side to the other and back round on an oval that keeps tilting.
 * The background and the number both ask here, so they always agree.
 */
export function errorSphere(milliseconds: number) {
  const turn = (milliseconds / 1000 / ROUND) * Math.PI * 2;
  const tilt = (milliseconds / 1000 / TILT) * Math.PI * 2;
  return {
    x: -0.5 * Math.cos(turn),
    y: 0.3 * Math.sin(turn + 0.9 * Math.sin(tilt)),
  };
}
