import type { RangeSoundRoute } from "$lib/audio/sound-manager";

export type ErrorPageSynth = {
  activate: () => void;
  deactivate: () => void;
  /** Fades out, then gives the route back. */
  dispose: () => void;
};

/** How long the tone takes to sink one octave, in seconds. */
const OCTAVE_SECONDS = 60;
const OCTAVES = 7;
const LOWEST = 12;
const CONTROL_POINTS = 4096;
const LEVEL = 0.017;
const FADE_OUT = 0.25;

/** The notes that sink together: a root and the fifth above it, in every octave. */
const NOTES = [
  { offset: 0, level: 1 },
  { offset: 7 / 12, level: 0.3 },
];

/** Each note is heard twice, a hair apart, one to each side. */
const SIDES = [
  { pan: -0.6, cents: -1 },
  { pan: 0.6, cents: 1 },
];

function controlBuffer(audio: BaseAudioContext, value: (x: number) => number) {
  const buffer = audio.createBuffer(1, CONTROL_POINTS, audio.sampleRate);
  const points = buffer.getChannelData(0);
  for (let index = 0; index < CONTROL_POINTS; index += 1) {
    points[index] = value(index / CONTROL_POINTS);
  }
  return buffer;
}

function roomBuffer(audio: BaseAudioContext, seconds: number) {
  const length = Math.round(audio.sampleRate * seconds);
  const buffer = audio.createBuffer(2, length, audio.sampleRate);
  for (let channel = 0; channel < 2; channel += 1) {
    const samples = buffer.getChannelData(channel);
    let random = 0x46415200 + channel * 0x13579;
    for (let index = 0; index < length; index += 1) {
      random = (random * 1664525 + 1013904223) >>> 0;
      samples[index] =
        ((random / 4294967296) * 2 - 1) * Math.pow(1 - index / length, 3);
    }
  }
  return buffer;
}

/**
 * The hum of empty space for the error page: a quiet, low Shepard tone that
 * always sinks and never gets lower.
 *
 * Every voice slides from the top octave to the bottom one and starts again.
 * It is silent at both ends and loudest in the middle, so the restart is never
 * heard, and because the voices are spaced evenly their total level is constant.
 * Looping buffers drive the slides, so no page timer is involved.
 */
export function createErrorPageSynth(
  route: RangeSoundRoute,
): ErrorPageSynth {
  const audio = route.audioContext;
  const now = audio.currentTime;
  const trip = OCTAVE_SECONDS * OCTAVES;
  const sources: AudioScheduledSourceNode[] = [];

  const amplifier = audio.createGain();
  amplifier.gain.value = 0;
  amplifier.connect(route.input);

  // Heard from far off, as if under the sea: almost nothing arrives straight,
  // most of it comes as the long wash of a very large space, and the water
  // takes all but the lowest of it.
  const warmth = audio.createBiquadFilter();
  warmth.type = "lowpass";
  warmth.frequency.value = 190;
  warmth.Q.value = 0.3;
  const water = audio.createBiquadFilter();
  water.type = "lowpass";
  water.frequency.value = 240;
  water.Q.value = 0.5;
  water.connect(amplifier);

  const straight = audio.createGain();
  straight.gain.value = 0.12;
  warmth.connect(straight).connect(water);

  const room = audio.createConvolver();
  const roomLevel = audio.createGain();
  room.buffer = roomBuffer(audio, 11);
  roomLevel.gain.value = 0.5;
  warmth.connect(room).connect(roomLevel).connect(water);

  // The tone opens and closes a little, like slow breathing.
  const breath = audio.createOscillator();
  const breathDepth = audio.createGain();
  breath.frequency.value = 1 / 29;
  breathDepth.gain.value = 250;
  breath.connect(breathDepth).connect(warmth.detune);
  breath.start(now);
  sources.push(breath);

  const slide = controlBuffer(audio, (x) => (1 - x) * OCTAVES * 1200);
  const loudness = controlBuffer(audio, (x) => Math.sin(Math.PI * x) ** 3);

  function control(buffer: AudioBuffer, position: number) {
    const source = audio.createBufferSource();
    source.buffer = buffer;
    source.loop = true;
    source.playbackRate.value = CONTROL_POINTS / (audio.sampleRate * trip);
    source.start(now, position * buffer.duration);
    sources.push(source);
    return source;
  }

  for (const side of SIDES) {
    const panner = audio.createStereoPanner();
    panner.pan.value = side.pan;
    panner.connect(warmth);
    for (const note of NOTES) {
      const noteLevel = audio.createGain();
      noteLevel.gain.value = note.level;
      noteLevel.connect(panner);
      for (let octave = 0; octave < OCTAVES; octave += 1) {
        const position = (octave + 1 - note.offset) / OCTAVES % 1;
        const voice = audio.createOscillator();
        const voiceLevel = audio.createGain();
        voice.frequency.value = LOWEST * 2 ** (side.cents / 1200);
        voiceLevel.gain.value = 0;
        control(slide, position).connect(voice.detune);
        control(loudness, position).connect(voiceLevel.gain);
        voice.connect(voiceLevel).connect(noteLevel);
        voice.start(now);
        sources.push(voice);
      }
    }
  }

  let disposed = false;

  function fade(level: number, seconds: number) {
    const at = audio.currentTime;
    const current = amplifier.gain.value;
    amplifier.gain.cancelScheduledValues(at);
    amplifier.gain.setValueAtTime(current, at);
    amplifier.gain.setTargetAtTime(level, at, seconds);
  }

  return {
    activate() {
      if (!disposed) fade(LEVEL, 3);
    },
    deactivate() {
      if (!disposed) fade(0, 0.8);
    },
    dispose() {
      if (disposed) return;
      disposed = true;
      fade(0, FADE_OUT / 5);
      for (const source of sources) source.stop(audio.currentTime + FADE_OUT);
      setTimeout(() => {
        amplifier.disconnect();
        route.dispose();
      }, FADE_OUT * 1000 + 100);
    },
  };
}
