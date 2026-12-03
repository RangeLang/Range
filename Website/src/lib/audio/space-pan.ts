import { onSpacePan } from "$lib/space-ball";

const FULL = 0.85; // the pan with the ball's middle at the window's edge
const GLIDE = 0.06; // seconds

/**
 * Where the rhythm goes in: it is heard from where the ball of space is.
 * Only for struck sounds. Hums, drones and beds keep their own place.
 */
export function createSpacePan(audio: BaseAudioContext, destination: AudioNode) {
  const input = audio.createGain();
  const panner = audio.createStereoPanner();
  input.connect(panner).connect(destination);
  const stop = onSpacePan((side) => {
    const now = audio.currentTime;
    const pan = side * FULL;
    // One side folding into the other adds up: take back what it gains.
    const level = 1 / Math.sqrt(1 + Math.sin((Math.abs(pan) * Math.PI) / 2));
    for (const [param, value] of [[panner.pan, pan], [input.gain, level]] as const) {
      param.cancelScheduledValues(now);
      param.setTargetAtTime(value, now, GLIDE);
    }
  });
  return {
    input,
    dispose() {
      stop();
      input.disconnect();
      panner.disconnect();
    },
  };
}
