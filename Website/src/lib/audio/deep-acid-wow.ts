export type DeepAcidWowParameters = {
  pitch: number;
  gain: number;
  bandGain: number;
};

export const deepAcidWowEnvelope = Object.freeze({
  attackTimeConstant: 0.035,
  axisTimeConstant: 0.055,
  releaseDuration: 1.2,
});

type DeepAcidWow = {
  shape: (
    displacement: number,
    speed: number,
    vertical: number,
  ) => void;
  sustain: (strength?: number) => void;
  volume: (level?: number, duration?: number) => void;
  idleFade: (level?: number, duration?: number) => void;
  release: (duration?: number) => void;
  silence: () => void;
  dispose: () => void;
};

const clampUnit = (value: number) => Math.min(1, Math.max(0, value));

export function deepAcidWowAxisStrength(vertical: number): number {
  const axisDistance = Math.abs(clampUnit(vertical) - 0.5) * 2;
  const falloffStart = 0.08;
  const normalizedFalloff = clampUnit(
    (axisDistance - falloffStart) / (1 - falloffStart),
  );
  const smoothFalloff =
    normalizedFalloff * normalizedFalloff * (3 - 2 * normalizedFalloff);
  return 1 - smoothFalloff * 0.78;
}

export function deepAcidWowParameters(
  displacement: number,
  speed: number,
  vertical: number,
): DeepAcidWowParameters {
  const pull = clampUnit(displacement);
  const motion = clampUnit(speed);
  const height = clampUnit(vertical);
  const energy = clampUnit(pull * 0.78 + motion * 0.5);
  // Pull down a fifth. Motion reveals the harmonics without a volume spike.
  return {
    pitch: 55 * 2 ** (-7 * pull / 12),
    gain: 0.009 + 0.003 * energy,
    bandGain: 1 + 2 * motion + height,
  };
}

export function createDeepAcidWow(
  audio: AudioContext,
  destination: AudioNode,
  { transposeSemitones = 0 }: { transposeSemitones?: number } = {},
): DeepAcidWow {
  const pitchRatio = 2 ** (transposeSemitones / 12);
  const oscillator = audio.createOscillator();
  const rest = deepAcidWowParameters(0, 0, 0);
  oscillator.frequency.value = rest.pitch * pitchRatio;
  oscillator.setPeriodicWave(audio.createPeriodicWave(
    new Float32Array(5), new Float32Array([0, 1, 0.14, 0.06, 0.035]),
  ));
  const shelf = audio.createBiquadFilter();
  shelf.type = "lowshelf";
  shelf.frequency.value = 38;
  shelf.gain.value = -3;
  const bands = [2, 4].map(ratio => {
    const filter = audio.createBiquadFilter();
    filter.type = "peaking";
    filter.frequency.value = oscillator.frequency.value * ratio;
    filter.Q.value = 2;
    filter.gain.value = rest.bandGain;
    return { filter, ratio };
  });
  const output = audio.createGain();
  output.gain.value = rest.gain;
  const volumeGain = audio.createGain();
  volumeGain.gain.value = 0.0001;
  const idleGain = audio.createGain();
  idleGain.gain.value = 1;
  const envelopeGain = audio.createGain();
  envelopeGain.gain.value = 0.0001;

  oscillator.connect(shelf).connect(bands[0].filter).connect(bands[1].filter).connect(output);
  output.connect(volumeGain).connect(idleGain).connect(envelopeGain).connect(destination);
  oscillator.start();

  // One uninterrupted voice. Both EQ peaks glide with its second and fourth partials.
  function tune(parameters: DeepAcidWowParameters, glide: number) {
    const time = audio.currentTime;
    const pitch = parameters.pitch * pitchRatio;
    oscillator.frequency.setTargetAtTime(pitch, time, glide);
    for (const { filter, ratio } of bands) {
      filter.frequency.setTargetAtTime(pitch * ratio, time, glide);
      filter.gain.setTargetAtTime(parameters.bandGain, time, glide);
    }
    output.gain.setTargetAtTime(parameters.gain, time, glide);
  }

  let envelopeTarget = 0;
  let releasing = false;
  const sustainEnvelope = (strength: number) => {
    const target = clampUnit(strength);
    if (!releasing && Math.abs(envelopeTarget - target) < 0.001) return;
    envelopeTarget = target;
    releasing = false;
    const time = audio.currentTime;
    envelopeGain.gain.cancelAndHoldAtTime(time);
    envelopeGain.gain.setTargetAtTime(
      target,
      time,
      target > envelopeGain.gain.value
        ? deepAcidWowEnvelope.attackTimeConstant
        : deepAcidWowEnvelope.axisTimeConstant,
    );
  };

  const trailOff = (duration: number) => {
    if (releasing) return;
    releasing = true;
    envelopeTarget = 0;
    const time = audio.currentTime;
    envelopeGain.gain.cancelAndHoldAtTime(time);
    envelopeGain.gain.linearRampToValueAtTime(0.0001, time + duration);
  };

  const setVolume = (level: number, duration: number) => {
    const normalized = clampUnit(level);
    const target = normalized === 0 ? 0 : 0.0001 + normalized * 0.9999;
    const time = audio.currentTime;
    volumeGain.gain.cancelAndHoldAtTime(time);
    volumeGain.gain.setTargetAtTime(target, time, duration);
  };

  return {
    shape(displacement, speed, vertical) {
      tune(deepAcidWowParameters(displacement, speed, vertical), 0.055);
    },
    sustain(strength = 1) {
      sustainEnvelope(strength);
    },
    volume(level = 1, duration = 0.18) {
      setVolume(level, duration);
    },
    idleFade(level = 1, duration = 0.18) {
      const normalized = clampUnit(level);
      const target = normalized === 0 ? 0 : 0.0001 + normalized * 0.9999;
      const time = audio.currentTime;
      idleGain.gain.cancelAndHoldAtTime(time);
      idleGain.gain.setTargetAtTime(target, time, duration);
    },
    release(duration = deepAcidWowEnvelope.releaseDuration) {
      trailOff(duration);
    },
    silence() {
      trailOff(deepAcidWowEnvelope.releaseDuration);
      tune(rest, 0.16);
    },
    dispose() {
      oscillator.stop();
      oscillator.disconnect();
      shelf.disconnect();
      for (const { filter } of bands) filter.disconnect();
      output.disconnect();
      volumeGain.disconnect();
      idleGain.disconnect();
      envelopeGain.disconnect();
    },
  };
}
