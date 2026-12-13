export const RANGE_SOUND_MANAGER_CONTEXT = Symbol("range-sound-manager");
export const RANGE_RHYTHM_SUBDIVISION_MS = 150;

export type RangeSoundRoute = {
  readonly name: string;
  readonly audioContext: AudioContext;
  readonly input: GainNode;
  dispose: () => void;
};

export type RangeRhythmBeat = {
  readonly step: number;
  readonly tick: number;
  readonly audioTime?: number;
};

export type RangeSoundManager = {
  resume: () => Promise<AudioContext | undefined>;
  // `constant`: simply there while the sound is on, outside the mix and its fades.
  register: (name: string, level?: number, options?: { constant?: boolean }) => RangeSoundRoute | undefined;
  isEnabled: () => boolean;
  setEnabled: (enabled: boolean) => void;
  subscribe: (listener: (enabled: boolean) => void) => () => void;
  publishRhythmBeat: (beat: RangeRhythmBeat) => void;
  subscribeRhythmBeat: (listener: (beat: RangeRhythmBeat) => void) => () => void;
  setLayerPresence: (name: string, presence: number) => void;
  subscribeLayerPresence: (
    name: string,
    listener: (presence: number) => void,
  ) => () => void;
  dispose: () => void;
};

declare global {
  interface Window {
    __rangeSoundManager?: RangeSoundManager;
  }
}

type AudioContextConstructor = new () => AudioContext;

function audioContextConstructor(): AudioContextConstructor | undefined {
  if (typeof window === "undefined") return undefined;
  return (
    window.AudioContext
    ?? (window as Window & { webkitAudioContext?: AudioContextConstructor })
      .webkitAudioContext
  ) as AudioContextConstructor | undefined;
}


// The level of everything the site plays, after the mix and before the
// safety limiter: the song's loudest sections peak around -6 dBFS.
const MASTER_LEVEL = 10;

// What every sound button on a page does.
export async function toggleSound(manager: RangeSoundManager) {
  if (manager.isEnabled()) return manager.setEnabled(false);
  await manager.resume();
  manager.setEnabled(true);
}

export function createRangeSoundManager(): RangeSoundManager {
  let audioContext: AudioContext | undefined;
  let masterInput: GainNode | undefined;
  // Sound that is simply there while the sound is on (#graph's quiet): past
  // the mix, the glue and the slow master fade, so nothing ever moves it.
  let constantOutput: GainNode | undefined;
  let masterDry: GainNode | undefined;
  let environmentFilter: BiquadFilterNode | undefined;
  let environmentCompressor: DynamicsCompressorNode | undefined;
  let environmentWet: GainNode | undefined;
  // Glue: every route (the song, the collapse note …) passes
  // one gentle, slow compressor before the safety limiter, so they breathe
  // together as one piece instead of sitting side by side.
  let glue: DynamicsCompressorNode | undefined;
  let masterLimiter: DynamicsCompressorNode | undefined;
  let masterOutput: GainNode | undefined;
  let enabled = false;
  const routes = new Set<RangeSoundRoute>();
  const enabledListeners = new Set<(enabled: boolean) => void>();
  const rhythmBeatListeners = new Set<(beat: RangeRhythmBeat) => void>();
  const layerPresence = new Map<string, number>();
  const layerPresenceListeners = new Map<
    string,
    Set<(presence: number) => void>
  >();

  function applyEnvironmentSpace(presence: number, immediate = false) {
    if (!audioContext) return;
    const bounded = Math.max(0, Math.min(1, presence));
    const amount = bounded * bounded * (3 - 2 * bounded);
    const now = audioContext.currentTime;
    const timeConstant = immediate ? 0.001 : 1.35;
    const setSmooth = (parameter: AudioParam, value: number) => {
      parameter.cancelScheduledValues(now);
      if (immediate) parameter.setValueAtTime(value, now);
      else parameter.setTargetAtTime(value, now, timeConstant);
    };

    // Environment represents distance: the foreground recedes almost entirely
    // while a quiet, dark copy remains suspended behind the noise floor.
    setSmooth(masterDry!.gain, 1 - amount * 0.92);
    setSmooth(environmentWet!.gain, amount * 0.16);
    setSmooth(
      environmentFilter!.frequency,
      18_000 * Math.pow(280 / 18_000, amount),
    );
    // (#graph's own quiet, quiet.ts, is constant and not part of this.)
  }

  function createGraph() {
    if (audioContext && masterInput) return audioContext;
    const Constructor = audioContextConstructor();
    if (!Constructor) return undefined;

    // The song is what the page plays, like a player's music: on an iPhone
    // it then sounds with the ring switch on silent too, where page sound is
    // otherwise muted without a word.
    const session = (navigator as Navigator & { audioSession?: { type: string } }).audioSession;
    if (session) session.type = "playback";

    audioContext = new Constructor();
    masterInput = audioContext.createGain();
    constantOutput = audioContext.createGain();
    masterDry = audioContext.createGain();
    environmentFilter = audioContext.createBiquadFilter();
    environmentCompressor = audioContext.createDynamicsCompressor();
    environmentWet = audioContext.createGain();
    glue = audioContext.createDynamicsCompressor();
    masterLimiter = audioContext.createDynamicsCompressor();
    masterOutput = audioContext.createGain();
    masterInput.gain.value = MASTER_LEVEL;
    constantOutput.gain.value = 0;
    constantOutput.connect(audioContext.destination);
    masterDry.gain.value = 1;
    environmentFilter.type = "lowpass";
    environmentFilter.frequency.value = 18_000;
    environmentFilter.Q.value = 0.36;
    // Its threshold follows the master level (20 dB above the -30 dB it
    // had at level 1), so the space compresses as it did.
    environmentCompressor.threshold.value = -30 + 20 * Math.log10(MASTER_LEVEL);
    environmentCompressor.knee.value = 18;
    environmentCompressor.ratio.value = 7;
    environmentCompressor.attack.value = 0.08;
    environmentCompressor.release.value = 0.72;
    environmentWet.gain.value = 0.0001;
    // About 2 dB on the song's loudest moments, slow enough not to pump.
    glue.threshold.value = -20;
    glue.knee.value = 14;
    glue.ratio.value = 1.6;
    glue.attack.value = 0.03;
    glue.release.value = 0.45;
    // A safety limiter: nothing stray can come out loud. It sits above the
    // song's loudest moments (about -6 dBFS), so in normal playing it does
    // nothing; anything over -3 dBFS is held under about -2.5 dBFS.
    masterLimiter.threshold.value = -3;
    masterLimiter.knee.value = 0;
    masterLimiter.ratio.value = 20;
    masterLimiter.attack.value = 0.001;
    masterLimiter.release.value = 0.1;
    masterOutput.gain.value = 0;
    if (enabled) fadeMaster(1);
    masterInput.connect(masterDry).connect(glue);
    masterInput
      .connect(environmentFilter)
      .connect(environmentCompressor)
      .connect(environmentWet)
      .connect(glue);
    glue.connect(masterLimiter);
    masterLimiter.connect(masterOutput).connect(
      audioContext.destination,
    );
    applyEnvironmentSpace(layerPresence.get("environment") ?? 0, true);
    return audioContext;
  }

  async function resume() {
    const context = createGraph();
    if (!context) return undefined;
    if (context.state === "suspended") {
      const activation = navigator.userActivation;
      if (activation && !activation.isActive) return undefined;
      await context.resume();
    }
    // WebKit may briefly report `interrupted` after a successful user-gesture
    // resume. The context is still valid and becomes running as the page gains
    // audio focus, so only reject a context that has actually been closed.
    return context.state === "closed" ? undefined : context;
  }

  function register(name: string, level = 1, { constant = false } = {}) {
    const context = createGraph();
    if (!context || !masterInput || !constantOutput) return undefined;

    // A new route starts silent and ramps up to its level; a constant one is
    // at its level from the start.
    const input = context.createGain();
    input.gain.value = constant ? level : 0;
    if (!constant) {
      input.gain.setValueAtTime(0, context.currentTime);
      input.gain.linearRampToValueAtTime(level, context.currentTime + 0.3);
    }
    input.connect(constant ? constantOutput : masterInput);

    let route: RangeSoundRoute;
    route = {
      name,
      audioContext: context,
      input,
      dispose() {
        if (!routes.has(route)) return;
        routes.delete(route);
        input.disconnect();
      },
    };
    routes.add(route);
    return route;
  }

  function isEnabled() {
    return enabled;
  }

  // All sound passes one master gain that only ever moves by linear ramps
  // from where it currently is: in over 1.5 s, out over 0.6 s.
  function fadeMaster(target: number) {
    if (!audioContext || !masterOutput) return;
    const now = audioContext.currentTime;
    const gain = masterOutput.gain;
    const current = gain.value;
    gain.cancelScheduledValues(now);
    gain.setValueAtTime(current, now);
    gain.linearRampToValueAtTime(target, now + (target > current ? 1.5 : 0.6));
    // The constant sound is switched, only not so hard that it clicks.
    constantOutput?.gain.cancelScheduledValues(now);
    constantOutput?.gain.setTargetAtTime(target, now, 0.012);
  }

  let pageHidden = typeof document !== "undefined" && document.hidden;
  if (typeof document !== "undefined") {
    document.addEventListener("visibilitychange", () => {
      pageHidden = document.hidden;
      fadeMaster(enabled && !pageHidden ? 1 : 0);
    });
  }

  // What a phone's lock screen and a keyboard's media keys show and do for
  // the site's sound: its name and picture, and pause and play as the
  // page's own sound button.
  function tellSystem() {
    if (typeof navigator === "undefined" || !("mediaSession" in navigator) || typeof MediaMetadata === "undefined") return;
    const session = navigator.mediaSession;
    if (enabled) {
      const intro = location.pathname.startsWith("/introduction");
      session.metadata = new MediaMetadata({
        title: intro ? "Introduction to Range" : "Range",
        artist: intro ? "Range" : "rangelang.org",
        artwork: [{ src: "/now-playing.png", sizes: "512x512", type: "image/png" }],
      });
      try {
        session.setActionHandler("pause", () => setEnabled(false));
        session.setActionHandler("play", () => void resume().then(() => setEnabled(true)));
      } catch {
        // A browser without these actions: the name and picture are enough.
      }
    }
    session.playbackState = enabled ? "playing" : "paused";
  }

  function setEnabled(nextEnabled: boolean) {
    if (enabled === nextEnabled) return;
    enabled = nextEnabled;
    fadeMaster(enabled && !pageHidden ? 1 : 0);
    tellSystem();
    for (const listener of enabledListeners) listener(enabled);
  }

  function subscribe(listener: (enabled: boolean) => void) {
    enabledListeners.add(listener);
    listener(enabled);
    return () => enabledListeners.delete(listener);
  }

  function publishRhythmBeat(beat: RangeRhythmBeat) {
    for (const listener of rhythmBeatListeners) listener(beat);
  }

  function subscribeRhythmBeat(listener: (beat: RangeRhythmBeat) => void) {
    rhythmBeatListeners.add(listener);
    return () => rhythmBeatListeners.delete(listener);
  }

  function setLayerPresence(name: string, presence: number) {
    const boundedPresence = Math.max(0, Math.min(1, presence));
    if (layerPresence.get(name) === boundedPresence) return;
    layerPresence.set(name, boundedPresence);
    // Only the graph's space at the top colours the whole mix; the collapse
    // at the end is real quiet, so it adds nothing here.
    if (name === "environment") applyEnvironmentSpace(boundedPresence);
    for (const listener of layerPresenceListeners.get(name) ?? []) {
      listener(boundedPresence);
    }
  }

  function subscribeLayerPresence(
    name: string,
    listener: (presence: number) => void,
  ) {
    let listeners = layerPresenceListeners.get(name);
    if (!listeners) {
      listeners = new Set();
      layerPresenceListeners.set(name, listeners);
    }
    listeners.add(listener);
    listener(layerPresence.get(name) ?? 0);
    return () => {
      listeners?.delete(listener);
      if (listeners?.size === 0) layerPresenceListeners.delete(name);
    };
  }

  function dispose() {
    setEnabled(false);
    enabledListeners.clear();
    rhythmBeatListeners.clear();
    layerPresence.clear();
    layerPresenceListeners.clear();
    for (const route of [...routes]) route.dispose();
    masterInput?.disconnect();
    constantOutput?.disconnect();
    masterDry?.disconnect();
    environmentFilter?.disconnect();
    environmentCompressor?.disconnect();
    environmentWet?.disconnect();
    glue?.disconnect();
    masterLimiter?.disconnect();
    masterOutput?.disconnect();
    const context = audioContext;
    audioContext = undefined;
    masterInput = undefined;
    constantOutput = undefined;
    masterDry = undefined;
    environmentFilter = undefined;
    environmentCompressor = undefined;
    environmentWet = undefined;
    glue = undefined;
    masterLimiter = undefined;
    masterOutput = undefined;
    if (context) void context.close();
  }

  return {
    resume,
    register,
    isEnabled,
    setEnabled,
    subscribe,
    publishRhythmBeat,
    subscribeRhythmBeat,
    setLayerPresence,
    subscribeLayerPresence,
    dispose,
  };
}
