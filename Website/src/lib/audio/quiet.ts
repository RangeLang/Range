// #graph's sound: the quiet of noise-cancelling headphones, behind the whole
// page. It is there the moment the sound is on. At #graph it is all there
// is; once the song has come in it moves back behind it, and it drifts very
// slowly all the while. Three things make it:
//   hiss      a faint, smooth air, the headphones' own noise; nothing below
//             it, because that is what gets cancelled
//   room      a trace of the world outside, dull and far
//   pressure  deep lows that push one ear while they pull the other: felt on
//             headphones as the closed-in weight, and gone on speakers
// No pitch and no resonance anywhere, so it never sounds like a pipe.

// Levels in dBFS as they leave the page (the song's are near -22).
export const QUIET = { hiss: -58, room: -65, pressure: -43 };

const RATE = 32_000;
const SECONDS = 19;
const FADE = RATE / 2; // the loop's end runs into its start over this

function noise(seed: number) {
  return () => {
    seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0;
    return (seed / 4294967296) * 2 - 1;
  };
}

// A band of noise between two frequencies, with soft edges (one pole each
// way, `order` times), at a set level, as a seamless loop.
function band(seed: number, from: number, to: number, order: number, decibels: number) {
  const next = noise(seed);
  const length = RATE * SECONDS;
  const raw = new Float32Array(length + FADE);
  for (let index = 0; index < raw.length; index += 1) raw[index] = next();
  const high = 1 - Math.exp((-2 * Math.PI * to) / RATE);
  const low = 1 - Math.exp((-2 * Math.PI * from) / RATE);
  for (let pass = 0; pass < order; pass += 1) {
    let top = 0;
    let bottom = 0;
    for (let index = 0; index < raw.length; index += 1) {
      top += high * (raw[index]! - top);
      bottom += low * (top - bottom);
      raw[index] = top - bottom;
    }
  }
  let power = 0;
  for (let index = 0; index < length; index += 1) power += raw[index]! ** 2;
  const level = 10 ** (decibels / 20) / Math.sqrt(power / length);
  const loop = raw.subarray(0, length);
  for (let index = 0; index < length; index += 1) {
    const mix = Math.min(1, index / FADE);
    const tail = index < FADE ? raw[length + index]! * Math.cos((mix * Math.PI) / 2) : 0;
    loop[index] = (raw[index]! * Math.sin((mix * Math.PI) / 2) + tail) * level;
  }
  return loop;
}

let made: [Float32Array<ArrayBuffer>, Float32Array<ArrayBuffer>] | undefined;

// The loop's two sides. Worth calling ahead of the first click: it takes a
// moment, and the quiet should be there at once.
export function prepareQuiet() {
  if (made) return made;
  const pressure = band(0x50, 22, 55, 3, QUIET.pressure);
  const side = (seed: number, push: 1 | -1) => {
    const hiss = band(seed, 1_300, 5_200, 2, QUIET.hiss);
    const room = band(seed + 1, 110, 260, 2, QUIET.room);
    const samples = new Float32Array(hiss.length);
    for (let index = 0; index < samples.length; index += 1) {
      samples[index] = hiss[index]! + room[index]! + push * pressure[index]!;
    }
    return samples;
  };
  return (made = [side(0x4c45, 1), side(0x5249, -1)]);
}

// Past #graph, once the song has come in, the quiet moves back: lower and
// duller, behind the music.
const FAR = -14; // dB, where it is far behind
const FAR_TONE = 1_500; // Hz: what is left of the hiss there (open: 9 kHz)
// It is never quite still: each ear's level drifts a little, very slowly and
// on its own, like air. Periods in seconds, and how far (of the level).
const DRIFT = [
  [[29, 0.16], [47, 0.1]],
  [[37, 0.16], [61, 0.1]],
] as const;

export function startQuiet(context: AudioContext, destination: AudioNode) {
  const sides = prepareQuiet();
  const buffer = context.createBuffer(2, sides[0].length, RATE);
  sides.forEach((samples, channel) => buffer.copyToChannel(samples, channel));
  const source = context.createBufferSource();
  source.buffer = buffer;
  source.loop = true;
  const split = context.createChannelSplitter(2);
  const join = context.createChannelMerger(2);
  source.connect(split);
  DRIFT.forEach((waves, channel) => {
    const ear = context.createGain();
    for (const [seconds, depth] of waves) {
      const wave = context.createOscillator();
      const amount = context.createGain();
      wave.frequency.value = 1 / seconds;
      amount.gain.value = depth;
      wave.connect(amount).connect(ear.gain);
      wave.start();
    }
    split.connect(ear, channel).connect(join, 0, channel);
  });
  const tone = context.createBiquadFilter();
  tone.type = "lowpass";
  tone.Q.value = 0.5;
  tone.frequency.value = 9_000;
  const level = context.createGain();
  join.connect(tone).connect(level).connect(destination);
  source.start();
  return {
    // How far behind it is: 0 at #graph, 1 once the song has come in.
    recede(far: number) {
      const now = context.currentTime;
      level.gain.setTargetAtTime(10 ** ((FAR * far) / 20), now, 0.8);
      tone.frequency.setTargetAtTime(9_000 * (FAR_TONE / 9_000) ** far, now, 0.8);
    },
  };
}
