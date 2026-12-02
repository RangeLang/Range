// The walk: while the black hole is on screen the song moves along a long
// loop of steps, the strip's position. It never changes mode: George tried
// the changes between modes by ear and liked none of them (2 December 2026),
// so the song stays in its home key, G mixolydian, and its shape comes from
// one long sparse pause in every lap.
// The scale is chosen in the local panel (song-key.ts).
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
// The loop is this many laps, closed: the score on the black hole's strip.
export const WALK_LOOP_LAPS = 3;
// Curved time: the black hole's space stretches toward its centre, so an
// event on the strip (a pin) is met again at each inner ring, at intervals
// that grow by DILATION: 1, 1.5, 2.25 … walk steps.
export const DILATION = 1.5;
export const RING_FIRST_STEPS = 1; // from the outer ring to the second
export const RING_COUNT = 4; // the outer ring and three inner ones
export const RING_QUANTIZE = true; // each crossing on the nearest tick
// Ticks from the outer ring to each ring: 0, 12, 30, 57.
export const RING_TICKS = Array.from({ length: RING_COUNT }, (_, ring) => {
  const steps = (RING_FIRST_STEPS * (DILATION ** ring - 1)) / (DILATION - 1);
  const ticks = steps * WALK_STEP_TICKS;
  return RING_QUANTIZE ? Math.round(ticks) : ticks;
});

// Bjorklund / Bresenham: k onsets spread as evenly as possible over n.
export function euclid(k: number, n: number): boolean[] {
  return Array.from({ length: n }, (_, index) => Math.floor(((index + 1) * k) / n) !== Math.floor((index * k) / n));
}

// The loop the strip carries: its sides, lap by lap.
export const walkLoop = Array.from({ length: WALK_LOOP_LAPS }, () => WALK_PATTERN).flat();

// The walk's one state.
const state = {
  walking: false,
  side: 0, // the loop side
  stepsLeft: 0, // steps left on this side of the loop
  loopSteps: 0, // steps along the loop (the strip's position)
  ticksIntoStep: 0,
};
let lastTickAt = 0;
let tickSeconds = 0.15;
let clock: (() => number) | undefined;

// Turned on and off by the black hole section as it comes on and off screen.
export function setWalkActive(active: boolean) {
  if (active === state.walking) return;
  Object.assign(state, { walking: active, side: 0, stepsLeft: walkLoop[0].steps, loopSteps: 0, ticksIntoStep: 0 });
}

// Called on every transport tick. `at` is the tick's audio time, `now`
// reads the audio clock as heard, `seconds` is one tick's length.
export function walkTick(at?: number, now?: () => number, seconds?: number) {
  if (!state.walking) return;
  if (at !== undefined) lastTickAt = at;
  if (now) clock = now;
  if (seconds) tickSeconds = seconds;
  state.ticksIntoStep += 1;
  if (state.ticksIntoStep < WALK_STEP_TICKS) return;
  state.ticksIntoStep = 0;
  state.loopSteps += 1;
  state.stepsLeft -= 1;
  if (state.stepsLeft === 0) {
    state.side = (state.side + 1) % walkLoop.length;
    if (state.side === 0) state.loopSteps = 0;
    state.stepsLeft = walkLoop[state.side].steps;
  }
}

// Where the strip is: steps along the loop, with the fraction of the
// current step from the audio clock; undefined while it does not walk.
export function walkPosition(): number | undefined {
  if (!state.walking) return undefined;
  const since = clock ? Math.max(0, Math.min(1, (clock() - lastTickAt) / tickSeconds)) : 0;
  return state.loopSteps + (state.ticksIntoStep + since) / WALK_STEP_TICKS;
}

// Whether an onset on this beat plays: on the long pause only the sparse
// pulses keep theirs.
export function walkOnsetAllowed(beat: number) {
  if (!state.walking || !walkLoop[state.side].pause) return true;
  return WALK_REST_PULSES[((beat % WALK_REST_PULSES.length) + WALK_REST_PULSES.length) % WALK_REST_PULSES.length];
}
