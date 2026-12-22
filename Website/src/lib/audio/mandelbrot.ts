import { degree, keyed, onSongKeyChange, songKey } from "./song-key";

// Two doublings of amplitude, normalized to silence at the first line
// and full intensity at the centred picture.
export function mandelbrotRise(presence: number) {
  return (2 ** (2 * presence) - 1) / 3;
}

// The singers take different breaths but meet again after 40 beats.
const period = 24;

// Map the navigator's typical range onto the full musical range.
function detailLevel(saliency: number) {
  return Math.max(0, Math.min(1, (saliency - 0.1) / 0.25));
}

// One destination for the choir and the palette. Track the normalized
// glide between retunes even when the visitor has muted the song.
const pitchGlideSeconds = 1.4;
export function createMandelbrotGlide() {
  let target = 0;
  let pitch = 0;
  return (saliency: number, seconds: number) => {
    pitch += (target - pitch) * -Math.expm1(-seconds / pitchGlideSeconds);
    target += (detailLevel(saliency) - target) * -Math.expm1(-seconds / 0.65);
    return { target, pitch };
  };
}

// Project the current mode's just intervals onto 31 equal steps per octave.
// Keep the root exact so the choir shares its bass with the rest of the song.
function pitchCents(n: number, held: boolean) {
  const key = songKey();
  const note = held ? key.drones?.[n] ?? n : n;
  const step = Math.round(31 * Math.log2(degree(note, 0, key) / key.root));
  return step * 1200 / 31;
}

export function choirPitch(n: number, held = false) {
  return songKey().root * 2 ** (pitchCents(n, held) / 1200);
}

export function choirWave(context: AudioContext) {
  const harmonics = Float32Array.from({ length: 21 }, (_, n) => n === 0 ? 0 : 1 / n ** 1.18);
  return context.createPeriodicWave(new Float32Array(harmonics.length), harmonics, { disableNormalization: true });
}

// Sparse to dense: in A minor, C rises to D, G to A, and B to D.
// Scale degrees, peak, crest, breaths, pan, vibrato, distant.
const voices = [
  [[-7, -7], 0.010, 1, 1, 0, 0, false],
  [[0, 0], 0.006, 8, 3, -0.36, 113, true],
  [[2, 3], 0.0045, 13, 2, 0.44, 124, false],
  [[4, 4], 0.0028, 0, 4, 0.18, 119, true],
  [[6, 7], 0.0024, 17, 3, -0.52, 105, false],
  [[8, 10], 0.002, 19, 2, 0.34, 109, false],
] as const;

// A soft glottal pulse supplies the harmonics. Resonances move from a
// closed "oo" to a round "oh"; leave the high, nasal edge well behind.
// [centre Hz, excursion Hz, Q, gain]
const vowels = [
  [490, 160, 5, 1.65],
  [1060, 250, 7, 1.25],
  [2030, 70, 9, 0.68],
] as const;

// Scatter the background over time. A Gaussian of positive taps alone
// averages away the notes; signed reflections spread them without that loss.
function blur(context: AudioContext) {
  const sigma = 0.14;
  const length = Math.ceil(8 * sigma * context.sampleRate);
  const impulse = context.createBuffer(2, length, context.sampleRate);
  let seed = 0x4d414e44;
  const scale = 1 / Math.sqrt(Math.sqrt(Math.PI) * sigma * context.sampleRate);
  for (let side = 0; side < 2; side++) {
    const taps = impulse.getChannelData(side);
    for (let i = 0; i < length; i++) {
      const x = (i - length / 2) / (sigma * context.sampleRate);
      seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0;
      taps[i] = Math.exp(-0.5 * x * x) * (seed < 0x80000000 ? scale : -scale);
    }
  }
  const diffuse = context.createConvolver();
  diffuse.normalize = false;
  diffuse.buffer = impulse;
  return diffuse;
}

// Drift's two sources are half a period apart and meet six seconds in.
// Its normalized sin⁴ strengths are power shares, not amplitudes. Run the
// envelope on the audio clock so scrolling changes level, never phase.
function driftPair(context: AudioContext, output: AudioNode, start: number, transpose: number) {
  const level = context.createGain();
  level.gain.value = 0;
  level.connect(output);
  const rate = 8000;
  const curve = context.createBuffer(1, rate * period, rate);
  const samples = curve.getChannelData(0);
  for (let i = 0; i < samples.length; i++) {
    const phase = Math.PI * (i / samples.length + 0.25);
    const a = Math.sin(phase) ** 4;
    const b = Math.cos(phase) ** 4;
    samples[i] = Math.sqrt(a / (a + b));
  }
  const voices = [82.4069, 55].map((written, i) => {
    const tone = context.createOscillator();
    const frequency = () => keyed(written, { drone: true }) * transpose;
    tone.frequency.value = frequency();
    const envelope = context.createBufferSource();
    envelope.buffer = curve;
    envelope.loop = true;
    const volume = context.createGain();
    volume.gain.value = 0;
    envelope.connect(volume.gain);
    const pan = context.createStereoPanner();
    pan.pan.value = i === 0 ? -0.24 : 0.24;
    tone.connect(volume).connect(pan).connect(level);
    envelope.start(start, i * period / 2);
    tone.start(start);
    return { tone, envelope, frequency };
  });
  return {
    mix(gain: number, glide: number) {
      level.gain.setTargetAtTime(gain, context.currentTime, glide);
    },
    retune() {
      for (const { tone, frequency } of voices) {
        tone.frequency.setTargetAtTime(frequency(), context.currentTime, 0.18);
      }
    },
    stop() {
      level.gain.setTargetAtTime(0, context.currentTime, 0.08);
      for (const { tone, envelope } of voices) {
        tone.stop(context.currentTime + 0.8);
        envelope.stop(context.currentTime + 0.8);
      }
      voices[0].tone.onended = () => level.disconnect();
    },
  };
}

export function playMandelbrot(context: AudioContext, output: AudioNode, transpose = 1) {
  const distant = context.createGain();
  distant.gain.value = 0;
  const start = context.currentTime;
  const drift = driftPair(context, output, start, transpose);
  const sources: OscillatorNode[] = [];
  function modulate(param: AudioParam, crest: number, amount: number, cycles: number) {
    const phase = 2 * Math.PI * crest * cycles / period;
    const swell = context.createOscillator();
    swell.setPeriodicWave(context.createPeriodicWave([0, Math.cos(phase)], [0, Math.sin(phase)], { disableNormalization: true }));
    swell.frequency.value = cycles / period;
    const depth = context.createGain();
    depth.gain.value = amount;
    swell.connect(depth).connect(param);
    swell.start(start);
    sources.push(swell);
  }

  // Keep the mouth in focus and the low body far behind it, even when
  // scrolling away leaves only the two faint held notes.
  const diffuse = blur(context);
  const background = context.createGain();
  background.gain.value = 0;
  background.connect(diffuse).connect(output);
  distant.connect(diffuse);
  const foreground = context.createGain();
  foreground.gain.value = 0;
  foreground.connect(output);
  const wave = choirWave(context);
  let amount = 0;
  const tones = voices.map(([[low, high], peak, crest, breaths, pan, vibrato, held]) => {
    const tone = context.createOscillator();
    // A settled voice completes a whole number of cycles per phrase.
    // Round only the destination, never the glide or oscillator phase.
    function frequency() {
      const base = pitchCents(low, held);
      const cents = base + amount * (pitchCents(high, held) - base);
      const hz = songKey().root * 2 ** (cents / 1200);
      return Math.round(hz * period) / period;
    }
    let target = frequency();
    tone.frequency.value = target;
    const volume = context.createGain();
    tone.connect(volume);
    volume.gain.value = peak * 0.68;
    modulate(volume.gain, crest, peak * 0.32, breaths);
    if (!vibrato) {
      volume.connect(foreground);
    } else {
      tone.setPeriodicWave(wave);
      // Add vibrato in Hz: unlike exponential detuning it contributes
      // zero net cycles over the loop. Keep the same 2 and 3.5 cent depths.
      const hzPerCent = target * Math.LN2 / 1200;
      modulate(tone.frequency, crest, 2 * hzPerCent, breaths + 1);
      modulate(tone.frequency, crest, 3.5 * hzPerCent, vibrato);
      const position = context.createStereoPanner();
      position.pan.value = pan;
      position.connect(foreground);
      const body = context.createBiquadFilter();
      body.type = "lowpass";
      body.frequency.value = 350;
      body.Q.value = -3;
      volume.connect(body).connect(held ? distant : background);
      for (const [centre, sweep, q, gain] of vowels) {
        const band = context.createBiquadFilter();
        band.type = "bandpass";
        band.frequency.value = centre;
        band.Q.value = q;
        modulate(band.frequency, crest + 0.4, sweep, breaths);
        const weight = context.createGain();
        weight.gain.value = gain;
        volume.connect(band).connect(weight).connect(position);
      }
    }
    tone.start(start);
    sources.push(tone);
    return (glide: number) => {
      const next = frequency();
      if (next === target) return;
      target = next;
      tone.frequency.setTargetAtTime(target, context.currentTime, glide);
    };
  });
  const unsubscribe = onSongKeyChange(() => {
    drift.retune();
    tones.forEach(retune => retune(0.18));
  });
  return {
    setPitchTarget(target: number) {
      amount = target;
      tones.forEach(retune => retune(pitchGlideSeconds));
    },
    mix(gain: number, timeConstant: number, identityLevel = 1) {
      drift.mix(0.026 * gain * identityLevel, timeConstant);
      foreground.gain.setTargetAtTime(gain, context.currentTime, timeConstant);
      background.gain.setTargetAtTime(0.65 * gain, context.currentTime, timeConstant);
      distant.gain.setTargetAtTime(0.024 + 0.626 * gain, context.currentTime, timeConstant);
    },
    stop() {
      unsubscribe();
      drift.stop();
      const now = context.currentTime;
      foreground.gain.setTargetAtTime(0, now, 0.12);
      background.gain.setTargetAtTime(0, now, 0.12);
      distant.gain.setTargetAtTime(0, now, 0.12);
      for (const source of sources) source.stop(now + 0.8);
      sources[0]!.onended = () => {
        background.disconnect();
        distant.disconnect();
        foreground.disconnect();
        diffuse.disconnect();
      };
    },
  };
}
