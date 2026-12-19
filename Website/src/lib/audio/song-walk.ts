// The walk: while the black hole is on screen the song moves along a long
// loop of steps. The walk never changes mode: the
// whirlpool is in the song's one key throughout, and its shape
// comes from one long sparse pause in every lap.
// One step is 3 triangle beats (12 ticks).

export const WALK_STEP_TICKS = 12; // 3 triangle beats
// Sides of the loop, in steps (a lap of 16).
export const WALK_PATTERN: readonly { steps: number; pause?: boolean }[] = [
  { steps: 10 },
  { steps: 6, pause: true },
];
// On the long pause only these beats of each 8 keep their onsets:
// a sparse pattern E(3, 8).
export const WALK_REST_PULSES = euclid(3, 8);
// Bjorklund / Bresenham: k onsets spread as evenly as possible over n.
export function euclid(k: number, n: number): boolean[] {
  return Array.from({ length: n }, (_, index) => Math.floor(((index + 1) * k) / n) !== Math.floor((index * k) / n));
}

// The walk's one state.
const state = {
  walking: false,
  side: 0, // the loop side
  stepsLeft: 0, // steps left on this side of the loop
  ticksIntoStep: 0,
};
// Turned on and off by the black hole section as it comes on and off screen.
export function setWalkActive(active: boolean) {
  if (active === state.walking) return;
  Object.assign(state, { walking: active, side: 0, stepsLeft: WALK_PATTERN[0].steps, ticksIntoStep: 0 });
}

export function walkTick() {
  if (!state.walking) return;
  state.ticksIntoStep += 1;
  if (state.ticksIntoStep < WALK_STEP_TICKS) return;
  state.ticksIntoStep = 0;
  state.stepsLeft -= 1;
  if (state.stepsLeft === 0) {
    state.side = (state.side + 1) % WALK_PATTERN.length;
    state.stepsLeft = WALK_PATTERN[state.side].steps;
  }
}

// Whether an onset on this beat plays: on the long pause only the sparse
// pulses keep theirs.
export function walkOnsetAllowed(beat: number) {
  if (!state.walking || !WALK_PATTERN[state.side].pause) return true;
  return WALK_REST_PULSES[((beat % WALK_REST_PULSES.length) + WALK_REST_PULSES.length) % WALK_REST_PULSES.length];
}
