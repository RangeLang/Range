<script lang="ts">
  import { frame as perfFrame, perfOff } from "$lib/local-perf";
  import { keyed, onSongKeyChange, rootRatio } from "$lib/audio/song-key";
  import { RING_TICKS, walkOnsetAllowed, walkPosition, walkTick } from "$lib/audio/song-walk";
  import { strips, STEP_GLYPHS, type StripName } from "$lib/black-hole-strip";
  import Point from "$lib/components/Point.svelte";
  import { dev } from "$app/environment";
  import { getContext, onDestroy, onMount } from "svelte";
  import type { Snippet } from "svelte";
  import CodePiece, { codeLines, type CodeToken } from "$lib/components/CodePiece.svelte";
  import { codeRhythm } from "$lib/audio/code-rhythm.svelte";
  import { clampLineParts, highlightPiece, steppedLine, tagParts, triggerFade } from "$lib/range-highlight";
  import {
    DEFAULT_INTRO_MIX,
    type IntroMixChannel,
    type IntroMixSettings,
  } from "$lib/audio/intro-mix";
  import {
    RANGE_SOUND_MANAGER_CONTEXT,
    RANGE_RHYTHM_SUBDIVISION_MS,
    type RangeSoundManager,
    type RangeSoundRoute,
  } from "$lib/audio/sound-manager";
  import {
    RANGE_LAYOUT_TRACKER_CONTEXT,
    type RangeLayoutTracker,
  } from "$lib/layout/layout-tracker";

  type FigureAudioPhase = "before" | "entering" | "centered" | "passed";
  type TransportState = "stopped" | "starting" | "running";

  type FigureAudioState = {
    phase: FigureAudioPhase;
    lastDistance: number;
  };

  type FigureScrollPosition = {
    distancePastCenter: number;
    height: number;
    entryStartDistance: number;
    centerRadius: number;
    progress: number;
    audioExitGain: number;
  };

  const soundManager = getContext<RangeSoundManager | undefined>(
    RANGE_SOUND_MANAGER_CONTEXT,
  );
  const layoutTracker = getContext<RangeLayoutTracker | undefined>(
    RANGE_LAYOUT_TRACKER_CONTEXT,
  );

  let {
    members = "pentacle",
    functionIntro,
    functionCode,
    bindingIntro,
    bindingCode,
    bindingDetail,
    identityIntro,
    identityDetail,
  }: {
    // The members figure: a pentagon with five kinds of member (let, state,
    // binding, derived, case), or the earlier square of four.
    members?: "pentacle" | "square";
    functionIntro: Snippet;
    functionCode?: Snippet;
    bindingIntro: Snippet;
    bindingCode?: Snippet;
    bindingDetail: Snippet;
    identityIntro: Snippet;
    identityDetail: Snippet;
  } = $props();

  const subdivisionMilliseconds = RANGE_RHYTHM_SUBDIVISION_MS;
  // The black hole's score strip (Math) is a music box drum: the first
  // glyph of a declared name passing its read head plucks one soft note, a
  // chord tone of the current mode (root for a top-level name, fifth one
  // level in, third deeper), in the register of the function's dings. At
  // most one pin a walk step (3 beats), on the tick. Each pin is heard again
  // as it crosses the inner rings (curved time), quieter and duller, at most
  // PIN_ECHO_RINGS. The View and ML strips could pluck too
  // (MUSIC_BOX_ALL_STRIPS), an octave apart each; off, so the hole is one piece.
  const MUSIC_BOX_PINS = true;
  const MUSIC_BOX_ALL_STRIPS = false;
  const MUSIC_BOX_LEVEL = 0.006;
  const PIN_ECHO_RINGS = 2;
  const musicBoxNotes = [880, 1_320, 1_056] as const;
  const musicBoxTracks: { name: StripName; octave: number; pan: number }[] = [
    { name: "math", octave: 1, pan: 0 },
    { name: "view", octave: 2, pan: 0.35 },
    { name: "ml", octave: 0.5, pan: -0.35 },
  ];
  const identityValuePan = {
    identity: -0.46,
    value: 0.46,
  } as const;
  const trianglePanDepth = 0.68;
  const trianglePanStep = Math.PI / 12;
  const squareBeatPan = [-0.12, 0.12, 0.12, -0.12] as const;
  // The pentagon's five points (viewBox 320 by 260), clockwise from the top,
  // and the order its edges are travelled in: around the outside.
  const pentaclePoints = [
    { label: "Let", x: 160, y: 30 },
    { label: "State", x: 259.86, y: 102.55 },
    { label: "Binding", x: 221.72, y: 219.95 },
    { label: "Derived", x: 98.28, y: 219.95 },
    { label: "Case", x: 60.14, y: 102.55 },
  ] as const;
  const pentacleStroke = [0, 1, 2, 3, 4] as const;
  const enumCases = ["north", "east", "south", "west"] as const;
  // A function as sound: each parameter enters as its own note and slides
  // around the circle into one shared tone (the body), and the result
  // leaves as a wide, slightly detuned chord.
  const functionParameters = [
    // The hum is women's voices on A minor 7 (A3 E4 G4 C5 E5), in the
    // song's key: the line and the pulsator point sit on A and E, the enum
    // bends onto C. No two parts sit a semitone apart.
    // Tuned in just ratios over A (1, 3/2, 9/5, 12/5, 3), so no two parts
    // beat against each other and the held hum stays perfectly even.
    { name: "value", x: 92, y: 120, frequencies: [220, 330] },
    { name: "low", x: 70, y: 200, frequencies: [396] },
    { name: "high", x: 92, y: 280, frequencies: [528, 660] },
  ] as const;
  const functionBodyFrequency = 220;

  // The figure runs the real Math.clamp from Language/Functions/Math.range:
  //   low > high -> diagnostic(message: "clamp: low is above high")
  //   value < low -> return low
  //   value > high -> return high
  //   return value
  // Each loop calls it with the next example; the steps and the result are
  // worked out from these inputs, not written by hand.
  const functionExamples = [
    { value: 12, low: 0, high: 10 },
    { value: -3, low: 0, high: 10 },
    { value: 7, low: 0, high: 10 },
  ] as const;
  type FunctionExample = (typeof functionExamples)[number];
  type FunctionParameterName = "value" | "low" | "high";
  // One step of a call, in the order it really runs: a condition being
  // evaluated, the outcome of a condition that held, or the final return.
  type FunctionStep = {
    line: number; // 0 to 3: which body line
    part: "condition" | "outcome" | "whole";
    holds?: boolean;
    returns?: number;
  };

  function runClamp(example: FunctionExample) {
    const { value, low, high } = example;
    const path: FunctionStep[] = [];
    const checks = [
      { holds: low > high, returns: undefined },
      { holds: value < low, returns: low },
      { holds: value > high, returns: high },
    ];
    for (const [line, check] of checks.entries()) {
      path.push({ line, part: "condition", holds: check.holds });
      if (check.holds) {
        path.push({ line, part: "outcome", returns: check.returns });
        return { steps: path, result: check.returns };
      }
    }
    path.push({ line: 3, part: "whole", returns: value });
    return { steps: path, result: value };
  }

  // The walkthrough runs on the page rhythm: every change lands on a
  // triangle beat (4 ticks, 0.6 s), and each call lasts exactly two enum
  // phrases (48 ticks, 7.2 s), however many lines it runs.
  const beatSeconds = (RANGE_RHYTHM_SUBDIVISION_MS * 4) / 1_000;
  const functionTiming = {
    parameterGap: beatSeconds,
    travelStart: 0,
    travelSeconds: beatSeconds,
    stepsStart: beatSeconds,
    // One level up: each step of the call takes half a beat (2 ticks).
    stepSeconds: beatSeconds / 2,
    returnSeconds: beatSeconds,
    fadeSeconds: beatSeconds,
  };

  function functionLoopLength(example: FunctionExample) {
    void example;
    return beatSeconds * 12;
  }

  function functionFrame(clock: number) {
    const total = functionExamples.reduce((sum, example) => sum + functionLoopLength(example), 0);
    let time = ((clock % total) + total) % total;
    let index = 0;
    while (time >= functionLoopLength(functionExamples[index])) {
      time -= functionLoopLength(functionExamples[index]);
      index += 1;
    }
    const example = functionExamples[index];
    const run = runClamp(example);
    const t = functionTiming;
    const clamp01 = (x: number) => Math.max(0, Math.min(1, x));
    const ease = (x: number) => 1 - Math.pow(1 - clamp01(x), 3);
    const stepsEnd = t.stepsStart + run.steps.length * t.stepSeconds;
    const length = functionLoopLength(example);
    const activeStep = time >= t.stepsStart && time < stepsEnd
      ? Math.floor((time - t.stepsStart) / t.stepSeconds)
      : -1;
    const fade = 1 - clamp01((time - (length - t.fadeSeconds)) / t.fadeSeconds);
    return {
      example,
      steps: run.steps,
      result: run.result,
      litParameters: 3,
      travel: ease((time - t.travelStart) / t.travelSeconds),
      activeStep,
      doneSteps: activeStep < 0 ? (time >= stepsEnd ? run.steps.length : 0) : activeStep,
      returning: ease((time - stepsEnd) / t.returnSeconds),
      // After the return the lit path only eases out, full at the landing
      // and fully grey by 75% of the rest of the call (or after 3 s),
      // well before the next call flushes it.
      pathFade: time < stepsEnd ? 1 : triggerFade(time - stepsEnd, Math.max(0.001, length - stepsEnd), 0.75),
      landed: time >= stepsEnd - t.stepSeconds && run.steps.length > 0
        && activeStep === run.steps.length - 1 || time >= stepsEnd,
      fade,
    };
  }
  let playing = $state(false);
  let audioEnabled = $state(false);
  let transportState = $state<TransportState>("stopped");
  let autoScrolling = $state(false);
  let autoScrollFrame: number | undefined;
  let nextAutoScrollTick = 0;
  let autoScrollAnchor: Element | undefined;
  let autoScrollAnchorPasses = 0;
  let step = $state(-1);
  let rhythmTick = 0;
  let triangleBeat = $state(-1);
  let trianglePanPhase = -Math.PI / 2;
  let squareBeat = $state(-1);
  let enumPulse = $state(-1);
  let enumCaseBeat = $state(-1);
  // 0 = the chord open, 1 = collapsed onto the root.
  let functionSwim = $state(0);
  // A static, finished example until the loop starts (and for reduced motion).
  // Raw: each tick replaces it whole, and its example is compared by identity
  // (a $state proxy is never the same object, so every tick was a new call).
  let functionView = $state.raw(functionFrame(functionLoopLength(functionExamples[0]) - 0.7));
  // The clamp declaration exactly as written in Language/Functions/Math.range
  // (inside `Math { … }`, shown here one level less indented).
  // Before the pulsator point the pieces show the previous shape: clamp in
  // the parenthesised spelling Range used until 29 November 2026
  // (`function name(a: Int, …): Int { … }`, branches written with `if`).
  // Clamp itself is newer than that spelling, so this is today's clamp
  // written the old way. Today's form is shown after the point.
  // The source line each step of runClamp runs on, in order.
  const functionStepLines = [1, 2, 3, 4] as const;

  // Highlighted from the shared sources (src/lib/code-pieces.ts) with the
  // compiler's roles or the hand-marked ones (see range-highlight.ts).
  const functionSourceTokens = highlightPiece("clampOld");
  // The construct piece: Color from Language/Core/Color.range (on the
  // ui-framework branch), its four members exactly as written there, in the
  // spelling with the construct keyword that Range used before 1 December.
  const constructSourceTokens = highlightPiece("colorOld");
  // Members are the indented lines between the declaration and its brace.
  const constructMemberCount = constructSourceTokens
    .filter((line, index) => index > 0 && index < constructSourceTokens.length - 1 && line.indent > 0)
    .length;
  const enumSourceTokens = highlightPiece("directionOld");


  const functionCodeLines = $derived(
    functionSourceTokens.map((line, lineIndex) => {
      if (lineIndex === 0) return line;
      const bodyLine = (functionStepLines as readonly number[]).indexOf(lineIndex);
      if (bodyLine < 0) return line;
      const step = functionView.activeStep >= 0
        ? functionView.steps[functionView.activeStep]
        : undefined;
      const here = step?.line === bodyLine ? step.part : undefined;
      // The path taken so far this call (up to and including the running
      // step) is lit; after the return it fades with the rest of the cycle.
      const ranBefore = functionView.steps
        .slice(0, functionView.activeStep >= 0 ? functionView.activeStep + 1 : functionView.doneSteps)
        .filter((done) => done.line === bodyLine)
        .map((done) => done.part);
      const fade = functionView.activeStep >= 0 ? 1 : functionPathFade;
      const text = line.tokens.map((token) => token.text).join("");
      return {
        indent: line.indent,
        tokens: tagParts(line.tokens, clampLineParts(text)).map((token) => ({
          ...token,
          lit: token.part !== undefined && ranBefore.includes(token.part),
          fade: token.part !== undefined && ranBefore.includes(token.part) ? fade : undefined,
        })),
        active: here !== undefined,
        partial: true,
        dim: true,
      };
    }),
  );
  // The call above the piece: its three numbers roll together on the
  // call's first beat; the result rolls in at the end when the return runs.
  const functionCallTokens = $derived<CodeToken[]>([
    { text: "clamp(value: ", kind: "plain" },
    { text: "", kind: "number", value: functionView.example.value },
    { text: ", low: ", kind: "plain" },
    { text: "", kind: "number", value: functionView.example.low },
    { text: ", high: ", kind: "plain" },
    { text: "", kind: "number", value: functionView.example.high },
    { text: ")", kind: "plain" },
    { text: "", kind: "number", value: functionShownResult, accent: true },
  ]);
  // The code highlights run on the audio clock: `highlightNow` is the time
  // being heard (the audio clock less the output latency), updated every
  // frame; each highlight is full at its trigger and then only eases out.
  let highlightNow = $state(0);
  // The enum's cases: the case lit on its split (one split every 24 ticks),
  // then easing back to the grey well before the next split.
  const enumSplitSeconds = (24 * RANGE_RHYTHM_SUBDIVISION_MS) / 1_000;
  let enumLitAt = $state<number[]>(Array(enumCases.length).fill(-Infinity));
  const enumCodeLines = $derived(
    enumSourceTokens.map((line, lineIndex) => {
      const member = lineIndex - 1;
      if (member < 0 || member >= enumCases.length) return line;
      return steppedLine(line, triggerFade(highlightNow - enumLitAt[member], enumSplitSeconds));
    }),
  );
  // The construct sweeps: from each cycle's downbeat a soft band glides
  // down through the five members over five beats, then rests for seven.
  // The hum follows the same curve, each member's chord tone coming
  // forward as the band passes it.
  let constructGlow = $state<number[]>(Array(constructMemberCount).fill(0));
  // The construct's members: lit as the strum crosses them, then fading
  // back to the grey with the ring.
  const constructCodeLines = $derived(
    constructSourceTokens.map((line, lineIndex) =>
      lineIndex >= 1 && lineIndex <= constructMemberCount
        ? steppedLine(line, constructGlow[lineIndex - 1] ?? 0)
        : line),
  );
  // The returned value shown on the return type: it rolls to each new result
  // on the beat the return lands.
  let functionShownResult = $state(10);
  let functionClock = 0;
  // When the transport last set functionClock (audio clock), so the path's
  // fade can run smoothly between ticks.
  let functionClockAt = -Infinity;
  let functionPathFade = $state(1);
  let functionLastFrame = 0;
  let introMix = $state<IntroMixSettings>({ ...DEFAULT_INTRO_MIX });
  let nextStepAt = 0;
  let rhythmClockStartedAt = 0;
  let environmentLayerPresence = 0;
  let collapseLayerPresence = 0;
  let macroLayerPresence = 0;
  let loopTimer: number | undefined;
  let audioContext: AudioContext | undefined;
  let audioRoute: RangeSoundRoute | undefined;
  let triangleBuffer: AudioBuffer | undefined;
  let blockBuffer: AudioBuffer | undefined;
  let masterGain: GainNode | undefined;
  let masterDryGain: GainNode | undefined;
  let masterLimiter: DynamicsCompressorNode | undefined;
  let masterReverbCenter: GainNode | undefined;
  let masterReverb: ConvolverNode | undefined;
  let masterReverbWet: GainNode | undefined;
  // The far reverb: under #graph the song is heard again from very far away,
  // in a long dark space (about 7 s), part of the same mix. Its send follows
  // #graph's presence; it is disconnected while #graph is away, so the
  // convolver costs nothing for the rest of the page. ?no=reverb turns it off.
  const FAR_REVERB_SEND = 0.55;
  const FAR_REVERB_WET = 0.5;
  let farSend: GainNode | undefined;
  let farInput: BiquadFilterNode | undefined;
  let farConnected = false;
  let enumReverbSend: GainNode | undefined;
  let scoreGain: GainNode | undefined;
  let scoreEnvironmentFilter: BiquadFilterNode | undefined;
  // One bus per mix channel, plus the triangle's own bus (on "forms" in the
  // mix) so it can outlast the collapse a little.
  type VoiceBus = IntroMixChannel | "triangle";
  const voiceBuses = new Map<VoiceBus, GainNode>();
  const transportLayerLevels = new Map<IntroMixChannel, number>();
  let transportRestoreGeneration = 0;
  let dwellTarget: Element | undefined;
  let dwellTimer: number | undefined;
  let dwellPatternIndex = 0;
  let rhythmElement: HTMLDivElement;
  let shaderCanvas: HTMLCanvasElement;
  let identityTrack: HTMLDivElement;
  let identityFigure: HTMLElement;
  let rhythmAudioControl: HTMLDivElement;
  let triangleStage: HTMLDivElement;
  let triangleFigure: HTMLElement;
  let enumFigure: HTMLElement;
  let functionFigure: HTMLElement;
  let constructFigure: HTMLElement;
  let squareStage: HTMLDivElement;
  let squareFigure: HTMLElement;
  let startShaderAnimation = () => {};
  let stopShaderAnimation = () => {};
  const activeOscillators = new Set<OscillatorNode>();
  const figureAudioStates = new WeakMap<HTMLElement, FigureAudioState>();

  const dwellSelectors = [
    ".identityExpression",
    ".triangleLabel",
    ".enumFigure .codeLine",
    ".squareLabel",
  ];

  function playDwellPattern() {
    if (!audioEnabled || !playing) return;
    const roots = [261.63, 293.66, 329.63, 392, 440, 493.88];
    const root = roots[dwellPatternIndex % roots.length];
    const complement = roots[(dwellPatternIndex + 2) % roots.length];
    dwellPatternIndex += 1;
    playTone(
      "identity",
      keyed(root),
      "sine",
      0.032,
      0.34,
      identityValuePan.identity,
    );
    window.setTimeout(() => {
      if (audioEnabled && playing) {
        playTone(
          "identity",
          keyed(complement),
          "triangle",
          0.026,
          0.3,
          identityValuePan.value,
        );
      }
    }, 145);
  }

  function trackNodeDwell(event: PointerEvent) {
    if (!audioEnabled || !playing) return;
    const pointX = event.clientX;
    const pointY = event.clientY;
    let closest: Element | undefined;
    let closestDistance = 86;
    for (const selector of dwellSelectors) {
      for (const candidate of document.querySelectorAll(selector)) {
        const rect = candidate.getBoundingClientRect();
        const distance = Math.hypot(
          pointX - (rect.left + rect.width / 2),
          pointY - (rect.top + rect.height / 2),
        );
        if (distance < closestDistance) {
          closest = candidate;
          closestDistance = distance;
        }
      }
    }
    if (closest === dwellTarget) return;
    window.clearTimeout(dwellTimer);
    dwellTarget = closest;
    if (!closest) return;
    dwellTimer = window.setTimeout(playDwellPattern, 720);
  }

  const vertexSource = `
    attribute vec2 a_position;

    void main() {
      gl_Position = vec4(a_position, 0.0, 1.0);
    }
  `;

  // How far each edge of the five-member figure bows in toward the centre:
  // 0 is a straight pentagon, 1 pulls each edge's middle to the centre.
  const MEMBER_EDGE_CURVE = 0.5;

  const fragmentSource = `
    precision highp float;

    uniform vec2 u_resolution;
    uniform vec2 u_origin;
    uniform float u_time;
    uniform float u_shape;
    uniform vec3 u_accent;

    vec2 segmentInfo(vec2 point, vec2 start, vec2 end, float offset) {
      vec2 edge = end - start;
      float edgeLength = length(edge);
      float projection = clamp(
        dot(point - start, edge) / max(dot(edge, edge), 0.0001),
        0.0,
        1.0
      );
      return vec2(
        length(point - (start + edge * projection)),
        offset + edgeLength * projection
      );
    }

    void chooseClosest(inout vec2 closest, vec2 candidate) {
      if (candidate.x < closest.x) closest = candidate;
    }

    float cyclicDistance(float first, float second, float period) {
      float direct = abs(first - second);
      return min(direct, period - direct);
    }

    vec3 srgbToLinear(vec3 color) {
      vec3 low = color / 12.92;
      vec3 high = pow((color + 0.055) / 1.055, vec3(2.4));
      return mix(low, high, step(vec3(0.04045), color));
    }

    vec3 linearToSrgb(vec3 color) {
      color = max(color, vec3(0.0));
      vec3 low = color * 12.92;
      vec3 high = 1.055 * pow(color, vec3(1.0 / 2.4)) - 0.055;
      return mix(low, high, step(vec3(0.0031308), color));
    }

    vec3 linearRgbToOklab(vec3 color) {
      float l = dot(color, vec3(0.4122214708, 0.5363325363, 0.0514459929));
      float m = dot(color, vec3(0.2119034982, 0.6806995451, 0.1073969566));
      float s = dot(color, vec3(0.0883024619, 0.2817188376, 0.6299787005));
      vec3 root = pow(max(vec3(l, m, s), vec3(0.0)), vec3(1.0 / 3.0));
      return vec3(
        dot(root, vec3(0.2104542553, 0.7936177850, -0.0040720468)),
        dot(root, vec3(1.9779984951, -2.4285922050, 0.4505937099)),
        dot(root, vec3(0.0259040371, 0.7827717662, -0.8086757660))
      );
    }

    vec3 oklabToLinearRgb(vec3 color) {
      float l = color.x + 0.3963377774 * color.y + 0.2158037573 * color.z;
      float m = color.x - 0.1055613458 * color.y - 0.0638541728 * color.z;
      float s = color.x - 0.0894841775 * color.y - 1.2914855480 * color.z;
      vec3 cube = vec3(l * l * l, m * m * m, s * s * s);
      return vec3(
        dot(cube, vec3(4.0767416621, -3.3077115913, 0.2309699292)),
        dot(cube, vec3(-1.2684380046, 2.6097574011, -0.3413193965)),
        dot(cube, vec3(-0.0041960863, -0.7034186147, 1.7076147010))
      );
    }

    vec3 whiteToAccentOklch(vec3 accent, float amount) {
      vec3 accentLab = linearRgbToOklab(srgbToLinear(accent));
      float hue = atan(accentLab.z, accentLab.y);
      float chroma = length(accentLab.yz);
      vec3 mixedLch = vec3(
        mix(1.0, accentLab.x, amount),
        chroma * amount,
        hue
      );
      vec3 mixedLab = vec3(
        mixedLch.x,
        mixedLch.y * cos(mixedLch.z),
        mixedLch.y * sin(mixedLch.z)
      );
      return linearToSrgb(oklabToLinearRgb(mixedLab));
    }

    void main() {
      vec2 localFragment = gl_FragCoord.xy - u_origin;
      vec2 point = vec2(localFragment.x, u_resolution.y - localFragment.y);
      vec2 closest = vec2(100000.0, 0.0);
      float perimeter = 1.0;
      float head = 0.0;
      float lineValueX = 0.0;
      float nearestVertexDistance = 0.0;
      float edgeSpan = 1.0;

      if (u_shape < 0.5) {
        vec2 start = vec2(8.0, u_resolution.y * 0.5);
        vec2 end = vec2(u_resolution.x - 8.0, u_resolution.y * 0.5);
        perimeter = length(end - start);
        closest = segmentInfo(point, start, end, 0.0);

        float cycle = mod(u_time, 1.8) / 0.9;
        float progress = cycle < 1.0 ? cycle : 2.0 - cycle;
        head = progress * perimeter;
        lineValueX = mix(start.x, end.x, progress);
        nearestVertexDistance = min(head, perimeter - head);
        edgeSpan = perimeter;
      } else if (u_shape < 1.5) {
        float scale = min(u_resolution.x / 320.0, u_resolution.y / 255.0);
        vec2 inset = (u_resolution - vec2(320.0, 255.0) * scale) * 0.5;
        vec2 a = inset + vec2(160.0, 35.0) * scale;
        vec2 b = inset + vec2(270.0, 225.5255888) * scale;
        vec2 c = inset + vec2(50.0, 225.5255888) * scale;
        float ab = length(b - a);
        float bc = length(c - b);
        float ca = length(a - c);
        perimeter = ab + bc + ca;
        closest = segmentInfo(point, a, b, 0.0);
        chooseClosest(closest, segmentInfo(point, b, c, ab));
        chooseClosest(closest, segmentInfo(point, c, a, ab + bc));
        edgeSpan = perimeter / 3.0;
        float circuitProgress = fract(u_time / 1.8);
        float edgePosition = circuitProgress * 3.0;
        float edgeIndex = floor(edgePosition);
        float edgeProgress = fract(edgePosition);
        float easedEdgeProgress = edgeProgress * edgeProgress *
          (3.0 - 2.0 * edgeProgress);
        head = (edgeIndex + easedEdgeProgress) * edgeSpan;
        nearestVertexDistance = min(
          cyclicDistance(head, 0.0, perimeter),
          min(
            cyclicDistance(head, ab, perimeter),
            cyclicDistance(head, ab + bc, perimeter)
          )
        );
      } else if (u_shape > 2.5) {
        float scale = min(u_resolution.x / 320.0, u_resolution.y / 260.0);
        vec2 inset = (u_resolution - vec2(320.0, 260.0) * scale) * 0.5;
        // Five corners of a regular pentagon, joined in order around the
        // outside by curves bowing in toward the centre, so the outline is a
        // soft five-pointed star with no crossing lines. Each edge is a
        // quadratic curve sampled into eight straight pieces.
        vec2 centre = inset + vec2(160.0, 135.0) * scale;
        float radius = 105.0 * scale;
        float stroke = 0.0;
        float offset = 0.0;
        for (int edge = 0; edge < 5; edge++) {
          float a0 = radians(-90.0 + 72.0 * float(edge));
          float a1 = radians(-90.0 + 72.0 * float(edge + 1));
          vec2 from = centre + radius * vec2(cos(a0), sin(a0));
          vec2 to = centre + radius * vec2(cos(a1), sin(a1));
          vec2 middle = (from + to) * 0.5;
          vec2 control = middle + (centre - middle) * ${MEMBER_EDGE_CURVE.toFixed(3)};
          vec2 previous = from;
          for (int piece = 1; piece <= 8; piece++) {
            float t = float(piece) / 8.0;
            float u = 1.0 - t;
            vec2 next = u * u * from + 2.0 * u * t * control + t * t * to;
            chooseClosest(closest, segmentInfo(point, previous, next, offset));
            offset += length(next - previous);
            previous = next;
          }
          if (edge == 0) stroke = offset;
        }
        perimeter = offset;
        edgeSpan = stroke;
        float circuitProgress = fract(u_time / 2.25);
        float edgePosition = circuitProgress * 5.0;
        float edgeIndex = floor(edgePosition);
        float edgeProgress = fract(edgePosition);
        float easedEdgeProgress = edgeProgress * edgeProgress *
          (3.0 - 2.0 * edgeProgress);
        head = (edgeIndex + easedEdgeProgress) * edgeSpan;
        float vertexPhase = mod(head, stroke);
        nearestVertexDistance = min(vertexPhase, stroke - vertexPhase);
      } else {
        float scale = min(u_resolution.x / 320.0, u_resolution.y / 260.0);
        vec2 inset = (u_resolution - vec2(320.0, 260.0) * scale) * 0.5;
        vec2 a = inset + vec2(60.0, 30.0) * scale;
        vec2 b = inset + vec2(260.0, 30.0) * scale;
        vec2 c = inset + vec2(260.0, 230.0) * scale;
        vec2 d = inset + vec2(60.0, 230.0) * scale;
        float ab = length(b - a);
        float bc = length(c - b);
        float cd = length(d - c);
        float da = length(a - d);
        perimeter = ab + bc + cd + da;
        closest = segmentInfo(point, a, b, 0.0);
        chooseClosest(closest, segmentInfo(point, b, c, ab));
        chooseClosest(closest, segmentInfo(point, c, d, ab + bc));
        chooseClosest(closest, segmentInfo(point, d, a, ab + bc + cd));
        edgeSpan = perimeter / 4.0;
        float circuitProgress = fract(u_time / 1.8);
        float edgePosition = circuitProgress * 4.0;
        float edgeIndex = floor(edgePosition);
        float edgeProgress = fract(edgePosition);
        float easedEdgeProgress = edgeProgress * edgeProgress *
          (3.0 - 2.0 * edgeProgress);
        head = (edgeIndex + easedEdgeProgress) * edgeSpan;
        nearestVertexDistance = min(
          min(
            cyclicDistance(head, 0.0, perimeter),
            cyclicDistance(head, ab, perimeter)
          ),
          min(
            cyclicDistance(head, ab + bc, perimeter),
            cyclicDistance(head, ab + bc + cd, perimeter)
          )
        );
      }

      vec3 color;
      float alpha;

      float pathDistance = abs(closest.y - head);
      if (u_shape >= 0.5) {
        pathDistance = min(pathDistance, perimeter - pathDistance);
      }
      float vertexProximity = 1.0 - smoothstep(
        0.0,
        edgeSpan * 0.42,
        nearestVertexDistance
      );
      float vertexEase = vertexProximity * vertexProximity *
        (3.0 - 2.0 * vertexProximity);
      float bloomScale = mix(0.52, 1.7, vertexEase);
      float valueRadius = (u_shape < 0.5
        ? max(u_resolution.x * 0.24, 1.0)
        : max(perimeter * 0.18, 1.0)) * bloomScale;
      float valueDistance = smoothstep(
        0.0,
        valueRadius,
        u_shape < 0.5
          ? abs(point.x - lineValueX)
          : pathDistance
      );
      color = whiteToAccentOklch(u_accent, valueDistance);
      alpha = 1.0 - smoothstep(1.7, 2.7, closest.x);

      if (u_shape < 0.5) {
        float halfHeight = u_resolution.y * 0.5;
        vec2 capsuleStart = vec2(halfHeight, halfHeight);
        vec2 capsuleEnd = vec2(
          u_resolution.x - halfHeight,
          halfHeight
        );
        float capsuleDistance = segmentInfo(
          point,
          capsuleStart,
          capsuleEnd,
          0.0
        ).x;
        float capsuleAlpha = 1.0 - smoothstep(
          max(halfHeight - 1.0, 0.0),
          halfHeight,
          capsuleDistance
        );
        alpha = capsuleAlpha;
      }

      gl_FragColor = vec4(color * alpha, alpha);
    }
  `;

  function createShader(
    context: WebGLRenderingContext,
    type: number,
    source: string,
  ) {
    const shader = context.createShader(type);
    if (!shader) return;
    context.shaderSource(shader, source);
    context.compileShader(shader);
    if (!context.getShaderParameter(shader, context.COMPILE_STATUS)) {
      console.warn("Rhythm shader failed to compile:", context.getShaderInfoLog(shader));
      context.deleteShader(shader);
      return;
    }
    return shader;
  }

  function masterOutput() {
    if (!audioContext) return;

    if (
      !masterGain ||
      !masterDryGain ||
      !masterLimiter ||
      !masterReverbCenter ||
      !masterReverb ||
      !masterReverbWet ||
      !scoreGain ||
      !scoreEnvironmentFilter
    ) {
      masterGain = audioContext.createGain();
      masterDryGain = audioContext.createGain();
      masterLimiter = audioContext.createDynamicsCompressor();
      masterReverbCenter = audioContext.createGain();
      masterReverb = audioContext.createConvolver();
      masterReverbWet = audioContext.createGain();
      enumReverbSend = audioContext.createGain();
      scoreGain = audioContext.createGain();
      scoreEnvironmentFilter = audioContext.createBiquadFilter();
      masterGain.gain.setValueAtTime(
        introMix.master,
        audioContext.currentTime,
      );
      scoreGain.gain.setValueAtTime(
        audioEnabled ? scoreLevelForEnvironment() : 0.0001,
        audioContext.currentTime,
      );
      scoreEnvironmentFilter.type = "lowpass";
      scoreEnvironmentFilter.frequency.setValueAtTime(
        environmentEqCutoff(),
        audioContext.currentTime,
      );
      scoreEnvironmentFilter.Q.setValueAtTime(
        0.42 + environmentLayerPresence * 0.38,
        audioContext.currentTime,
      );
      masterDryGain.gain.setValueAtTime(0.96, audioContext.currentTime);
      masterReverbCenter.channelCount = 1;
      masterReverbCenter.channelCountMode = "explicit";
      masterReverbCenter.channelInterpretation = "speakers";
      masterReverbWet.gain.setValueAtTime(0.32, audioContext.currentTime);
      enumReverbSend.gain.setValueAtTime(0.78, audioContext.currentTime);
      masterLimiter.threshold.setValueAtTime(-16, audioContext.currentTime);
      masterLimiter.knee.setValueAtTime(12, audioContext.currentTime);
      masterLimiter.ratio.setValueAtTime(2.5, audioContext.currentTime);
      masterLimiter.attack.setValueAtTime(0.012, audioContext.currentTime);
      masterLimiter.release.setValueAtTime(0.18, audioContext.currentTime);

      const impulseLength = Math.round(audioContext.sampleRate * 2.4);
      const impulse = audioContext.createBuffer(
        2,
        impulseLength,
        audioContext.sampleRate,
      );
      let seed = 0x4f1bbcdc;
      for (let channelIndex = 0; channelIndex < impulse.numberOfChannels; channelIndex += 1) {
        const channel = impulse.getChannelData(channelIndex);
        for (let index = 0; index < channel.length; index += 1) {
          seed = (seed * 1664525 + 1013904223) >>> 0;
          const noise = seed / 2147483648 - 1;
          const progress = index / Math.max(1, channel.length - 1);
          channel[index] = noise * Math.pow(1 - progress, 2.3) * 0.25;
        }
      }
      masterReverb.buffer = impulse;

      scoreGain.connect(scoreEnvironmentFilter).connect(masterGain);
      buildFarReverb(audioContext, scoreGain, masterLimiter);
      masterGain.connect(masterDryGain).connect(masterLimiter);
      masterGain
        .connect(masterReverbCenter)
        .connect(masterReverb)
        .connect(masterReverbWet)
        .connect(masterLimiter);
      enumReverbSend.connect(masterReverbCenter);
      if (audioRoute) masterLimiter.connect(audioRoute.input);
    }

    return masterGain;
  }

  function mixLevel(channel: VoiceBus) {
    return introMix[channel === "triangle" ? "forms" : channel];
  }

  // The collapse only fades the song (no pitch bend: George, 2 December).
  function pitchRatioFor(channel: IntroMixChannel) {
    void channel;
    return Math.pow(2, introMix.transpose / 12);
  }

  function identityLayerLevel() {
    const macroSidechain = Math.max(0.28, 1 - macroLayerPresence * 0.72);
    const environmentDissolve = Math.max(
      0.025,
      Math.pow(1 - environmentLayerPresence, 2.4),
    );
    return macroSidechain * environmentDissolve;
  }

  function propertiesLayerLevel() {
    return Math.max(
      0.015,
      Math.pow(1 - environmentLayerPresence, 3.2),
    );
  }

  // At the collapse every rhythmic layer folds away completely: fully
  // silent by the time the dot is centred.
  function collapseLevel() {
    return Math.max(0, 1 - collapseLayerPresence);
  }

  // The triangle folds only halfway by the dot; from the dot down to Thing
  // it fades on to silence (thingLayerPresence: 0 at the dot, 1 with Thing
  // centred), and below Thing it comes back with everything else.
  const TRIANGLE_AT_DOT = 0.5;
  let thingLayerPresence = 0;
  function triangleCollapseLevel() {
    if (thingLayerPresence <= 0) return 1 - (1 - TRIANGLE_AT_DOT) * collapseLayerPresence;
    if (thingLayerPresence < 1) return TRIANGLE_AT_DOT * (1 - thingLayerPresence);
    return collapseLevel();
  }

  // At the black hole the song thins to one texture: the hum, the sparse
  // triangle and the one pin voice (all on "forms") stay; the members, the
  // enum and the line's drones fall away with the hole's presence.
  // (forms rises a little, so the whole stays about as loud as before).
  const HOLE_THINNING: Partial<Record<IntroMixChannel, number>> = {
    properties: 0.85,
    enums: 0.9,
    identity: 0.6,
    forms: -0.5,
  };
  let holeLayerPresence = 0;
  // In the cosmos below the lexer the song nearly stills: the hits thin
  // away, the held hum stays (on "forms", which only thins a little).
  const COSMOS_THINNING: Partial<Record<IntroMixChannel, number>> = {
    properties: 0.95,
    enums: 0.95,
    identity: 0.8,
    forms: 0.45,
  };
  let cosmosLayerPresence = 0;

  function channelLayerLevel(bus: VoiceBus) {
    const channel = bus === "triangle" ? "forms" : bus;
    const thinned = (1 - (HOLE_THINNING[channel] ?? 0) * holeLayerPresence)
      * (1 - (COSMOS_THINNING[channel] ?? 0) * cosmosLayerPresence);
    if (bus === "triangle") return triangleCollapseLevel() * thinned;
    if (channel === "identity") return identityLayerLevel() * collapseLevel() * thinned;
    if (channel === "properties") return propertiesLayerLevel() * collapseLevel() * thinned;
    return collapseLevel() * thinned;
  }

  // A bus's level: the mix, the page's layers, and the transport.
  function busLevel(bus: VoiceBus) {
    return mixLevel(bus)
      * channelLayerLevel(bus)
      * (transportLayerLevels.get(bus === "triangle" ? "forms" : bus) ?? 1);
  }

  function updateBusLevels(timeConstant: number) {
    if (!audioContext) return;
    const now = audioContext.currentTime;
    for (const [bus, gain] of voiceBuses) {
      gain.gain.cancelScheduledValues(now);
      gain.gain.setTargetAtTime(busLevel(bus), now, timeConstant);
    }
  }

  // Both go through busLevel, so the collapse, the hole and the cosmos
  // always hold (a scroll or a #graph change never lifts them back up).
  function updateIdentityLayer(timeConstant: number) {
    if (!audioEnabled || !audioContext) return;
    const identityBus = voiceBuses.get("identity");
    if (!identityBus) return;
    identityBus.gain.cancelScheduledValues(audioContext.currentTime);
    identityBus.gain.setTargetAtTime(busLevel("identity"), audioContext.currentTime, timeConstant);
  }

  function updatePropertiesLayer(timeConstant: number) {
    if (!audioEnabled || !audioContext) return;
    const propertiesBus = voiceBuses.get("properties");
    if (!propertiesBus) return;
    propertiesBus.gain.cancelScheduledValues(audioContext.currentTime);
    propertiesBus.gain.setTargetAtTime(busLevel("properties"), audioContext.currentTime, timeConstant);
  }

  function voiceOutput(channel: VoiceBus) {
    const master = masterOutput();
    if (!master || !audioContext) return;
    const destination = channel === "keyboard" ? master : scoreGain;
    if (!destination) return;

    let bus = voiceBuses.get(channel);
    if (!bus) {
      bus = audioContext.createGain();
      bus.gain.setValueAtTime(busLevel(channel), audioContext.currentTime);
      bus.connect(destination);
      // On the local preview, each channel can be metered (headless checks).
      if (document.documentElement.hasAttribute("data-range-local-preview")) {
        const meter = audioContext.createAnalyser();
        meter.fftSize = 1024;
        bus.connect(meter);
        const meters = ((window as unknown as { __rhythmChannels?: Record<string, AnalyserNode> }).__rhythmChannels ??= {});
        meters[channel] = meter;
      }
      if (channel === "enums" && enumReverbSend) {
        bus.connect(enumReverbSend);
      }
      voiceBuses.set(channel, bus);
    }
    return bus;
  }

  function syncMixGains() {
    if (!audioContext) return;
    const now = audioContext.currentTime;
    masterGain?.gain.setTargetAtTime(introMix.master, now, 0.025);
    for (const [channel, bus] of voiceBuses) {
      bus.gain.setTargetAtTime(busLevel(channel), now, 0.025);
    }
  }

  function setScoreGain(level: number, timeConstant = 0.012) {
    if (!audioContext || !scoreGain) return;
    scoreGain.gain.setTargetAtTime(
      level,
      audioContext.currentTime,
      timeConstant,
    );
  }

  function scoreLevelForEnvironment() {
    return Math.max(0.62, 1 - environmentLayerPresence * 0.38);
  }

  function environmentEqCutoff() {
    const openCutoff = 16_000;
    const closedCutoff = 620;
    return openCutoff * Math.pow(
      closedCutoff / openCutoff,
      environmentLayerPresence,
    );
  }

  // A dark impulse: a slow swell (the space is far, so its first reflections
  // are lost), then a long decay, lowpassed as it is made so the tail
  // darkens; left and right decorrelated.
  function buildFarReverb(context: AudioContext, source: AudioNode, destination: AudioNode) {
    const rate = context.sampleRate;
    const length = Math.round(rate * 7);
    const impulse = context.createBuffer(2, length, rate);
    for (let channelIndex = 0; channelIndex < 2; channelIndex += 1) {
      const samples = impulse.getChannelData(channelIndex);
      let seed = 0x46415221 + channelIndex * 0x9e3779b1;
      let low = 0;
      for (let index = 0; index < length; index += 1) {
        seed = (seed * 1664525 + 1013904223) >>> 0;
        const noise = seed / 2147483648 - 1;
        const time = index / rate;
        // The tail loses its highs as it goes: the lowpass closes over time.
        const smoothing = 0.12 * Math.exp(-time / 2.2) + 0.02;
        low += (noise - low) * smoothing;
        const swell = Math.min(1, time / 0.45);
        samples[index] = low * swell * swell * Math.exp(-time / 1.9) * 0.9;
      }
    }
    farSend = context.createGain();
    farInput = context.createBiquadFilter();
    const highpass = context.createBiquadFilter();
    const predelay = context.createDelay(0.5);
    const convolver = context.createConvolver();
    const wet = context.createGain();
    farSend.gain.value = 0;
    farInput.type = "lowpass";
    farInput.frequency.value = 1_400;
    farInput.Q.value = 0.4;
    highpass.type = "highpass";
    highpass.frequency.value = 90;
    predelay.delayTime.value = 0.18;
    convolver.normalize = true;
    convolver.buffer = impulse;
    wet.gain.value = FAR_REVERB_WET;
    source.connect(farSend);
    farInput.connect(highpass).connect(predelay).connect(convolver).connect(wet).connect(destination);
    farConnected = false;
    updateFarReverb(0.01);
  }

  function updateFarReverb(timeConstant: number) {
    if (!audioContext || !farSend || !farInput) return;
    const level = perfOff("reverb") ? 0 : environmentLayerPresence * FAR_REVERB_SEND;
    const now = audioContext.currentTime;
    if (level > 0.002 && !farConnected) {
      farSend.connect(farInput);
      farConnected = true;
    }
    farSend.gain.cancelScheduledValues(now);
    farSend.gain.setTargetAtTime(level, now, timeConstant);
    if (level <= 0.002 && farConnected) {
      // Let the send close, then cut it so the convolver can go idle.
      const send = farSend;
      const input = farInput;
      window.setTimeout(() => {
        if (environmentLayerPresence * FAR_REVERB_SEND > 0.002 || !farConnected || send !== farSend) return;
        send.disconnect(input);
        farConnected = false;
      }, timeConstant * 5_000 + 200);
    }
  }

  function setEnvironmentScoreTreatment(timeConstant = 0.58) {
    if (!audioContext) return;
    updateFarReverb(timeConstant);
    setScoreGain(scoreLevelForEnvironment(), timeConstant);
    scoreEnvironmentFilter?.frequency.setTargetAtTime(
      environmentEqCutoff(),
      audioContext.currentTime,
      timeConstant,
    );
    scoreEnvironmentFilter?.Q.setTargetAtTime(
      0.42 + environmentLayerPresence * 0.38,
      audioContext.currentTime,
      timeConstant,
    );
  }

  function playTone(
    channel: IntroMixChannel,
    frequency: number,
    type: OscillatorType,
    volume: number,
    duration = 0.22,
    pan = 0,
    panEnd = pan,
    panDuration = duration,
  ) {
    if (!audioEnabled || !audioContext || volume <= 0.0005) return;
    const destination = voiceOutput(channel);
    if (!destination) return;

    const now = audioContext.currentTime;
    const oscillator = audioContext.createOscillator();
    const filter = audioContext.createBiquadFilter();
    const gain = audioContext.createGain();
    const stereo = audioContext.createStereoPanner();
    const peakVolume = Math.max(0.0001, volume);
    const velocity = Math.max(0, Math.min(1, volume / 0.16));
    const noteDuration = Math.max(0.05, duration * (0.7 + Math.sqrt(velocity) * 0.3));
    oscillator.type = type;
    oscillator.frequency.setValueAtTime(frequency, now);
    filter.type = "lowpass";
    filter.frequency.setValueAtTime(Math.max(420, frequency * 3.25), now);
    filter.Q.setValueAtTime(0.55, now);
    gain.gain.setValueAtTime(0.0001, now);
    gain.gain.exponentialRampToValueAtTime(peakVolume, now + 0.024);
    gain.gain.exponentialRampToValueAtTime(0.0001, now + noteDuration - 0.01);
    const startPan = Math.max(-1, Math.min(1, pan));
    const endPan = Math.max(-1, Math.min(1, panEnd));
    stereo.pan.setValueAtTime(startPan, now);
    if (endPan !== startPan) {
      stereo.pan.linearRampToValueAtTime(
        endPan,
        now + Math.min(noteDuration, Math.max(0.05, panDuration)),
      );
    }
    oscillator.connect(filter);
    filter.connect(gain);
    gain.connect(stereo).connect(destination);
    activeOscillators.add(oscillator);
    oscillator.onended = () => activeOscillators.delete(oscillator);
    oscillator.start(now);
    oscillator.stop(now + noteDuration);
  }

  function smoothRange(start: number, end: number, value: number) {
    if (end <= start) return value >= end ? 1 : 0;
    const progress = Math.max(0, Math.min(1, (value - start) / (end - start)));
    return progress * progress * (3 - 2 * progress);
  }

  // The song builds: a figure is silent until it scrolls into view, peaks
  // while centred, and once passed keeps playing underneath at a lower
  // level, so layers join one by one in page order as the reader goes down.
  const figurePeakLevel = 0.92;
  const figureBackgroundLevel = 0.48;

  function centeredRhythmVolume(target: HTMLElement) {
    trackFigureAudioStates();
    const position = figureScrollPosition(target);
    const { distancePastCenter, height, entryStartDistance, centerRadius } = position;
    const phase = figureAudioStates.get(target)?.phase ?? "before";

    if (phase === "before") return 0;
    if (phase === "entering") {
      return smoothRange(entryStartDistance, -centerRadius, distancePastCenter)
        * figurePeakLevel;
    }
    if (phase === "centered") return figurePeakLevel;

    const normalizationDistance = Math.max(
      window.innerHeight * 0.42,
      height * 0.75,
    );
    const centeredProximity = 1 - smoothRange(
      centerRadius,
      normalizationDistance,
      Math.abs(distancePastCenter),
    );
    return figureBackgroundLevel
      + (figurePeakLevel - figureBackgroundLevel) * centeredProximity;
  }

  function figureScrollPosition(target: HTMLElement): FigureScrollPosition {
    const glyph = target.querySelector<HTMLElement>(
      ".identityExpression, .shapeStage, .enumStage, .functionStage, .constructStage",
    ) ?? target;
    const rect = layoutTracker?.locate(glyph).rect
      ?? glyph.getBoundingClientRect();
    const distancePastCenter = window.innerHeight * 0.5 - (rect.top + rect.height * 0.5);
    const height = rect.height;
    const entryStartDistance = -(window.innerHeight + height) * 0.5;
    const centerRadius = Math.max(18, height * 0.14);
    const exitEndDistance = Math.max(window.innerHeight * 0.25, height * 0.65);
    return {
      distancePastCenter,
      height,
      entryStartDistance,
      centerRadius,
      progress: smoothRange(entryStartDistance, centerRadius, distancePastCenter),
      audioExitGain: 1 - smoothRange(
        centerRadius,
        exitEndDistance,
        distancePastCenter,
      ),
    };
  }

  function phaseForFigurePosition(position: FigureScrollPosition): FigureAudioPhase {
    if (position.distancePastCenter < position.entryStartDistance) return "before";
    if (position.distancePastCenter < -position.centerRadius) return "entering";
    if (position.distancePastCenter <= position.centerRadius) return "centered";
    return "passed";
  }

  function exposeFigurePhase(
    target: HTMLElement,
    state: FigureAudioState,
  ) {
    // Only on a change: this runs for every figure on every scroll frame,
    // between position reads, so any write here forces a style pass for each.
    if (target.dataset.scrollPhase !== state.phase) target.dataset.scrollPhase = state.phase;
  }

  function trackFigureAudioStates() {
    for (const target of [
      identityFigure,
      triangleFigure,
      enumFigure,
      functionFigure,
      constructFigure,
      squareFigure,
    ]) {
      if (!target) continue;
      const position = figureScrollPosition(target);
      const { distancePastCenter, entryStartDistance, centerRadius } = position;
      const state = figureAudioStates.get(target);

      if (!state) {
        const initialState = {
          phase: phaseForFigurePosition(position),
          lastDistance: distancePastCenter,
        } satisfies FigureAudioState;
        figureAudioStates.set(target, initialState);
        exposeFigurePhase(target, initialState);
        continue;
      }

      const movingDown = distancePastCenter > state.lastDistance + 0.5;
      const movingUp = distancePastCenter < state.lastDistance - 0.5;

      if (state.phase === "before" && movingDown && distancePastCenter >= entryStartDistance) {
        state.phase = phaseForFigurePosition(position);
      } else if (state.phase === "entering") {
        if (movingDown && distancePastCenter >= -centerRadius) {
          state.phase = phaseForFigurePosition(position);
        } else if (movingUp && distancePastCenter < entryStartDistance) {
          state.phase = "before";
        }
      } else if (state.phase === "centered") {
        if (movingDown && distancePastCenter > centerRadius) {
          state.phase = "passed";
        } else if (movingUp && distancePastCenter < -centerRadius) {
          state.phase = "entering";
        }
      } else if (state.phase === "passed" && movingUp) {
        state.phase = phaseForFigurePosition(position);
      }

      state.lastDistance = distancePastCenter;
      exposeFigurePhase(target, state);
    }
    stopShaderAnimation();
    updatePropertiesLayer(0.025);
  }

  function playTrianglePercussion(
    volumeScale: number,
    channel: IntroMixChannel = "forms",
    pan = 0,
    bus: VoiceBus = channel,
  ) {
    if (!audioEnabled || !audioContext || volumeScale <= 0.01) return;
    const destination = voiceOutput(bus);
    if (!destination) return;

    const now = audioContext.currentTime;
    const pitchRatio = pitchRatioFor(channel);
    triangleBuffer ??= (() => {
      const duration = 0.22;
      const length = Math.max(
        1,
        Math.round(audioContext.sampleRate * duration),
      );
      const buffer = audioContext.createBuffer(
        1,
        length,
        audioContext.sampleRate,
      );
      const samples = buffer.getChannelData(0);
      let seed = 0x6d2b79f5;
      let previousNoise = 0;

      for (let index = 0; index < length; index += 1) {
        const time = index / audioContext.sampleRate;
        const attack = Math.min(1, time / 0.0015);
        seed = (seed * 1664525 + 1013904223) >>> 0;
        const noise = seed / 2147483648 - 1;
        const brightNoise = noise - previousNoise * 0.82;
        const envelope = Math.exp(-time * 24);
        samples[index] = brightNoise * envelope * attack * 0.22;
        previousNoise = noise;
      }
      return buffer;
    })();

    const strike = audioContext.createBufferSource();
    const highpass = audioContext.createBiquadFilter();
    const lowpass = audioContext.createBiquadFilter();
    const gain = audioContext.createGain();
    const stereo = audioContext.createStereoPanner();
    strike.buffer = triangleBuffer;
    highpass.type = "highpass";
    highpass.frequency.setValueAtTime(1800 * pitchRatio, now);
    highpass.Q.setValueAtTime(0.18, now);
    lowpass.type = "lowpass";
    lowpass.frequency.setValueAtTime(6200 * pitchRatio, now);
    lowpass.frequency.setTargetAtTime(3400 * pitchRatio, now + 0.008, 0.045);
    lowpass.Q.setValueAtTime(0.18, now);
    gain.gain.setValueAtTime(0.2 * volumeScale, now);
    stereo.pan.setValueAtTime(Math.max(-1, Math.min(1, pan)), now);
    strike
      .connect(highpass)
      .connect(lowpass)
      .connect(gain)
      .connect(stereo)
      .connect(destination);
    strike.start(now);
  }

  function pulseTriangle(beat: number) {
    triangleBeat = beat;
    const pan = Math.sin(trianglePanPhase) * trianglePanDepth;
    trianglePanPhase = (trianglePanPhase + trianglePanStep) % (Math.PI * 2);
    playTrianglePercussion(
      centeredRhythmVolume(triangleFigure),
      "forms",
      pan,
      "triangle",
    );
  }

  function nextEnumCase() {
    if (enumCases.length < 2) return 0;
    if (enumCaseBeat < 0) return Math.floor(Math.random() * enumCases.length);
    const previous = enumCaseBeat;
    const offset = 1 + Math.floor(Math.random() * (enumCases.length - 1));
    return (previous + offset) % enumCases.length;
  }

  function pulseEnumSplit() {
    enumPulse = enumPulse === 0 ? 1 : 0;
    enumCaseBeat = nextEnumCase();
    enumLitAt[enumCaseBeat] = sweepClock();
    const volume = centeredRhythmVolume(enumFigure);
    const pan = Math.random() * 1.7 - 0.85;
    playTrianglePercussion(volume * 0.56, "enums", pan);
    playEnumTailBend(volume, pan);
  }

  const enumCaseNotes = [264, 330, 396, 440] as const;

  let lastPinStep = -1;
  const pinEchoes: { note: number; ticks: number; ring: number; pan: number }[] = [];

  function playMusicBoxPins(before: number | undefined, after: number | undefined) {
    if (!MUSIC_BOX_PINS || before === undefined || after === undefined || after <= before) return;
    if (Math.floor(after) === lastPinStep) return;
    const from = Math.floor(before * STEP_GLYPHS) + 1;
    const to = Math.floor(after * STEP_GLYPHS);
    for (const track of MUSIC_BOX_ALL_STRIPS ? musicBoxTracks : musicBoxTracks.slice(0, 1)) {
      const glyphs = strips[track.name];
      for (let index = from; index <= to; index += 1) {
        const glyph = glyphs[((index % glyphs.length) + glyphs.length) % glyphs.length];
        if (!glyph.pin) continue;
        lastPinStep = Math.floor(after);
        const note = musicBoxNotes[Math.min(2, glyph.depth ?? 0)] * track.octave;
        playPinNote(note, MUSIC_BOX_LEVEL, 4_800, track.pan);
        for (let ring = 1; ring <= PIN_ECHO_RINGS && ring < RING_TICKS.length; ring += 1) {
          pinEchoes.push({ note, ticks: RING_TICKS[ring], ring, pan: track.pan });
        }
        pinEchoes.sort((x, y) => x.ticks - y.ticks);
        return;
      }
    }
  }

  function playPinEchoes() {
    for (const echo of pinEchoes) echo.ticks -= 1;
    while (pinEchoes.length > 0 && pinEchoes[0].ticks <= 0) {
      const echo = pinEchoes.shift()!;
      playPinNote(echo.note, MUSIC_BOX_LEVEL * 0.5 ** echo.ring, 2_400 / 2 ** echo.ring, echo.pan);
    }
  }

  // One pin: a soft sine with a short gate, through a lowpass at `cutoff`.
  function playPinNote(note: number, level: number, cutoff: number, panAt: number) {
    if (!audioEnabled || !audioContext || level <= 0.0002) return;
    const destination = voiceOutput("forms");
    if (!destination) return;
    const context = audioContext;
    const at = context.currentTime + 0.005;
    const oscillator = context.createOscillator();
    oscillator.type = "sine";
    oscillator.frequency.value = keyed(note);
    const lowpass = context.createBiquadFilter();
    lowpass.type = "lowpass";
    lowpass.frequency.value = cutoff;
    const gain = context.createGain();
    gain.gain.value = 0;
    gain.gain.setValueAtTime(0, at);
    gain.gain.linearRampToValueAtTime(level, at + 0.004);
    gain.gain.setTargetAtTime(0, at + 0.06, 0.05);
    const pan = context.createStereoPanner();
    pan.pan.value = panAt;
    oscillator.connect(lowpass).connect(gain).connect(pan).connect(destination);
    activeOscillators.add(oscillator);
    oscillator.onended = () => {
      activeOscillators.delete(oscillator);
      lowpass.disconnect();
      gain.disconnect();
      pan.disconnect();
    };
    oscillator.start(at);
    oscillator.stop(at + 0.4);
  }

  function playEnumTailBend(volumeScale: number, pan: number) {
    if (!audioEnabled || !audioContext || volumeScale <= 0.01) return;
    const destination = voiceOutput("enums");
    if (!destination) return;

    const startAt = audioContext.currentTime + 0.024;
    const pitchRatio = pitchRatioFor("enums");
    const oscillator = audioContext.createOscillator();
    const filter = audioContext.createBiquadFilter();
    const gain = audioContext.createGain();
    const stereo = audioContext.createStereoPanner();
    oscillator.type = "sine";
    // Each case its own note (in A minor: north C, east E, south G, west A),
    // held steady, no bend. It is keyed as a held note, so it takes the
    // hum's key and its drone table: never a tritone against the hum, even
    // while a key change is being handed over.
    const caseNote = enumCaseNotes[Math.max(0, enumCaseBeat) % enumCaseNotes.length];
    oscillator.frequency.setValueAtTime(keyed(caseNote, { drone: true }) * pitchRatio, startAt);
    filter.type = "lowpass";
    filter.frequency.setValueAtTime(1_050 * rootRatio() * pitchRatio, startAt);
    filter.Q.setValueAtTime(0.55, startAt);
    gain.gain.setValueAtTime(0.0001, startAt);
    gain.gain.linearRampToValueAtTime(0.026 * volumeScale, startAt + 0.045);
    gain.gain.exponentialRampToValueAtTime(0.0001, startAt + 0.38);
    stereo.pan.setValueAtTime(Math.max(-1, Math.min(1, pan)), startAt);
    oscillator.connect(filter).connect(gain).connect(stereo).connect(destination);
    activeOscillators.add(oscillator);
    oscillator.onended = () => activeOscillators.delete(oscillator);
    oscillator.start(startAt);
    oscillator.stop(startAt + 0.4);
  }

  // The function runs like a small machine under the rhythm: tiny blips on
  // the transport's ticks as the call moves. A soft tick on every
  // subdivision while the body runs, a light tick as an argument arrives or
  // a line becomes active, a bright A-and-E blip one tick later when a
  // condition holds, a dull low tick when it does not, and a clear A and E
  // when the return lands. All in A minor, all a few dozen milliseconds.
  type MicrobeatKind = "argument" | "wait" | "resolve";
  const microbeatVoices: Record<MicrobeatKind, { frequencies: number[]; type: OscillatorType; level: number; seconds: number }> = {
    // The call's ding: soft and far off, in a sparse rhythm (functionDings).
    argument: { frequencies: [880], type: "sine", level: 0.012, seconds: 0.1 },
    // A condition being evaluated: a soft, unresolved B, a question hanging.
    wait: { frequencies: [987.77], type: "sine", level: 0.01, seconds: 0.035 },
    // An outcome that runs, or the final return: lands on A and E.
    resolve: { frequencies: [440, 659.26], type: "sine", level: 0.016, seconds: 0.05 },
  };

  // Where the ding falls in a call (its tick of 48) and how strong: once as
  // the arguments arrive, then, when the call has landed, three more, uneven
  // (3 + 3 + 2 of a beat pair), then rest.
  const functionDings: Readonly<Record<number, number>> = { 0: 1, 20: 0.5, 26: 0.7, 32: 0.4 };
  const DING_DRY = 0.4; // how much of it is near
  const DING_WET = 0.8; // and how much only comes back from the room
  const DING_CUTOFF = 1_300; // Hz: distance takes its edge off

  // The function's dings sway across the stereo field: a slow sine pan, one
  // full left-right-left sweep per call (12 beats), read from the audio
  // clock, so consecutive dings land at gradually shifting places. The
  // landing sits nearer the centre.
  function functionSwayPan(at: number, amount = 0.6) {
    const cycle = beatSeconds * 12;
    return Math.sin((2 * Math.PI * at) / cycle) * amount;
  }

  function playMicrobeat(kind: MicrobeatKind, strength = 1) {
    const volume = centeredRhythmVolume(functionFigure) * strength;
    if (!audioEnabled || !audioContext || volume <= 0.01) return;
    const destination = voiceOutput("forms");
    if (!destination) return;
    const voice = microbeatVoices[kind];
    const pitchRatio = pitchRatioFor("forms");
    const at = audioContext.currentTime + 0.005;
    const pan = audioContext.createStereoPanner();
    const soften = audioContext.createBiquadFilter();
    pan.pan.value = functionSwayPan(at, kind === "resolve" ? 0.2 : 0.6);
    soften.type = "lowpass";
    const far = kind === "argument";
    soften.frequency.value = far ? DING_CUTOFF : 3_200;
    soften.Q.value = 0.5;
    const near = audioContext.createGain();
    const room = audioContext.createGain();
    near.gain.value = far ? DING_DRY : 1;
    room.gain.value = far ? DING_WET * busLevel("forms") : 0;
    soften.connect(pan).connect(near).connect(destination);
    if (far && masterReverbCenter) pan.connect(room).connect(masterReverbCenter);
    for (const frequency of voice.frequencies) {
      const oscillator = audioContext.createOscillator();
      const gain = audioContext.createGain();
      oscillator.type = voice.type;
      oscillator.frequency.setValueAtTime(keyed(frequency) * pitchRatio, at);
      // A rounded onset (12 ms) and a gentle decay, no click at either end.
      const peak = voice.level * volume * 0.8;
      const length = Math.max(0.06, voice.seconds * 1.6);
      gain.gain.value = 0;
      gain.gain.setValueAtTime(0, at);
      gain.gain.linearRampToValueAtTime(peak, at + 0.012);
      gain.gain.setTargetAtTime(0, at + 0.014, length / 3);
      oscillator.connect(gain).connect(soften);
      activeOscillators.add(oscillator);
      oscillator.onended = () => {
        activeOscillators.delete(oscillator);
        gain.disconnect();
      };
      oscillator.start(at);
      oscillator.stop(at + length * 1.6);
    }
    window.setTimeout(() => {
      soften.disconnect();
      pan.disconnect();
      near.disconnect();
      room.disconnect();
    }, (voice.seconds * 2.6 + 0.3) * 1_000);
  }

  // One sound per step the call actually runs, on that step's beat: a
  // waiting tick for each condition, a resolving one for the outcome or the
  // return. A call that returns early has a shorter phrase, then rests.
  function playFunctionMicrobeats(
    previous: ReturnType<typeof functionFrame>,
    next: ReturnType<typeof functionFrame>,
  ) {
    const ding = functionDings[(rhythmTick - 1) % 48];
    if (ding !== undefined) playMicrobeat("argument", ding);
    if (next.activeStep >= 0 && next.activeStep !== previous.activeStep) {
      const step = next.steps[next.activeStep];
      playMicrobeat(step.part === "condition" ? "wait" : "resolve");
    }
  }

  // After the collapse a second song builds from the today's-syntax pieces
  // (enum, construct, function), each answering its earlier form on the same
  // transport, in harmony with it but in the opposite character: dry,
  // damped and almost cut, with a thin zingy tone and stone-impact attacks
  // (rocks struck together in a quick flurry of frames):
  //   enum: steps its cases in order on the off-beats (half a beat after every
  //     second beat), one bell per case, E5 G5 A5 C6, above the first enum's C;
  //   construct: strums on beat 3 of the 12-beat cycle (answering the first
  //     construct's downbeat), B4 D5 E5 A5, the add9 and 11 over its A minor 7,
  //     so the two strums together make one fuller chord, as a quick dry
  //     rattle with almost no sustain (the long ring is the first half's);
  //   function: runs its own clamp call half a call behind the first one, its
  //     micro-beats an octave above (E6 waiting, A5 and E6 landing).
  // Each is as loud as it is close to the middle of the screen.
  // One tuning for both halves: the just ratios over A that the first
  // construct's chord uses (A = 220 · 1, 9/8, 4/3, 3/2, 9/5, 12/5 …).
  const todayEnumNotes = [660, 792, 880, 1_056]; // E5 G5 A5 C6
  const todayConstructNotes = [495, 586.67, 660, 880]; // B4 D5 E5 A5
  let todayEnumStep = -1;
  const todayEnumLitAt = Array(4).fill(-Infinity);
  let todayConstructAt = -Infinity;
  let todayView = functionFrame(functionLoopLength(functionExamples[0]) - 0.7);

  function elementProximity(selector: string) {
    const element = document.querySelector<HTMLElement>(selector);
    if (!element) return 0;
    const rect = element.getBoundingClientRect();
    const viewportHeight = window.innerHeight;
    if (rect.bottom <= 0 || rect.top >= viewportHeight) return 0;
    const offset = Math.abs(rect.top + rect.height / 2 - viewportHeight / 2);
    const linear = Math.max(0, 1 - offset / (viewportHeight / 2 + rect.height / 2));
    return linear * linear * (3 - 2 * linear);
  }

  let stoneNoise: AudioBuffer | undefined;

  // One stone impact, optionally with a pitched tone: a tight cluster of
  // very short filtered-noise hits (frames of a collision) through fixed
  // resonances near 1.8, 3.2 and 5 kHz, and a thin, slightly inharmonic,
  // high-passed tone gated to a few dozen milliseconds. No reverb, no tail.
  function playStone(
    frequency: number | undefined,
    level: number,
    delaySeconds = 0,
    hits = 3,
    impactAmount = 1,
  ) {
    if (!audioEnabled || !audioContext || level <= 0.0005) return;
    const destination = voiceOutput("forms");
    if (!destination) return;
    const context = audioContext;
    const at = context.currentTime + 0.005 + delaySeconds;
    stoneNoise ??= functionNoiseBuffer(context);

    // The stone rings on three scale notes (about 1.8, 3.2 and 5.3 kHz).
    const resonances = [1_800, 3_200, 5_000].map((center) => {
      const band = context.createBiquadFilter();
      band.type = "bandpass";
      band.frequency.value = keyed(center);
      band.Q.value = 9;
      return band;
    });
    const impact = context.createGain();
    impact.gain.value = 0;
    impact.connect(destination);
    for (const band of resonances) band.connect(impact);
    // The flurry: 2 to 4 hits within about 60 ms, each quieter.
    const spacings = [0, 0.017, 0.031, 0.052];
    const sources: AudioScheduledSourceNode[] = [];
    for (let hit = 0; hit < hits; hit += 1) {
      const start = at + spacings[hit];
      const source = context.createBufferSource();
      const burst = context.createGain();
      source.buffer = stoneNoise;
      burst.gain.value = 0;
      burst.gain.setValueAtTime(0, start);
      burst.gain.linearRampToValueAtTime(1 - hit * 0.22, start + 0.001);
      burst.gain.exponentialRampToValueAtTime(0.001, start + 0.009);
      source.connect(burst);
      for (const band of resonances) burst.connect(band);
      source.start(start, Math.random() * 1.5, 0.012);
      sources.push(source);
    }
    impact.gain.setValueAtTime(level * 2.2 * impactAmount, at);
    impact.gain.setValueAtTime(level * 2.2 * impactAmount, at + 0.07);
    impact.gain.linearRampToValueAtTime(0, at + 0.075);

    let partials: OscillatorNode[] = [];
    let toneNodes: AudioNode[] = [];
    if (frequency !== undefined) {
      const pitchRatio = pitchRatioFor("forms");
      const highpass = context.createBiquadFilter();
      const tone = context.createGain();
      highpass.type = "highpass";
      highpass.frequency.value = 700;
      highpass.Q.value = 0.7;
      tone.gain.value = 0;
      // Gated: a quick attack, held for 40 ms, cut in 4 ms.
      tone.gain.setValueAtTime(0, at);
      tone.gain.linearRampToValueAtTime(level, at + 0.002);
      tone.gain.setValueAtTime(level, at + 0.04);
      tone.gain.linearRampToValueAtTime(0, at + 0.044);
      highpass.connect(tone).connect(destination);
      // Thin and zingy: the note, plus two slightly inharmonic high partials.
      partials = ([[1, "square", 0.35], [2.76, "sine", 0.5], [5.43, "sine", 0.3]] as const)
        .map(([ratio, type, amount]) => {
          const oscillator = context.createOscillator();
          const gain = context.createGain();
          oscillator.type = type;
          oscillator.frequency.value = keyed(frequency) * ratio * pitchRatio;
          gain.gain.value = amount;
          oscillator.connect(gain).connect(highpass);
          toneNodes.push(gain);
          return oscillator;
        });
      toneNodes.push(highpass, tone);
    }
    for (const oscillator of partials) {
      oscillator.start(at);
      oscillator.stop(at + 0.05);
      activeOscillators.add(oscillator);
    }
    const last = partials[0] ?? null;
    window.setTimeout(() => {
      for (const oscillator of partials) activeOscillators.delete(oscillator);
      for (const node of [...resonances, impact, ...toneNodes]) node.disconnect();
      for (const source of sources) source.disconnect();
    }, (delaySeconds + 0.3) * 1_000);
    void last;
  }

  // The second half uses the first half's own instruments, damped: the same
  // source (the enum's sine, the construct's glottal voice, the function's
  // blips) at a harmonised note, gated to a few dozen milliseconds, high-
  // passed and dry, with only a light stone flurry on the attack.
  function playDampedTwin(
    source: "sine" | "glottal",
    frequency: number,
    level: number,
    delaySeconds = 0,
    gateSeconds = 0.045,
    sway?: number,
    fixedPan?: number,
  ) {
    if (!audioEnabled || !audioContext || level <= 0.0005) return;
    const destination = voiceOutput("forms");
    if (!destination) return;
    const context = audioContext;
    const at = context.currentTime + 0.005 + delaySeconds;
    const oscillator = context.createOscillator();
    if (source === "glottal") oscillator.setPeriodicWave(functionGlottalPulse(context));
    else oscillator.type = "sine";
    oscillator.frequency.value = keyed(frequency) * pitchRatioFor("forms");
    const highpass = context.createBiquadFilter();
    highpass.type = "highpass";
    highpass.frequency.value = source === "glottal" ? 450 : 600;
    highpass.Q.value = 0.7;
    const gain = context.createGain();
    gain.gain.value = 0;
    gain.gain.setValueAtTime(0, at);
    gain.gain.linearRampToValueAtTime(level, at + (sway === undefined ? 0.003 : 0.01));
    gain.gain.setValueAtTime(level, at + gateSeconds);
    gain.gain.linearRampToValueAtTime(0, at + gateSeconds + (sway === undefined ? 0.005 : 0.012));
    const pan = context.createStereoPanner();
    pan.pan.value = fixedPan ?? (sway === undefined ? 0 : functionSwayPan(at, sway));
    oscillator.connect(highpass).connect(gain).connect(pan).connect(destination);
    activeOscillators.add(oscillator);
    oscillator.onended = () => {
      activeOscillators.delete(oscillator);
      highpass.disconnect();
      gain.disconnect();
      pan.disconnect();
    };
    oscillator.start(at);
    oscillator.stop(at + gateSeconds + 0.02);
    // A light stone flurry on the attack only.
    playStone(undefined, level * 0.35, delaySeconds, 2);
  }

  function stepTodayTracks(tick: number) {
    // Enum: one case per off-beat after every second beat.
    if ((tick - 1) % 8 === 6) {
      todayEnumStep = (todayEnumStep + 1) % todayEnumNotes.length;
      codeRhythm.enumLine = todayEnumStep;
      todayEnumLitAt[todayEnumStep] = sweepClock() + 0.015;
      // The enum's own strike, dry, and its tone, damped, a third above.
      const enumLevel = elementProximity('[data-now="enum"]');
      playTrianglePercussion(enumLevel * 0.3, "forms", 0.2);
      playDampedTwin("sine", todayEnumNotes[todayEnumStep], 0.012 * enumLevel, 0.01, 0.05);
    }
    // Construct: a rolled strum on beat 3 of each 12-beat cycle.
    if ((tick - 1) % 48 === 12) {
      todayConstructAt = sweepClock() + 0.005;
      const level = 0.007 * elementProximity('[data-now="construct"]');
      // A quick dry rattle across the members, almost cut.
      const step = constructStrumSeconds / (todayConstructNotes.length - 1);
      todayConstructNotes.forEach((frequency, index) => {
        playDampedTwin("glottal", frequency, level * 1.6, index * step, 0.045);
      });
    }
    // Function: the same call, half a call behind, micro-beats an octave up.
    const previous = todayView;
    todayView = functionFrame(functionClock + functionLoopLength(functionExamples[0]) / 2);
    codeRhythm.call = {
      example: todayView.example,
      steps: todayView.steps,
      activeStep: todayView.activeStep,
      doneSteps: todayView.doneSteps,
      pathFade: todayView.pathFade,
    };
    if (todayView.landed && !previous.landed && todayView.result !== undefined) {
      codeRhythm.shownResult = todayView.result;
    }
    const level = elementProximity('[data-now="function"]');
    // A new call: the damped ding, twice its micro-beats' length.
    if (level > 0.01 && todayView.example !== previous.example) {
      playDampedTwin("sine", 880, 0.008 * level, 0, 0.08, 0.6);
    }
    if (level > 0.01 && todayView.activeStep >= 0 && todayView.activeStep !== previous.activeStep) {
      const step = todayView.steps[todayView.activeStep];
      // The first half's waiting and landing blips, damped, higher.
      if (step.part === "condition") playDampedTwin("sine", 1_320, 0.0065 * level, 0, 0.025, 0.6);
      else {
        playDampedTwin("sine", 880, 0.008 * level, 0, 0.04, 0.2);
        playDampedTwin("sine", 1_320, 0.0055 * level, 0, 0.04, 0.2);
      }
    }
  }

  function clearEnumVisuals() {
    enumPulse = -1;
    enumCaseBeat = -1;
  }

  // The construct hums like women's voices: one set of voices runs while
  // its figure is near the middle of the screen (and underneath once
  // passed), and it hums once per 12-beat cycle, on the downbeat.
  const functionSwimLevel = 0.012;

  type FunctionSwimVoices = {
    oscillators: { oscillator: OscillatorNode; frequency: number; written: number }[];
    tubeDelay: DelayNode;
    noteLevels: GainNode[][];
    sources: AudioScheduledSourceNode[];
    mouths: BiquadFilterNode[];
    tubeLoop: BiquadFilterNode;
    breath: GainNode;
    output: GainNode;
    nodes: AudioNode[];
    root: number;
  };
  let functionSwimVoices: FunctionSwimVoices | undefined;
  let functionSwimFrame: number | undefined;
  let functionSwimProximity = 0;

  // Full in the middle of the viewport, smoothly to zero at the edges.
  function functionProximity() {
    if (!constructFigure) return 0;
    const glyph = constructFigure.querySelector(".constructStage") ?? constructFigure;
    const rect = glyph.getBoundingClientRect();
    const viewportHeight = window.innerHeight;
    if (rect.bottom <= 0 || rect.top >= viewportHeight) return 0;
    const offset = Math.abs(rect.top + rect.height / 2 - viewportHeight / 2);
    const linear = Math.max(0, 1 - offset / (viewportHeight / 2 + rect.height / 2));
    return linear * linear * (3 - 2 * linear);
  }

  function functionNoiseBuffer(context: AudioContext) {
    const length = context.sampleRate * 2;
    const buffer = context.createBuffer(1, length, context.sampleRate);
    const samples = buffer.getChannelData(0);
    let seed = 0x5eed1234;
    for (let index = 0; index < length; index += 1) {
      seed = (seed * 1664525 + 1013904223) >>> 0;
      samples[index] = seed / 2147483648 - 1;
    }
    return buffer;
  }
  let functionBreathBuffer: AudioBuffer | undefined;

  // A closed-mouth "mmm": a strong low formant, faint upper ones, then a
  // gentle low-pass. Low voices sit on 250 Hz, upper voices on 320 Hz.
  // A woman's closed-mouth hum (nasal murmur): a strong resonance near
  // 300 Hz, a nasal dip near 900 Hz, faint resonances near 2.4 and 3 kHz,
  // then a gentle low-pass. `scale` gives each singer a different head size.
  function functionHumFormants(
    context: AudioContext,
    scale: number,
    destination: AudioNode,
    nodes: AudioNode[],
    mouths: BiquadFilterNode[],
  ) {
    const now = context.currentTime;
    const input = context.createGain();
    const nasal = context.createBiquadFilter();
    const mouth = context.createBiquadFilter();
    nasal.type = "notch";
    nasal.frequency.setValueAtTime(900 * scale, now);
    nasal.Q.setValueAtTime(1.6, now);
    mouth.type = "lowpass";
    mouth.frequency.setValueAtTime(1_600, now);
    mouth.Q.setValueAtTime(0.5, now);
    nasal.connect(mouth).connect(destination);
    nodes.push(input, nasal, mouth);
    mouths.push(mouth);
    for (const [frequency, q, level] of [
      [300, 4, 1],
      [2_400, 8, 0.06],
      [3_000, 10, 0.035],
    ] as const) {
      const band = context.createBiquadFilter();
      const gain = context.createGain();
      band.type = "bandpass";
      band.frequency.setValueAtTime(frequency * scale, now);
      band.Q.setValueAtTime(q, now);
      gain.gain.setValueAtTime(level, now);
      input.connect(band).connect(gain).connect(nasal);
      nodes.push(band, gain);
    }
    return input;
  }

  // A glottal pulse rather than a synth wave: harmonics falling about 12 dB
  // per octave, shaped like a Rosenberg pulse with an open quotient of 0.6.
  let functionGlottalWave: PeriodicWave | undefined;
  function functionGlottalPulse(context: AudioContext) {
    if (functionGlottalWave) return functionGlottalWave;
    const harmonics = 48;
    const real = new Float32Array(harmonics + 1);
    const imag = new Float32Array(harmonics + 1);
    const open = 0.6;
    for (let n = 1; n <= harmonics; n += 1) {
      const envelope = Math.abs(Math.sin(Math.PI * n * open) / (Math.PI * n * open));
      // A softer, breathier pulse: harmonics fall a little faster than
      // 12 dB per octave.
      const amplitude = (1 / Math.pow(n, 2.4)) * (0.35 + 0.65 * envelope);
      real[n] = 0;
      imag[n] = amplitude;
    }
    functionGlottalWave = context.createPeriodicWave(real, imag);
    return functionGlottalWave;
  }

  function startFunctionSwimVoices() {
    if (functionSwimVoices || !audioContext) return;
    const destination = voiceOutput("forms");
    if (!destination) return;
    const context = audioContext;
    const now = context.currentTime;
    const pitchRatio = pitchRatioFor("forms");
    const breath = context.createGain();
    const output = context.createGain();
    // Intrinsic zero, not a scheduled event: the first distance update
    // cancels scheduled values, and cancelling a setValueAtTime(0) would
    // drop the gain back to its default of 1 for a loud instant.
    output.gain.value = 0;
    breath.gain.value = 0;
    // A warm brass tube around the voices: a short feedback delay tuned to
    // A (1/220 s) with a lowpass and a DC-blocking highpass in its loop, so it
    // rings softly on A's harmonics, then a broad body near 700 Hz and a soft
    // roll-off above 3 kHz. About half tube, half dry.
    const humMix = context.createGain();
    const dry = context.createGain();
    const tubeIn = context.createGain();
    const tubeDelay = context.createDelay(0.05);
    const tubeLoopFilter = context.createBiquadFilter();
    const tubeDcBlock = context.createBiquadFilter();
    const tubeFeedback = context.createGain();
    const tubeBody = context.createBiquadFilter();
    const tubeShelf = context.createBiquadFilter();
    const tubeWet = context.createGain();
    dry.gain.value = 0.55;
    tubeIn.gain.value = 0.5;
    tubeDelay.delayTime.value = 1 / (keyed(functionBodyFrequency, { drone: true }) * pitchRatio);
    tubeLoopFilter.type = "lowpass";
    tubeLoopFilter.frequency.value = 2_500;
    tubeLoopFilter.Q.value = 0.5;
    tubeDcBlock.type = "highpass";
    tubeDcBlock.frequency.value = 60;
    tubeDcBlock.Q.value = 0.5;
    tubeFeedback.gain.value = 0.6;
    tubeBody.type = "peaking";
    tubeBody.frequency.value = 700;
    tubeBody.Q.value = 0.7;
    tubeBody.gain.value = 3;
    tubeShelf.type = "highshelf";
    tubeShelf.frequency.value = 3_000;
    tubeShelf.gain.value = -6;
    tubeWet.gain.value = 0.45;
    breath.connect(dry).connect(humMix);
    breath.connect(tubeIn).connect(tubeDelay);
    tubeDelay.connect(tubeLoopFilter).connect(tubeDcBlock).connect(tubeFeedback).connect(tubeDelay);
    tubeDelay.connect(tubeBody).connect(tubeShelf).connect(tubeWet).connect(humMix);
    humMix.connect(output).connect(destination);
    const nodes: AudioNode[] = [
      breath, output, humMix, dry, tubeIn, tubeDelay, tubeLoopFilter,
      tubeDcBlock, tubeFeedback, tubeBody, tubeShelf, tubeWet,
    ];
    const sources: AudioScheduledSourceNode[] = [];
    // A choir needs a room: send some of the hum to the page's reverb.
    if (masterReverbCenter) {
      const roomSend = context.createGain();
      roomSend.gain.setValueAtTime(0.9, now);
      output.connect(roomSend).connect(masterReverbCenter);
      nodes.push(roomSend);
    }
    const mouths: BiquadFilterNode[] = [];
    // Three singers per part, each with a slightly different head size.
    const heads = [0.97, 1, 1.03].map((scale) =>
      functionHumFormants(context, scale, breath, nodes, mouths)
    );
    const glottal = functionGlottalPulse(context);

    // One regular vibrato shared by every singer: 5 Hz, 6 cents.
    const vibrato = context.createOscillator();
    const vibratoDepth = context.createGain();
    vibrato.frequency.setValueAtTime(5, now);
    vibratoDepth.gain.setValueAtTime(6, now);
    vibrato.connect(vibratoDepth);
    vibrato.start(now);
    sources.push(vibrato);
    nodes.push(vibrato, vibratoDepth);

    // A slow pan sway; the notes themselves never move.
    const sway = context.createOscillator();
    const swayDepth = context.createGain();
    sway.frequency.setValueAtTime(0.07, now);
    swayDepth.gain.setValueAtTime(0.22, now);
    sway.connect(swayDepth);
    sway.start(now);
    sources.push(sway);
    nodes.push(sway, swayDepth);

    const chord = functionParameters.flatMap((parameter) => parameter.frequencies);
    const noteLevels: GainNode[][] = chord.map(() => []);
    const oscillators = chord.flatMap((frequency, noteIndex) => {
      const notePan = (noteIndex / (chord.length - 1) - 0.5) * 0.7;
      // Three singers per part on exactly the same pitch (they differ only in
      // head size), sharing one regular, shallow vibrato: a machine made of
      // voices, with no beating between them.
      return [0, 0, 0].map((offset, singerIndex) => {
        const singer = context.createOscillator();
        const level = context.createGain();
        const stereo = context.createStereoPanner();
        singer.setPeriodicWave(glottal);
        singer.frequency.setValueAtTime(keyed(frequency, { drone: true }) * pitchRatio, now);
        singer.detune.setValueAtTime(offset, now);
        vibratoDepth.connect(singer.detune);
        swayDepth.connect(stereo.pan);
        level.gain.value = 0;
        noteLevels[noteIndex].push(level);
        stereo.pan.setValueAtTime(
          Math.max(-1, Math.min(1, notePan + (singerIndex - 1) * 0.18)),
          now,
        );
        singer.connect(level).connect(stereo).connect(heads[singerIndex]);
        singer.start(now);
        sources.push(singer);
        nodes.push(singer, level, stereo);
        return { oscillator: singer, frequency: keyed(frequency, { drone: true }) * pitchRatio, written: frequency };
      });
    });

    // A very quiet breath through the same mouth shape.
    functionBreathBuffer ??= functionNoiseBuffer(context);
    const air = context.createBufferSource();
    const airGain = context.createGain();
    air.buffer = functionBreathBuffer;
    air.loop = true;
    airGain.gain.setValueAtTime(0.018, now);
    air.connect(airGain);
    const airBand = context.createBiquadFilter();
    airBand.type = "bandpass";
    airBand.frequency.value = 3_800;
    airBand.Q.value = 0.6;
    airGain.connect(airBand).connect(breath);
    nodes.push(airBand);
    air.start(now);
    sources.push(air);
    nodes.push(air, airGain);

    functionSwimVoices = {
      oscillators,
      noteLevels,
      sources,
      mouths,
      tubeLoop: tubeLoopFilter,
      tubeDelay,
      breath,
      output,
      nodes,
      root: keyed(functionBodyFrequency, { drone: true }) * pitchRatio,
    };
  }

  function stopFunctionSwimVoices() {
    const voices = functionSwimVoices;
    functionSwimVoices = undefined;
    functionSwimProximity = 0;
    if (!voices || !audioContext) return;
    const now = audioContext.currentTime;
    voices.output.gain.cancelScheduledValues(now);
    voices.output.gain.setTargetAtTime(0, now, 0.06);
    for (const source of voices.sources) {
      try {
        source.stop(now + 0.45);
      } catch {
        // Already stopped.
      }
    }
    window.setTimeout(() => {
      for (const node of voices.nodes) node.disconnect();
    }, 600);
  }

  // The construct strums. On its cycle's downbeat the band flicks down
  // through every member in about a quarter of a second, each member's
  // voice entering as the band crosses it (a rolled chord, low to high),
  // and the chord then sustains through the tube, fading over several beats.
  // Half way through the cycle a softer strum rolls back up, high to low.
  // The flick takes the same total time for any number of members; the
  // drawing and the voices read the same envelopes on the audio clock.
  const constructStrumSeconds = 0.24;
  const constructSustainSeconds = beatSeconds * 5;
  const constructCycleSeconds = beatSeconds * 12;
  const constructStrums = [
    { at: 0, strength: 1, upward: false },
    { at: beatSeconds * 6, strength: 0.55, upward: true },
  ];
  let constructSweepAt = -Infinity;

  function sweepClock() {
    return audioContext?.currentTime ?? performance.now() / 1_000;
  }

  // When member `index` is reached by strum `strum`, in seconds from the cycle.
  function constructOnset(strum: (typeof constructStrums)[number], index: number) {
    const step = constructMemberCount > 1
      ? constructStrumSeconds / (constructMemberCount - 1)
      : 0;
    const order = strum.upward ? constructMemberCount - 1 - index : index;
    return strum.at + order * step;
  }

  // One member's envelope: a soft but definite onset, then a long decay.
  function constructEnvelope(since: number) {
    if (since < 0) return 0;
    const attack = 0.025;
    if (since < attack) return since / attack;
    return Math.exp(-(since - attack) / (constructSustainSeconds / 3));
  }

  // How bright member `index` is drawn: full (at the strum's strength) the
  // instant the band crosses it, then easing out, grey again well before
  // the next strum crosses it (half a cycle later).
  const constructStrumGapSeconds = beatSeconds * 6;
  function constructMemberGlow(index: number, since: number) {
    let glow = 0;
    for (const strum of constructStrums) {
      const t = since - constructOnset(strum, index);
      glow = Math.max(glow, strum.strength * triggerFade(t, constructStrumGapSeconds));
    }
    return Math.min(1, glow);
  }

  function startConstructSweep() {
    const at = sweepClock() + 0.01;
    constructSweepAt = at;
    const voices = functionSwimVoices;
    if (!voices || !audioContext) return;
    // The whole cycle in one set of curves, ending just before the next.
    const duration = constructCycleSeconds - 0.05;
    const points = Math.ceil(duration / 0.005);
    const notes = voices.noteLevels.length;
    const breath = new Float32Array(points);
    const brightness = new Float32Array(points);
    const noteCurves = voices.noteLevels.map(() => new Float32Array(points));
    for (let index = 0; index < points; index += 1) {
      const since = (index / (points - 1)) * duration;
      let energy = 0;
      for (let member = 0; member < constructMemberCount; member += 1) {
        // Member m sings chord tone m (low to high), wrapping if needed.
        const note = member % notes;
        let level = 0;
        for (const strum of constructStrums) {
          level = Math.max(level,
            strum.strength * constructEnvelope(since - constructOnset(strum, member)));
        }
        noteCurves[note][index] = Math.max(noteCurves[note][index], level / 3);
        energy = Math.max(energy, level);
      }
      // A short fade at the end of the cycle so the next strum starts clean.
      const end = Math.min(1, (duration - since) / 0.08);
      breath[index] = Math.max(0, end);
      // Bright as the strings are struck, darkening as the chord rings.
      brightness[index] = 1_300 + 1_400 * energy;
    }
    setCurveSafely(voices.breath.gain, breath, at, duration);
    for (const mouth of voices.mouths) {
      setCurveSafely(mouth.frequency, brightness, at, duration);
    }
    setCurveSafely(voices.tubeLoop.frequency, brightness, at, duration);
    voices.noteLevels.forEach((levels, note) => {
      for (const level of levels) setCurveSafely(level.gain, noteCurves[note], at, duration);
    });
  }

  function setCurveSafely(
    parameter: AudioParam,
    curve: Float32Array,
    from: number,
    duration: number,
  ) {
    try {
      parameter.setValueCurveAtTime(curve, from, duration);
    } catch {
      // A window that overlaps an earlier one keeps the earlier curve.
    }
  }

  // The held hum and its tube follow the key, gliding with this time
  // constant.
  function retuneHeld(timeConstant: number) {
    const voices = functionSwimVoices;
    if (!voices || !audioContext) return;
    const now = audioContext.currentTime;
    const pitchRatio = pitchRatioFor("forms");
    for (const voice of voices.oscillators) {
      voice.frequency = keyed(voice.written, { drone: true }) * pitchRatio;
      voice.oscillator.frequency.cancelScheduledValues(now);
      voice.oscillator.frequency.setTargetAtTime(voice.frequency, now, timeConstant);
    }
    voices.root = keyed(functionBodyFrequency, { drone: true }) * pitchRatio;
    voices.tubeDelay.delayTime.cancelScheduledValues(now);
    voices.tubeDelay.delayTime.setTargetAtTime(1 / voices.root, now, timeConstant);
  }

  // Whether the figures or any code piece is on (or near) the screen. Only
  // then does the swim run every frame and write the highlights into the
  // page's state; otherwise it runs once per scroll frame, for the hum's
  // presence alone, and nothing on the page re-renders.
  let swimShown = false;
  let swimRunning = false;
  function scheduleFunctionSwim() {
    if (functionSwimFrame === undefined) {
      functionSwimFrame = perfFrame("figures+code/swim", updateFunctionSwim);
    }
  }
  function sameFades(current: number[], next: number[]) {
    return current.length === next.length
      && current.every((value, index) => Math.abs(value - next[index]!) < 0.002);
  }

  function updateFunctionSwim() {
    functionSwimFrame = undefined;
    if (swimShown && swimRunning) scheduleFunctionSwim();
    const proximity = functionProximity();
    const seconds = audioContext?.currentTime ?? performance.now() / 1_000;
    // The highlights' clock: the audio time being heard right now.
    if (swimShown) {
      highlightNow = audioContext
        ? audioContext.currentTime - (audioContext.outputLatency || audioContext.baseLatency || 0)
        : performance.now() / 1_000;
    }
    // The today's construct: one strum on beat 3 of each 12-beat cycle; each
    // member full as the strum crosses it, grey well before the next strum.
    if (playing && swimShown && !perfOff("code")) {
      const since = highlightNow - todayConstructAt;
      const step = constructMemberCount > 1 ? constructStrumSeconds / (constructMemberCount - 1) : 0;
      const constructFades = Array.from({ length: constructMemberCount }, (_, index) =>
        triggerFade(since - index * step, constructCycleSeconds));
      if (!sameFades(codeRhythm.constructGlow, constructFades)) codeRhythm.constructGlow = constructFades;
      // The today's enum: each case full on its off-beat, grey well before
      // the next case lights (8 ticks later).
      const enumFades = todayEnumLitAt.map((at) =>
        triggerFade(highlightNow - at, (8 * RANGE_RHYTHM_SUBDIVISION_MS) / 1_000));
      if (!sameFades(codeRhythm.enumFades, enumFades)) codeRhythm.enumFades = enumFades;
      // The calls' lit paths ease out smoothly between ticks, on this clock.
      const elapsed = Math.max(0, highlightNow - functionClockAt);
      const first = functionFrame(functionClock + elapsed);
      functionPathFade = first.example.value === functionView.example.value ? first.pathFade : 0;
      const today = functionFrame(functionClock + functionLoopLength(functionExamples[0]) / 2 + elapsed);
      if (codeRhythm.call) {
        codeRhythm.call.pathFade = today.example.value === codeRhythm.call.example.value ? today.pathFade : 0;
      }
    }
    // The construct's strum, from the same clock and envelopes as its voices.
    if (playing && swimShown) {
      const since = highlightNow - constructSweepAt;
      if (since >= 0 && since <= constructCycleSeconds) {
        constructGlow = constructGlow.map((_, index) => constructMemberGlow(index, since));
      } else if (constructGlow.some((value) => value > 0)) {
        constructGlow = Array(constructMemberCount).fill(0);
      }
    }
    const frameNow = performance.now();
    const elapsed = Math.min(0.1, (frameNow - functionLastFrame) / 1_000);
    functionLastFrame = frameNow;
    if (proximity > 0 && playing) {
      functionSwim = 0;
      void elapsed;
    }

    // Like the other figures, once passed the hum keeps going underneath.
    const passed = constructFigure
      && figureAudioStates.get(constructFigure)?.phase === "passed";
    const presence = Math.max(
      proximity,
      passed ? figureBackgroundLevel / figurePeakLevel : 0,
    );
    const audible = audioEnabled && presence > 0.005;
    if (!audible) {
      stopFunctionSwimVoices();
      return;
    }
    startFunctionSwimVoices();
    if (!functionSwimVoices || !audioContext) return;
    const now = audioContext.currentTime;
    // Only write a new gain target when the distance actually changed.
    if (Math.abs(presence - functionSwimProximity) > 0.004) {
      functionSwimProximity = presence;
      functionSwimVoices.output.gain.cancelScheduledValues(now);
      functionSwimVoices.output.gain.setTargetAtTime(
        functionSwimLevel * presence,
        now,
        0.08,
      );
    }
  }




  function playSquarePercussion(
    beat: number,
    volumeScale: number,
    pan: number,
    distant?: AudioNode,
  ) {
    if (!audioEnabled || !audioContext || volumeScale <= 0.01) return;
    const destination = distant ?? voiceOutput("properties");
    if (!destination) return;

    const now = audioContext.currentTime;
    blockBuffer ??= (() => {
      const length = Math.max(
        1,
        Math.round(audioContext.sampleRate * 0.032),
      );
      const buffer = audioContext.createBuffer(
        1,
        length,
        audioContext.sampleRate,
      );
      const samples = buffer.getChannelData(0);
      let seed = 0x2c9277b5;
      for (let index = 0; index < length; index += 1) {
        seed = (seed * 1664525 + 1013904223) >>> 0;
        const noise = seed / 2147483648 - 1;
        const progress = index / Math.max(1, length - 1);
        samples[index] = noise * Math.pow(1 - progress, 4.8);
      }
      return buffer;
    })();

    const strike = audioContext.createBufferSource();
    const bodyFilter = audioContext.createBiquadFilter();
    const knockFilter = audioContext.createBiquadFilter();
    const bodyGain = audioContext.createGain();
    const knockGain = audioContext.createGain();
    const stereo = audioContext.createStereoPanner();
    // Its two woods resonate on scale notes (E and F in A minor).
    const baseFrequency = keyed(beat % 2 ? 352 : 330) * pitchRatioFor("properties");

    strike.buffer = blockBuffer;
    bodyFilter.type = "bandpass";
    bodyFilter.frequency.setValueAtTime(baseFrequency, now);
    bodyFilter.Q.setValueAtTime(4.2, now);
    knockFilter.type = "bandpass";
    knockFilter.frequency.setValueAtTime(keyed((beat % 2 ? 352 : 330) * 2.35) * pitchRatioFor("properties"), now);
    knockFilter.Q.setValueAtTime(5.8, now);

    bodyGain.gain.setValueAtTime(0.0001, now);
    bodyGain.gain.linearRampToValueAtTime(0.46 * volumeScale, now + 0.0015);
    bodyGain.gain.exponentialRampToValueAtTime(0.0001, now + 0.062);
    knockGain.gain.setValueAtTime(0.0001, now);
    knockGain.gain.linearRampToValueAtTime(0.24 * volumeScale, now + 0.001);
    knockGain.gain.exponentialRampToValueAtTime(0.0001, now + 0.038);
    stereo.pan.setValueAtTime(Math.max(-1, Math.min(1, pan)), now);

    bodyGain.connect(stereo);
    knockGain.connect(stereo);
    stereo.connect(destination);
    strike.connect(bodyFilter).connect(bodyGain);
    strike.connect(knockFilter).connect(knockGain);
    strike.start(now);
    strike.stop(now + 0.065);
  }

  function pulsePentacle(hit: number) {
    const point = pentacleStroke[hit];
    squareBeat = point;
    if (propertiesLayerLevel() <= 0.001) return;
    const pan = ((pentaclePoints[point].x - 160) / 100) * 0.14;
    playSquarePercussion(hit, centeredRhythmVolume(squareFigure), pan);
  }

  function pulseSquare(beat: number) {
    squareBeat = beat;
    if (propertiesLayerLevel() <= 0.001) return;
    const pan = squareBeatPan[beat % squareBeatPan.length] ?? 0;
    playSquarePercussion(beat, centeredRhythmVolume(squareFigure), pan);
  }

  function pulseLine(side: "identity" | "value") {
    const panStart = identityValuePan[side];
    playTone(
      "identity",
      keyed(side === "identity" ? 82.4069 : 55, { drone: true }) * pitchRatioFor("identity"),
      "sine",
      0.03 * centeredRhythmVolume(identityFigure),
      2.1,
      panStart,
      side === "identity" ? identityValuePan.value : panStart,
      subdivisionMilliseconds * 6 / 1_000,
    );
  }

  function playStep() {
    if (!playing) return;

    const now = performance.now();
    if (nextStepAt < now - subdivisionMilliseconds) {
      nextStepAt = now;
    }

    step = (step + 1) % 12;
    rhythmTick += 1;
    // The scale walk (black hole section) moves on step boundaries; a key
    // change is handed over voice by voice on its rings (song-walk.ts).
    const stripBefore = walkPosition();
    walkTick(
      audioContext?.currentTime,
      audioContext ? () => audioContext!.currentTime - (audioContext!.outputLatency || audioContext!.baseLatency || 0) : undefined,
      subdivisionMilliseconds / 1_000,
    );
    playPinEchoes();
    playMusicBoxPins(stripBefore, walkPosition());
    const onsetAllowed = walkOnsetAllowed(Math.floor((rhythmTick - 1) / 4));
    soundManager?.publishRhythmBeat?.({
      step,
      tick: rhythmTick,
      audioTime: audioContext?.currentTime,
    });

    // Three accents divide the shared 12-step cycle into groups of four.
    if (step % 4 === 0 && onsetAllowed) pulseTriangle(step / 4);

    // Four accents divide the same cycle into groups of three.
    if (step % 3 === 0 && onsetAllowed) {
      if (members === "pentacle") {
        // Five against the triangle's three: one point every 3 ticks,
        // around the pentagon in order (once round every 15 ticks).
        const hit = Math.floor((rhythmTick - 1) / 3) % 5;
        pulsePentacle(hit);
      } else {
        pulseSquare(step / 3);
      }
    }

    // Identity and value alternate across the same shared cycle.
    if (step % 6 === 0) {
      pulseLine(step === 0 ? "identity" : "value");
      if (autoScrolling && rhythmTick >= nextAutoScrollTick) {
        advanceAutoScroll();
        nextAutoScrollTick = rhythmTick + 24;
      }
    }

    // The clamp walkthrough moves on the same ticks; tick 1 is the first
    // accent, so every change lands on a triangle beat.
    functionClock = (rhythmTick - 1) * subdivisionMilliseconds / 1_000;
    functionClockAt = sweepClock();
    const previousView = functionView;
    functionView = functionFrame(functionClock);
    playFunctionMicrobeats(previousView, functionView);
    if (functionView.landed && !previousView.landed && functionView.result !== undefined) {
      functionShownResult = functionView.result;
    }

    // The construct: one member per triangle beat, then rest. It hums once
    // per cycle, on the downbeat where its first member lights.
    if ((rhythmTick - 1) % 48 === 0) startConstructSweep();
    stepTodayTracks(rhythmTick);

    // Enum makes one split at the midpoint of each two-loop phrase.
    if (rhythmTick % 24 === 13 && onsetAllowed) {
      pulseEnumSplit();
    }

    nextStepAt += subdivisionMilliseconds;
    loopTimer = window.setTimeout(
      playStep,
      Math.max(0, nextStepAt - now),
    );
  }

  function startRhythm() {
    playing = true;
    step = -1;
    rhythmTick = 0;
    trianglePanPhase = -Math.PI / 2;
    rhythmClockStartedAt = performance.now();
    nextStepAt = rhythmClockStartedAt;
    startShaderAnimation();
    playStep();
  }

  function stopRhythm() {
    playing = false;
    if (typeof window !== "undefined") {
      window.clearTimeout(loopTimer);
    }
    loopTimer = undefined;
    step = -1;
    triangleBeat = -1;
    squareBeat = -1;
    enumPulse = -1;
    enumCaseBeat = -1;
    clearEnumVisuals();
    constructGlow = Array(constructMemberCount).fill(0);
    stopShaderAnimation();
  }

  const figureChannels = () => [
    [identityFigure, "identity"],
    [triangleFigure, "forms"],
    [enumFigure, "enums"],
    [squareFigure, "properties"],
  ] as const;

  function setTransportLayerLevel(
    channel: IntroMixChannel,
    level: number,
    timeConstant = 0.2,
  ) {
    transportLayerLevels.set(channel, level);
    if (!audioContext) return;
    const now = audioContext.currentTime;
    for (const bus of channel === "forms" ? ["forms", "triangle"] as const : [channel]) {
      const gain = voiceBuses.get(bus);
      if (!gain) continue;
      gain.gain.cancelScheduledValues(now);
      gain.gain.setTargetAtTime(busLevel(bus), now, timeConstant);
    }
  }

  function stopTransport() {
    transportRestoreGeneration += 1;
    transportState = "stopped";
    audioEnabled = false;
    window.clearTimeout(dwellTimer);
    dwellTimer = undefined;
    dwellTarget = undefined;
    soundManager?.setEnabled(false);
    setScoreGain(0.0001, 0.08);
    stopRhythm();
  }

  async function startTransport() {
    if (transportState !== "stopped") return;
    transportState = "starting";
    const generation = ++transportRestoreGeneration;
    if (!(await ensureAudioRoute()) || !audioContext || !soundManager) {
      if (generation === transportRestoreGeneration) transportState = "stopped";
      return;
    }
    if (generation !== transportRestoreGeneration || transportState === "stopped") return;

    trackFigureAudioStates();
    const encountered = figureChannels().filter(([figure]) =>
      figure && figureAudioStates.get(figure)?.phase !== "before"
    );
    for (const [, channel] of figureChannels()) {
      setTransportLayerLevel(channel, encountered.some(([, active]) => active === channel) ? 0 : 1);
    }

    audioEnabled = true;
    soundManager.setEnabled(true);
    setEnvironmentScoreTreatment(0.12);
    startRhythm();

    for (const [, channel] of encountered) {
      await new Promise<void>((resolve) => window.setTimeout(resolve, 190));
      if (generation !== transportRestoreGeneration || !audioEnabled) return;
      setTransportLayerLevel(channel, 1, 0.24);
    }
    if (generation !== transportRestoreGeneration || !audioEnabled) return;
    transportState = "running";
  }

  async function ensureAudioRoute() {
    const context = await soundManager?.resume();
    if (!context || !soundManager) return false;
    audioContext = context;
    audioRoute ??= soundManager.register("range-rhythm", 1.2);
    if (!audioRoute) return false;
    masterOutput();
    return true;
  }

  function toggleTransport() {
    if (transportState === "stopped") void startTransport();
    else stopTransport();
  }

  function stopAutoScroll() {
    autoScrolling = false;
    nextAutoScrollTick = 0;
    autoScrollAnchor = undefined;
    autoScrollAnchorPasses = 0;
    if (autoScrollFrame !== undefined) {
      window.cancelAnimationFrame(autoScrollFrame);
      autoScrollFrame = undefined;
    }
  }

  function autoScrollTargets() {
    if (!rhythmElement) return [];
    const rhythmSelectors = [
      ".lineFigure",
      ".triangleFigure",
      ".enumFigure",
      ".constructFigure",
      ".functionFigure",
      ".squareFigure",
    ].join(",");
    const targets: Element[] = [
      ...rhythmElement.querySelectorAll<HTMLElement>(rhythmSelectors),
    ];
    const macroCloud = document.querySelector<HTMLElement>(
      '[data-range-layout="macro-cloud"]',
    );
    if (macroCloud) targets.push(macroCloud);
    const environment = macroCloud?.querySelector<SVGGraphicsElement>(
      '[data-environment]',
    );
    if (environment) targets.push(environment);
    const maximumScroll = Math.max(0, document.documentElement.scrollHeight - window.innerHeight);
    return targets
      .map((element) => {
        const bounds = element.getBoundingClientRect();
        const macroGraphic = element === macroCloud
          ? macroCloud.querySelector<SVGGraphicsElement>(".macroCloudGraphic")
          : undefined;
        const macroBounds = macroGraphic?.getBoundingClientRect();
        const target = macroBounds
          ? window.scrollY + macroBounds.top + macroBounds.height * (237 / 1_180) - window.innerHeight * 0.5
          : window.scrollY + bounds.top + bounds.height * 0.5 - window.innerHeight * 0.5;
        return {
          element,
          position: Math.min(maximumScroll, Math.max(0, target)),
        };
      })
      .filter(({ position }, index, targets) => (
        index === 0 || Math.abs(position - targets[index - 1].position) > 24
      ));
  }

  function autoScrollPassesFor(element: Element) {
    const macroCloud = document.querySelector('[data-range-layout="macro-cloud"]');
    if (
      element === triangleFigure
      || element === enumFigure
      || element === functionFigure
      || element === constructFigure
      || element === squareFigure
      || element === macroCloud
    ) return 2;
    return 1;
  }

  function animateAutoScroll(target: number) {
    if (autoScrollFrame !== undefined) window.cancelAnimationFrame(autoScrollFrame);
    const start = window.scrollY;
    const distance = target - start;
    const startedAt = performance.now();
    // Travel continuously for two complete Identity -> Value phrases.
    const duration = subdivisionMilliseconds * 24;

    const render = (timestamp: number) => {
      if (!autoScrolling) return;
      const progress = Math.min(1, (timestamp - startedAt) / duration);
      // Keep a small non-zero velocity at each centered figure, then accelerate
      // through the open distance before easing into the next sound anchor.
      const eased = progress - 0.82 * Math.sin(progress * Math.PI * 2) / (Math.PI * 2);
      window.scrollTo(0, start + distance * eased);
      if (progress < 1) {
        autoScrollFrame = perfFrame("autoscroll/frame", render);
      } else {
        autoScrollFrame = undefined;
        window.scrollTo(0, target);
      }
    };
    autoScrollFrame = perfFrame("autoscroll/frame", render);
  }

  function advanceAutoScroll() {
    const maximumScroll = Math.max(0, document.documentElement.scrollHeight - window.innerHeight);
    if (window.scrollY >= maximumScroll - 1) {
      stopAutoScroll();
      return;
    }
    const targets = autoScrollTargets();
    const centeredTarget = targets.find(({ element }) => element === autoScrollAnchor);
    const centeredPasses = autoScrollAnchor
      ? autoScrollPassesFor(autoScrollAnchor)
      : 1;
    if (centeredTarget && autoScrollAnchorPasses < centeredPasses) {
      autoScrollAnchorPasses += 1;
      const centeredDrift = autoScrollAnchorPasses % 2 === 0 ? 10 : -10;
      animateAutoScroll(centeredTarget.position + centeredDrift);
      return;
    }

    const nextTarget = targets.find(({ position }) => position > window.scrollY + 40);
    if (nextTarget === undefined) {
      stopAutoScroll();
      return;
    }
    autoScrollAnchor = nextTarget.element;
    autoScrollAnchorPasses = 1;
    animateAutoScroll(nextTarget.position);
  }

  function toggleAutoScroll() {
    if (autoScrolling) {
      stopAutoScroll();
      return;
    }
    autoScrolling = true;
    nextAutoScrollTick = rhythmTick + 24;
    advanceAutoScroll();
  }

  onMount(() => {
    trackFigureAudioStates();
    window.addEventListener("pointermove", trackNodeDwell, { passive: true });
    const stopTrackingLayout = layoutTracker?.observe(
      '[data-range-layout="range-rhythm"]',
      trackFigureAudioStates,
    );
    return () => {
      window.removeEventListener("pointermove", trackNodeDwell);
      window.clearTimeout(dwellTimer);
      stopTrackingLayout?.();
    };
  });

  onMount(() => soundManager?.subscribeLayerPresence?.(
    "environment",
    (presence) => {
      environmentLayerPresence = presence;
      if (audioEnabled) {
        setEnvironmentScoreTreatment(0.9);
        updateIdentityLayer(1.15);
        updatePropertiesLayer(0.9);
      }
    },
  ));

  onMount(() => soundManager?.subscribeLayerPresence?.(
    "collapse",
    (presence) => {
      collapseLayerPresence = presence;
      updateBusLevels(0.5);
    },
  ));

  onMount(() => soundManager?.subscribeLayerPresence?.(
    "thing",
    (presence) => {
      thingLayerPresence = presence;
      updateBusLevels(0.5);
    },
  ));

  onMount(() => soundManager?.subscribeLayerPresence?.(
    "cosmos",
    (presence) => {
      cosmosLayerPresence = presence;
      updateBusLevels(0.6);
    },
  ));

  onMount(() => soundManager?.subscribeLayerPresence?.(
    "hole",
    (presence) => {
      holeLayerPresence = presence;
      updateBusLevels(0.4);
    },
  ));

  onMount(() => soundManager?.subscribeLayerPresence?.(
    "macros",
    (presence) => {
      const wasPresent = macroLayerPresence;
      macroLayerPresence = presence;
      updateIdentityLayer(presence > wasPresent ? 0.018 : 0.24);
    },
  ));

  onMount(() => {
    if (
      !shaderCanvas ||
      !rhythmElement ||
      !identityTrack ||
      !triangleStage
    ) {
      return;
    }

    const context = shaderCanvas.getContext("webgl", {
      alpha: true,
      antialias: false,
      premultipliedAlpha: true,
      powerPreference: "high-performance",
    });
    if (!context) return;

    const vertexShader = createShader(context, context.VERTEX_SHADER, vertexSource);
    const fragmentShader = createShader(
      context,
      context.FRAGMENT_SHADER,
      fragmentSource,
    );
    if (!vertexShader || !fragmentShader) return;

    const program = context.createProgram();
    if (!program) return;
    context.attachShader(program, vertexShader);
    context.attachShader(program, fragmentShader);
    context.linkProgram(program);
    if (!context.getProgramParameter(program, context.LINK_STATUS)) return;

    const positionBuffer = context.createBuffer();
    context.bindBuffer(context.ARRAY_BUFFER, positionBuffer);
    context.bufferData(
      context.ARRAY_BUFFER,
      new Float32Array([-1, -1, 1, -1, -1, 1, -1, 1, 1, -1, 1, 1]),
      context.STATIC_DRAW,
    );

    const positionLocation = context.getAttribLocation(program, "a_position");
    const resolutionLocation = context.getUniformLocation(program, "u_resolution");
    const originLocation = context.getUniformLocation(program, "u_origin");
    const timeLocation = context.getUniformLocation(program, "u_time");
    const shapeLocation = context.getUniformLocation(program, "u_shape");
    const accentLocation = context.getUniformLocation(program, "u_accent");
    const reducedMotion = window.matchMedia("(prefers-reduced-motion: reduce)");
    let frame = 0;
    let startedAt = rhythmClockStartedAt;

    const readAccent = () => {
      const colorElement = document.createElement("span");
      colorElement.style.color = "var(--range)";
      colorElement.style.display = "none";
      rhythmElement.append(colorElement);
      const resolvedColor = getComputedStyle(colorElement).color;
      colorElement.remove();

      const colorProbe = document.createElement("canvas");
      colorProbe.width = 1;
      colorProbe.height = 1;
      const colorContext = colorProbe.getContext("2d", { willReadFrequently: true });
      if (!colorContext) return [0.05, 0.55, 1] as const;
      colorContext.fillStyle = resolvedColor;
      colorContext.fillRect(0, 0, 1, 1);
      const [red, green, blue] = colorContext.getImageData(0, 0, 1, 1).data;
      return [red / 255, green / 255, blue / 255] as const;
    };
    const accent = readAccent();

    const resize = () => {
      const density = Math.min(window.devicePixelRatio || 1, 1.25);
      const width = Math.max(1, Math.round(rhythmElement.clientWidth * density));
      const height = Math.max(1, Math.round(rhythmElement.clientHeight * density));
      if (shaderCanvas.width !== width || shaderCanvas.height !== height) {
        shaderCanvas.width = width;
        shaderCanvas.height = height;
      }
      return density;
    };

    const drawTarget = (
      target: HTMLElement,
      shape: number,
      time: number,
      density: number,
    ) => {
      const rootRect = layoutTracker?.query('[data-range-layout="range-rhythm"]')?.rect
        ?? rhythmElement.getBoundingClientRect();
      const targetRect = layoutTracker?.locate(target).rect
        ?? target.getBoundingClientRect();
      const x = Math.round((targetRect.left - rootRect.left) * density);
      const y = Math.round(
        (rootRect.bottom - targetRect.bottom) * density,
      );
      const width = Math.max(1, Math.round(targetRect.width * density));
      const height = Math.max(1, Math.round(targetRect.height * density));

      context.viewport(x, y, width, height);
      context.scissor(x, y, width, height);
      context.uniform2f(resolutionLocation, width, height);
      context.uniform2f(originLocation, x, y);
      context.uniform1f(timeLocation, time);
      context.uniform1f(shapeLocation, shape);
      context.drawArrays(context.TRIANGLES, 0, 6);
    };

    const render = (now: number) => {
      if (
        !shaderCanvas ||
        !rhythmElement ||
        !identityTrack ||
        !triangleStage ||
        !squareStage
      ) {
        frame = 0;
        return;
      }

      const density = resize();
      const time = (now - startedAt) / 1000;

      context.useProgram(program);
      context.bindBuffer(context.ARRAY_BUFFER, positionBuffer);
      context.enableVertexAttribArray(positionLocation);
      context.vertexAttribPointer(positionLocation, 2, context.FLOAT, false, 0, 0);
      context.uniform3f(accentLocation, accent[0], accent[1], accent[2]);
      context.enable(context.SCISSOR_TEST);
      context.scissor(0, 0, shaderCanvas.width, shaderCanvas.height);
      context.clearColor(0, 0, 0, 0);
      context.clear(context.COLOR_BUFFER_BIT);

      drawTarget(identityTrack, 0, time, density);
      drawTarget(triangleStage, 1, time, density);
      drawTarget(squareStage, members === "pentacle" ? 3 : 2, time, density);
      shaderCanvas.dataset.rendered = "true";
      shaderCanvas.dataset.sharedPaths = "3";

      // It keeps animating only while the figures are on (or near) the screen.
      if (playing && !reducedMotion.matches && shaderShown) {
        frame = perfFrame("figures/shader", render);
      } else {
        frame = 0;
      }
    };

    let shaderShown = false;
    const redraw = () => {
      if (!shaderShown) return;
      if (frame) window.cancelAnimationFrame(frame);
      frame = perfFrame("figures/shader", render);
    };

    startShaderAnimation = () => {
      startedAt = rhythmClockStartedAt;
      redraw();
    };
    stopShaderAnimation = redraw;

    const observer = new ResizeObserver(redraw);
    observer.observe(rhythmElement);
    const shownObserver = new IntersectionObserver(
      ([entry]) => {
        const shown = entry?.isIntersecting ?? false;
        // The labels' CSS animation pauses off screen too.
        rhythmElement.dataset.figuresShown = String(shown);
        if (shown !== shaderShown) {
          shaderShown = shown;
          if (shown) redraw();
        }
      },
      { rootMargin: "0px" },
    );
    shownObserver.observe(rhythmElement);
    reducedMotion.addEventListener("change", redraw);
    redraw();

    return () => {
      if (frame) window.cancelAnimationFrame(frame);
      shownObserver.disconnect();
      startShaderAnimation = () => {};
      stopShaderAnimation = () => {};
      observer.disconnect();
      reducedMotion.removeEventListener("change", redraw);
      context.deleteBuffer(positionBuffer);
      context.deleteProgram(program);
      context.deleteShader(vertexShader);
      context.deleteShader(fragmentShader);
    };
  });

  onMount(() => {
    // The floating sound button is gone: #graph is the song's switch.
    if (dev) {
      rhythmElement
        .closest("range-essay-page")
        ?.querySelector<HTMLElement>("[data-range-hero-overlay]")
        ?.append(rhythmAudioControl);
    }
    stopTransport();
    startRhythm();
    const reducedMotion = window.matchMedia("(prefers-reduced-motion: reduce)").matches;
    swimRunning = !reducedMotion;
    const shownOf = new Map<Element, boolean>();
    const swimObserver = new IntersectionObserver(
      (entries) => {
        for (const entry of entries) shownOf.set(entry.target, entry.isIntersecting);
        swimShown = [...shownOf.values()].some(Boolean);
        if (swimRunning) scheduleFunctionSwim();
      },
      { rootMargin: "0px" },
    );
    swimObserver.observe(rhythmElement);
    // The today's pieces live further down the page; they are in the page by
    // the next task.
    const observePieces = setTimeout(() => {
      for (const piece of document.querySelectorAll(".codePiece")) {
        if (!rhythmElement.contains(piece)) swimObserver.observe(piece);
      }
    }, 0);
    const onSwimScroll = () => {
      if (swimRunning) scheduleFunctionSwim();
    };
    window.addEventListener("scroll", onSwimScroll, { passive: true });
    if (swimRunning) scheduleFunctionSwim();
    // A new key: new notes take it as they are struck; the held hum and its
    // tube glide to it within about half a second.
    const unsubscribeKey = onSongKeyChange(() => retuneHeld(0.04));
    const unsubscribeSound = soundManager?.subscribe((enabled) => {
      // The song is switched by #graph at the top of the page: follow it.
      if (enabled && transportState === "stopped") void startTransport();
      if (!enabled && transportState !== "stopped") stopTransport();
    });
    return () => {
      unsubscribeSound?.();
      unsubscribeKey();
      if (functionSwimFrame !== undefined) cancelAnimationFrame(functionSwimFrame);
      clearTimeout(observePieces);
      swimObserver.disconnect();
      window.removeEventListener("scroll", onSwimScroll);
      stopFunctionSwimVoices();
      stopRhythm();
    };
  });

  onDestroy(() => {
    stopAutoScroll();
    soundManager?.setEnabled(false);
    clearEnumVisuals();
    for (const oscillator of activeOscillators) {
      try {
        oscillator.stop();
      } catch {
        // The oscillator may already have completed.
      }
    }
    activeOscillators.clear();
    for (const bus of voiceBuses.values()) bus.disconnect();
    voiceBuses.clear();
    scoreGain?.disconnect();
    scoreEnvironmentFilter?.disconnect();
    masterGain?.disconnect();
    masterDryGain?.disconnect();
    masterReverbCenter?.disconnect();
    masterReverb?.disconnect();
    masterReverbWet?.disconnect();
    enumReverbSend?.disconnect();
    masterLimiter?.disconnect();
    audioRoute?.dispose();
    audioRoute = undefined;
  });
</script>

<div
  bind:this={rhythmElement}
  data-perf-section="figures"
  class="rhythm"
  data-range-layout="range-rhythm"
  class:playing
  data-playing={playing}
  data-step={step}
  data-triangle-beat={triangleBeat}
  data-square-beat={squareBeat}
>
  <canvas
    class="pathRhythmShader"
    aria-hidden="true"
    data-shader="path-rhythm"
    data-perf="figures"
    bind:this={shaderCanvas}
  ></canvas>

  <div class="rhythmAudioControl" bind:this={rhythmAudioControl}>
    {#if dev}
      <button
        type="button"
        class="autoScrollButton"
        class:autoScrollRunning={autoScrolling}
        aria-label={autoScrolling ? "Stop automatic scrolling" : "Start automatic scrolling"}
        aria-pressed={autoScrolling}
        onclick={toggleAutoScroll}
      >
        {autoScrolling ? "Stop auto" : "Auto-scroll"}
      </button>
      <!-- Dev only: the old floating transport. On the page, #graph is the switch. -->
      <button
      type="button"
      class="transportButton"
      class:transportRunning={transportState !== "stopped"}
      aria-label={transportState === "stopped" ? "Start article sound and motion" : "Stop article sound and motion"}
      aria-pressed={transportState !== "stopped"}
      onclick={toggleTransport}
      title={transportState === "stopped" ? "Start" : "Stop"}
    >
      <span class="transportGlyph" aria-hidden="true"></span>
    </button>
    {/if}
  </div>

  {@render identityIntro()}

  <Point>
    <figure class="lineFigure" bind:this={identityFigure}>
      <div
        class="identityRelation"
        aria-label="Identity to Value"
      >
        <div class="identityExpression">
          <span>Identity</span><span aria-hidden="true">:</span><span>Value</span>
        </div>
      </div>
      <div
        class="identityValueTrack"
        aria-hidden="true"
        bind:this={identityTrack}
      ></div>
    </figure>
  </Point>

  {@render identityDetail()}

  {@render functionIntro()}

  <Point>
    <figure
      class="shapeFigure triangleFigure"
      aria-label="Construct, enum, and function"
      bind:this={triangleFigure}
    >
      <div class="figureHeader">
        <span>3 concrete substrate forms</span>
      </div>

      <div class="shapeStage" bind:this={triangleStage}>
        <svg viewBox="0 0 320 255" aria-hidden="true">
          <text
            class="shapeLabel triangleLabel triangleLabel0"
            x="160"
            y="17"
            text-anchor="middle"
          >Construct</text>
          <text
            class="shapeLabel triangleLabel triangleLabel1"
            x="292"
            y="247"
            text-anchor="end"
          >Enum</text>
          <text
            class="shapeLabel triangleLabel triangleLabel2"
            x="28"
            y="247"
          >Function</text>
        </svg>
      </div>
    </figure>
  </Point>





  {@render bindingIntro()}

  {@render bindingCode?.()}

  {@render bindingDetail()}

  <Point>
    <figure
      class="shapeFigure squareFigure"
      aria-label={members === "pentacle"
        ? "Let, state, binding, derived, and case rhythm"
        : "Let, state, binding, and derived rhythm"}
      bind:this={squareFigure}
    >
      <div class="shapeStage squareStage" bind:this={squareStage}>
        {#if members === "pentacle"}
          <svg viewBox="0 0 320 260" aria-hidden="true">
            {#each pentaclePoints as point, index}
              <text
                class="shapeLabel squareLabel"
                class:activeSquareLabel={squareBeat === index}
                x={point.x + (point.x > 170 ? 14 : point.x < 150 ? -14 : 0)}
                y={point.y + (point.y < 60 ? -12 : point.y > 200 ? 30 : 5)}
                text-anchor={point.x > 170 ? "start" : point.x < 150 ? "end" : "middle"}
              >{point.label}</text>
            {/each}
          </svg>
        {:else}
        <svg viewBox="0 0 320 260" aria-hidden="true">
            <text
              class="shapeLabel squareLabel"
              class:activeSquareLabel={squareBeat === 0}
              x="42"
              y="18"
            >Let</text>
            <text
              class="shapeLabel squareLabel"
              class:activeSquareLabel={squareBeat === 1}
              x="278"
              y="18"
              text-anchor="end"
            >State</text>
            <text
              class="shapeLabel squareLabel"
              class:activeSquareLabel={squareBeat === 2}
              x="278"
              y="254"
              text-anchor="end"
            >Binding</text>
            <text
              class="shapeLabel squareLabel"
              class:activeSquareLabel={squareBeat === 3}
              x="42"
              y="254"
            >Derived</text>
        </svg>
        {/if}
      </div>
    </figure>
  </Point>

  <Point>
    <figure
      class="enumFigure"
      aria-label="A Direction enum with four alternative cases"
      bind:this={enumFigure}
    >
      <div class="enumStage">
        <CodePiece lines={enumCodeLines} label="enum Direction" />
      </div>
    </figure>
  </Point>

  <Point>
    <figure
      class="constructFigure"
      aria-label="The Color construct, its members strummed in turn"
      bind:this={constructFigure}
    >
      <div class="constructStage">
        <CodePiece lines={constructCodeLines} label="construct Color, from Language/Core/Color.range" />
      </div>
    </figure>
  </Point>

  {@render functionCode?.()}

  <Point>
    <figure
      class="functionFigure"
      aria-label="clamp running on an example call, one line at a time"
      bind:this={functionFigure}
    >
      <div class="functionStage">
        <CodePiece
          lines={functionCodeLines}
          eyebrow={functionCallTokens}
          breath={functionSwim}
          label="clamp, in the parenthesised function spelling Range used before 29 November 2026"
        />
      </div>
    </figure>
  </Point>


</div>

<style>
  /* A column of points (see Point.svelte): each sits one default gap below
     the one before; the figures themselves add no vertical space. */
  .rhythm {
    position: relative;
    display: flex;
    flex-direction: column;
  }

  .rhythm > :global(:not(.pathRhythmShader)) {
    position: relative;
    z-index: 1;
  }

  .pathRhythmShader {
    position: absolute;
    z-index: 2;
    inset: 0;
    display: block;
    width: 100%;
    height: 100%;
    pointer-events: none;
  }

  .shapeFigure {
    margin: 0;
  }

  .enumFigure {
    position: relative;
    z-index: 3;
    display: grid;
    width: 100vw;
    min-height: min(80svh, 720px);
    margin: 0 calc(50% - 50vw);
    padding: 0 clamp(28px, 10vw, 176px);
    /* Each code piece is centred as a block; its lines stay left-aligned. */
    place-items: center;
  }

  .enumStage {
    width: fit-content;
    max-width: 100%;
  }

  .functionFigure {
    position: relative;
    z-index: 3;
    display: grid;
    width: 100vw;
    min-height: min(80svh, 720px);
    margin: 0 calc(50% - 50vw);
    padding: 0 clamp(28px, 10vw, 176px);
    /* Each code piece is centred as a block; its lines stay left-aligned. */
    place-items: center;
  }

  .constructFigure {
    position: relative;
    z-index: 3;
    display: grid;
    width: 100vw;
    min-height: min(80svh, 720px);
    margin: 0 calc(50% - 50vw);
    padding: 0 clamp(28px, 10vw, 176px);
    /* Each code piece is centred as a block; its lines stay left-aligned. */
    place-items: center;
  }

  .constructStage {
    position: relative;
    width: fit-content;
    max-width: 100%;
  }


  .functionStage {
    width: fit-content;
    max-width: 100%;
  }

  .figureHeader {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 16px;
    min-height: 32px;
    color: color-mix(in oklch, var(--ink), transparent 38%);
    font-family: var(--font-geist-mono), monospace;
    font-size: 10px;
    letter-spacing: 0.08em;
    text-transform: uppercase;
  }

  .rhythm > .rhythmAudioControl {
    display: none;
  }

  .rhythmAudioControl {
    display: flex;
    align-items: center;
    gap: 8px;
    pointer-events: none;
  }

  .autoScrollButton {
    min-height: 36px;
    padding: 0 14px;
    border: 1px solid color-mix(in oklch, var(--ink), transparent 78%);
    border-radius: 999px;
    background: color-mix(in oklch, var(--paper), transparent 6%);
    color: color-mix(in oklch, var(--ink), transparent 18%);
    font-family: var(--font-geist-mono), monospace;
    font-size: 11px;
    letter-spacing: 0.035em;
    cursor: pointer;
    pointer-events: auto;
  }

  .autoScrollButton:hover,
  .autoScrollButton:focus-visible,
  .autoScrollButton.autoScrollRunning {
    border-color: color-mix(in oklch, var(--range), transparent 48%);
    color: var(--range);
    outline: none;
  }

  .transportButton {
    position: relative;
    overflow: hidden;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    width: 36px;
    min-width: 36px;
    max-width: 36px;
    flex: 0 0 36px;
    min-height: 36px;
    padding: 0;
    border: 1px solid color-mix(in oklch, var(--range), transparent 70%);
    border-radius: 999px;
    background: var(--range);
    color: white;
    font-family: var(--font-geist-mono), monospace;
    font-size: 11px;
    letter-spacing: 0.045em;
    cursor: pointer;
    pointer-events: auto;
    box-shadow: none;
    transition:
      color 420ms cubic-bezier(0.22, 0.61, 0.36, 1),
      border-color 420ms cubic-bezier(0.22, 0.61, 0.36, 1),
      box-shadow 420ms cubic-bezier(0.22, 0.61, 0.36, 1);
  }

  .transportButton::before {
    position: absolute;
    inset: 0;
    border-radius: inherit;
    background: color-mix(in oklch, white, transparent 4%);
    content: "";
    transform: scaleX(0);
    transform-origin: left center;
    transition: transform 520ms cubic-bezier(0.16, 1, 0.3, 1);
  }

  .transportButton > span {
    position: relative;
    z-index: 1;
  }

  .transportButton:hover {
    box-shadow: none;
  }

  .transportButton:focus-visible,
  .transportButton.transportRunning {
    border-color: color-mix(in oklch, var(--range), transparent 62%);
    outline: none;
  }

  .transportButton.transportRunning {
    color: color-mix(in oklch, var(--ink), transparent 12%);
  }

  .transportButton.transportRunning::before {
    transform: scaleX(1);
  }

  .transportButton:focus-visible {
    box-shadow: none;
  }

  .transportGlyph {
    width: 7px;
    height: 7px;
    border-radius: 50%;
    background: white;
    box-shadow: none;
    transition:
      background 420ms cubic-bezier(0.22, 0.61, 0.36, 1),
      border-radius 420ms cubic-bezier(0.22, 0.61, 0.36, 1),
      box-shadow 420ms cubic-bezier(0.22, 0.61, 0.36, 1);
  }

  .transportButton.transportRunning .transportGlyph {
    border-radius: 1px;
    background: var(--range);
    box-shadow: none;
  }

  .shapeStage {
    width: min(100%, 420px);
    margin: 22px auto 0;
  }

  svg {
    display: block;
    width: 100%;
    overflow: visible;
  }

  svg .shapeLabel {
    fill: color-mix(in oklch, var(--ink), transparent 48%);
    font-family: var(--font-geist-mono), monospace;
    font-size: 10px;
    letter-spacing: 0.06em;
    text-transform: uppercase;
  }

  .rhythm.playing .shapeLabel {
    animation: corner-label-bloom 1.8s linear infinite;
  }

  :global([data-figures-shown="false"]) .shapeLabel {
    animation-play-state: paused !important;
  }

  .rhythm.playing .triangleLabel1 {
    animation-delay: 0.6s;
  }

  .rhythm.playing .triangleLabel2 {
    animation-delay: 1.2s;
  }

  .squareLabel {
    transition: fill 180ms linear;
  }

  .squareLabel.activeSquareLabel {
    fill: var(--range);
  }

  .lineFigure {
    position: relative;
    display: grid;
    gap: 56px;
    margin: 0;
    padding: 0 20px;
  }

  .identityRelation {
    position: relative;
  }

  .identityExpression {
    position: relative;
    z-index: 1;
    display: flex;
    justify-content: center;
    gap: 0.34em;
    color: var(--range);
    font-family: var(--font-geist-mono), monospace;
    font-size: clamp(18px, 2.4vw, 24px);
    font-weight: 520;
    letter-spacing: -0.035em;
    line-height: 1;
  }

  .identityValueTrack {
    position: relative;
    width: calc(100% - 10px);
    height: 4px;
    margin: 0 5px;
  }

  @keyframes corner-label-bloom {
    0%,
    9% {
      fill: var(--range);
    }

    14%,
    100% {
      fill: color-mix(in oklch, var(--ink), transparent 48%);
    }
  }

  @media (max-width: 520px) {
    .shapeFigure {
      margin-right: -4px;
      margin-left: -4px;
    }

    .figureHeader {
      align-items: flex-start;
    }

    .enumFigure {
      padding: 0 22px;
    }
  }

</style>
