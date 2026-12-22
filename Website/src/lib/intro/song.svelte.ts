// The introduction's song: its Web Audio buses, the 150 ms tick clock that
// plays every figure's part, and the one canvas that draws the line, the
// triangle and the square over their figures. Introduction makes one (it
// must be made while Introduction is being made: it reads the page's sound
// manager and layout tracker from there) and gives it to its figures, which
// draw from what it says is playing. The figures and the canvas are found
// in Introduction's places (see places.ts), where each put itself.
import { cornerLight } from "./corner-light";
import { spaceCircle } from "$lib/space-ball";
import { frame as perfFrame, perfOff } from "$lib/local-perf";
import { pageScroll } from "sveltely";
import { createSpacePan } from "$lib/audio/space-pan";
import { keyed, onSongKeyChange, rootRatio } from "$lib/audio/song-key";
import { walkOnsetAllowed, walkTick } from "$lib/audio/song-walk";
import { getContext, onDestroy, onMount } from "svelte";
import { choirPitch, choirWave, playMandelbrot } from "$lib/audio/mandelbrot";
import type { CodeToken } from "$lib/components/CodePiece.svelte";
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
import type { PlaceName, Places } from "./places";

// The members figure: a pentagon with five kinds of member (let, state,
// binding, derived, case), or the earlier square of four.
export type MemberShape = "pentacle" | "square";

export type Song = ReturnType<typeof createSong>;

// The pentagon's five points (viewBox 320 by 260), clockwise from the top.
export const pentaclePoints = [
  { label: "Let", x: 160, y: 30 },
  { label: "State", x: 259.86, y: 102.55 },
  { label: "Binding", x: 221.72, y: 219.95 },
  { label: "Derived", x: 98.28, y: 219.95 },
  { label: "Case", x: 60.14, y: 102.55 },
] as const;

export function createSong({ places, members }: { places: Places; members: MemberShape }) {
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


  const subdivisionMilliseconds = RANGE_RHYTHM_SUBDIVISION_MS;
  const identityValuePan = {
    identity: -0.46,
    value: 0.46,
  } as const;
  const trianglePanDepth = 0.68;
  const trianglePanStep = Math.PI / 12;
  const squareBeatPan = [-0.12, 0.12, 0.12, -0.12] as const;
  // The order the pentagon's edges are travelled in: around the outside.
  const pentacleStroke = [0, 1, 2, 3, 4] as const;
  const enumCases = ["north", "east", "south", "west"] as const;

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

  // Function starts on its own entrance, then repeats every two bell periods.
  const enumTicks = 24;
  const enumSplitSeconds = enumTicks * subdivisionMilliseconds / 1_000;
  const callTicks = 2 * enumTicks;
  const triangleEdgeTicks = 4;
  const stepTicks = triangleEdgeTicks / 2;
  const callSeconds = callTicks * subdivisionMilliseconds / 1_000;
  const beatSeconds = triangleEdgeTicks * subdivisionMilliseconds / 1_000;
  const functionTiming = {
    parameterGap: beatSeconds,
    travelStart: 0,
    travelSeconds: beatSeconds,
    stepsStart: 0,
    // One level up: each step of the call takes half a beat (2 ticks).
    stepSeconds: beatSeconds / 2,
    returnSeconds: beatSeconds,
    fadeSeconds: beatSeconds,
  };

  function functionFrame(example: FunctionExample, ticks: number) {
    const time = ticks * subdivisionMilliseconds / 1_000;
    const run = runClamp(example);
    const t = functionTiming;
    const clamp01 = (x: number) => Math.max(0, Math.min(1, x));
    const ease = (x: number) => 1 - Math.pow(1 - clamp01(x), 3);
    const stepsEnd = t.stepsStart + run.steps.length * t.stepSeconds;
    const length = callSeconds;
    const step = Math.floor(ticks / stepTicks);
    const activeStep = step < run.steps.length ? step : -1;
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
  let functionView = $state.raw(functionFrame(functionExamples[0], callTicks));
  // The four steps of runClamp follow the declaration and three inputs.
  const functionStepLines = [4, 5, 6, 7] as const;
  const functionSourceTokens = highlightPiece("clampToday");
  // The four stored members from Language/Core/Color.range.
  const constructSourceTokens = highlightPiece("colorToday");
  // Members are the indented lines between the declaration and its brace.
  const constructMemberCount = constructSourceTokens
    .filter((line, index) => index > 0 && index < constructSourceTokens.length - 1 && line.indent > 0)
    .length;
  const enumSourceTokens = highlightPiece("directionToday");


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
  let functionShownResult = $state(10);
  const functionCallTokens = $derived<CodeToken[]>([
    { text: "clamp<T: Int>(value: ", kind: "plain" },
    { text: "", kind: "number", value: functionView.example.value },
    { text: ", low: ", kind: "plain" },
    { text: "", kind: "number", value: functionView.example.low },
    { text: ", high: ", kind: "plain" },
    { text: "", kind: "number", value: functionView.example.high },
    { text: ")", kind: "plain" },
    { text: "", kind: "number", value: functionShownResult, shown: functionView.landed, accent: true },
  ]);
  // The code highlights run on the audio clock: `highlightNow` is the time
  // being heard (the audio clock less the output latency), updated every
  // frame; each highlight is full at its trigger and then only eases out.
  let highlightNow = $state(0);
  // The enum's cases: the case lit on its split (one split every 24 ticks),
  // then easing back to the grey well before the next split.
  let enumLitAt = $state<number[]>(Array(enumCases.length).fill(-Infinity));
  const enumCodeLines = $derived(
    enumSourceTokens.map((line, lineIndex) => {
      const member = lineIndex - 1;
      if (member < 0 || member >= enumCases.length) return line;
      return steppedLine(line, triggerFade(highlightNow - enumLitAt[member], enumSplitSeconds));
    }),
  );
  // Keep the syntax visible at rest. Each voice crests separately over
  // the chord's shared swell, once per half-phrase.
  let colorTime = $state(-1);
  function propertyGlow(member: number, since: number) {
    const base = 0.48;
    if (since < 0) return base;
    const phase = (since - beatSeconds) / colorPeriod - member / constructMemberCount;
    const twinkle = Math.cos(Math.PI * phase) ** 8;
    return base + 0.2 * colorFlash(since).swell + 0.32 * twinkle;
  }
  const constructCodeLines = $derived(
    constructSourceTokens.map((line, lineIndex) =>
      lineIndex >= 1 && lineIndex <= constructMemberCount
        ? steppedLine(line, propertyGlow(lineIndex - 1, colorTime))
        : line),
  );
  // Count from the first audible call, not from the start of the page.
  let functionStartTick: number | undefined;
  let functionClock = callTicks;
  // When the transport last set functionClock (audio clock), so the path's
  // fade can run smoothly between ticks.
  let functionClockAt = -Infinity;
  let functionPathFade = $state(1);
  let introMix = $state<IntroMixSettings>({ ...DEFAULT_INTRO_MIX });
  let nextStepAt = 0;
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
  let directOutput: GainNode | undefined;
  let cabinetOutput: GainNode | undefined;
  let masterReverbCenter: GainNode | undefined;
  let masterReverb: ConvolverNode | undefined;
  let masterReverbWet: GainNode | undefined;
  let graphShelf: BiquadFilterNode | undefined;
  let graphDrops: GainNode | undefined;
  // The opening graph and the space beyond the hole share a dark tail.
  const FAR_REVERB_SEND = 0.55;
  const FAR_REVERB_WET = 0.5;
  let farSend: GainNode | undefined;
  let farWet: GainNode | undefined;
  let farInput: BiquadFilterNode | undefined;
  let farConnected = false;
  let enumReverbSend: GainNode | undefined;
  let scoreGain: GainNode | undefined;
  let scoreReturn: GainNode | undefined;
  let mandelbrotOutput: GainNode | undefined;
  let scoreMidCut: BiquadFilterNode | undefined;
  let scoreEnvironmentFilter: BiquadFilterNode | undefined;
  // One bus per mix channel, plus the triangle's own bus (on "forms" in the
  // mix) so it can outlast the collapse a little, and the hum's (also on
  // "forms"), which does not move with the ball of space as the rhythm does.
  type VoiceBus = IntroMixChannel | "triangle" | "hum";
  const channelOf = (bus: VoiceBus): IntroMixChannel => (bus === "triangle" || bus === "hum" ? "forms" : bus);
  const isPercussion = (bus: VoiceBus) => bus === "triangle" || bus === "properties";
  let percussionRoom: ReturnType<typeof createPercussionRoom> | undefined;
  const percussionEQ = new Map<VoiceBus, ReturnType<typeof createPercussionEQ>>();
  let rhythmPan: ReturnType<typeof createSpacePan> | undefined;
  const voiceBuses = new Map<VoiceBus, GainNode>();
  const transportLayerLevels = new Map<IntroMixChannel, number>();
  let transportRestoreGeneration = 0;
  // A figure's element, where the figure placed it.
  const figure = (name: PlaceName) => places.get(name) as HTMLElement;
  let startShaderAnimation = () => {};
  let stopShaderAnimation = () => {};
  const activeOscillators = new Set<OscillatorNode>();
  const figureAudioStates = new WeakMap<HTMLElement, FigureAudioState>();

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
    uniform vec3 u_space; // the ball of space: its centre and radius, in canvas px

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

    vec3 whiteToAccentOklch(vec3 accent, float amount, float white) {
      vec3 accentLab = linearRgbToOklab(srgbToLinear(accent));
      float hue = atan(accentLab.z, accentLab.y);
      float chroma = length(accentLab.yz);
      vec3 mixedLch = vec3(
        mix(white, accentLab.x, amount),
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

        float progress = u_time; // Line position follows the bass phrase.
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
        float circuitProgress = fract(u_time); // Triangle time is measured in turns.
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
      // Keep a corner's light within its two incident sides.
      if (u_shape >= 0.5) valueRadius = min(valueRadius, edgeSpan);
      float valueDistance = smoothstep(
        0.0,
        valueRadius,
        u_shape < 0.5
          ? abs(point.x - lineValueX)
          : pathDistance
      );
      // Under the ball of space everything is seen inverted, and the white
      // part came out dark: there it is drawn black, which is seen white.
      float inSpace = u_space.z > 0.0
        ? 1.0 - smoothstep(u_space.z - 1.0, u_space.z + 1.0, distance(gl_FragCoord.xy, u_space.xy))
        : 0.0;
      color = whiteToAccentOklch(u_accent, valueDistance, 1.0 - inSpace);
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
      // Crossfade after the score's dry and wet paths meet. The choir has
      // its own diffusion.
      scoreReturn = audioContext.createGain();
      scoreReturn.gain.value = 1 - mandelbrotRise();
      scoreReturn.connect(masterLimiter);
      mandelbrotOutput = audioContext.createGain();
      mandelbrotOutput.gain.value = introMix.master;
      mandelbrotOutput.connect(masterLimiter);
      scoreMidCut = audioContext.createBiquadFilter();
      scoreMidCut.type = "peaking";
      scoreMidCut.frequency.value = 950;
      scoreMidCut.Q.value = 1.5;
      scoreMidCut.gain.value = midCutDb();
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
      masterReverbCenter.channelCount = 1;
      masterReverbCenter.channelCountMode = "explicit";
      masterReverbCenter.channelInterpretation = "speakers";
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

      scoreGain.connect(scoreMidCut).connect(scoreEnvironmentFilter).connect(masterGain);
      graphShelf = audioContext.createBiquadFilter();
      graphShelf.type = "highshelf";
      graphShelf.frequency.value = 550;
      graphShelf.connect(scoreReturn);
      buildFarReverb(audioContext, scoreMidCut, scoreReturn);
      masterGain.connect(masterDryGain).connect(graphShelf);
      masterGain
        .connect(masterReverbCenter)
        .connect(masterReverb)
        .connect(masterReverbWet)
        .connect(graphShelf);
      enumReverbSend.connect(masterReverbCenter);
      if (audioRoute) {
        // Keep the original path unfiltered above the hole. Crossfade the
        // whole mix, including the hum and the macro tracks, into a small
        // speaker response with rolled-off ends and a broad midrange peak.
        directOutput = audioContext.createGain();
        cabinetOutput = audioContext.createGain();
        const bass = audioContext.createBiquadFilter();
        bass.type = "highpass";
        bass.frequency.value = 95;
        bass.Q.value = -2;
        const body = audioContext.createBiquadFilter();
        body.type = "peaking";
        body.frequency.value = 480;
        body.Q.value = 1.1;
        body.gain.value = 2.5;
        const treble = audioContext.createBiquadFilter();
        treble.type = "lowpass";
        treble.frequency.value = 1450;
        treble.Q.value = -3;
        updateCabinet(true);
        masterLimiter.connect(directOutput).connect(audioRoute.input);
        masterLimiter.connect(bass).connect(body).connect(treble)
          .connect(cabinetOutput).connect(audioRoute.input);
      }
    }

    return masterGain;
  }

  function mixLevel(channel: VoiceBus) {
    return introMix[channelOf(channel)];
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

  // At the dots the pitched layers and percussion leave the drone alone.
  function collapseLevel() {
    return Math.max(0, 1 - collapseLayerPresence);
  }

  // Only these layers fade over fractions of the distance from Thing to Color.
  // Direction's bells follow the position of their own code in pulseEnumSplit.
  const REENTRY = {
    triangle: [0.25, 0.85],
    properties: [0.35, 0.95],
    forms: [0.55, 0.85],
  } as const;
  let reentryLayerPresence = 0;
  function returnLevel(bus: Exclude<VoiceBus, "hum">) {
    if (thingLayerPresence < 1) return collapseLevel();
    if (bus === "keyboard") return 1;
    if (bus === "identity" || bus === "enums") return reentryLayerPresence > 0 ? 1 : 0;
    const [from, to] = REENTRY[bus];
    const t = Math.max(0, Math.min(1, (reentryLayerPresence - from) / (to - from)));
    return t * t * (3 - 2 * t);
  }

  let thingLayerPresence = 0;
  // Start darkening the percussion before the shorter volume fade at the dots.
  // After Thing the rhythm returns, but the EQ stays in the deep register.
  function percussionDepth() {
    if (thingLayerPresence > 0) return 1;
    const dot = places.get("dot")?.getBoundingClientRect();
    if (!dot) return 0;
    const below = dot.top + dot.height / 2 - window.innerHeight / 2;
    return 1 - smoothRange(0, 1.1 * window.innerHeight, below);
  }

  const HOLE_THINNING: Partial<Record<IntroMixChannel, number>> = {
    enums: 0.9,
    identity: 0.6,
    forms: -0.5,
  };
  let holeLayerPresence = 0;
  let pastMembersPresence = 0;
  // In the cosmos below the lexer the song nearly stills: the hits thin
  // away, but Color continues underneath.
  const COSMOS_THINNING: Partial<Record<IntroMixChannel, number>> = {
    enums: 0.95,
    identity: 0.8,
    forms: 0.45,
  };
  let cosmosLayerPresence = 0;

  function channelLayerLevel(bus: VoiceBus) {
    // Leave the ellipsis to its own low note. Close Color a little before
    // the dots align and finish opening only when Color is centred.
    if (bus === "hum") {
      return thingLayerPresence < 1
        ? smoothRange(0.2, 1, collapseLevel())
        : smoothRange(0.2, 1, reentryLayerPresence);
    }
    const channel = channelOf(bus);
    const thinned = (1 - (HOLE_THINNING[channel] ?? 0) * holeLayerPresence)
      * (1 - (COSMOS_THINNING[channel] ?? 0) * cosmosLayerPresence);
    if (channel === "identity") return identityLayerLevel() * returnLevel(bus) * thinned;
    return returnLevel(bus) * thinned;
  }

  // A bus's level: the mix, the page's layers, and the transport.
  function busLevel(bus: VoiceBus) {
    // The ellipsis is the only scroll transition that fades percussion gain.
    if (isPercussion(bus)) return mixLevel(bus) * introMix.master * returnLevel(bus);
    return mixLevel(bus)
      * channelLayerLevel(bus)
      * (transportLayerLevels.get(channelOf(bus)) ?? 1);
  }

  function updateBusLevels(timeConstant: number) {
    if (!audioContext) return;
    scheduleFunctionSwim();
    const now = audioContext.currentTime;
    for (const [bus, gain] of voiceBuses) {
      gain.gain.cancelScheduledValues(now);
      // Follow the scroll envelope closely enough not to spill into the dots.
      const glide = bus === "identity" && thingLayerPresence >= 1
        ? 0.005
        : bus === "hum" || isPercussion(bus) ? 0.045 : timeConstant;
      gain.gain.setTargetAtTime(busLevel(bus), now, glide);
    }
  }

  function updateIdentityLayer(timeConstant: number) {
    if (!audioEnabled || !audioContext) return;
    const identityBus = voiceBuses.get("identity");
    if (!identityBus) return;
    identityBus.gain.cancelScheduledValues(audioContext.currentTime);
    identityBus.gain.setTargetAtTime(busLevel("identity"), audioContext.currentTime, timeConstant);
  }

  function voiceOutput(channel: VoiceBus) {
    const master = masterOutput();
    if (!master || !audioContext) return;
    // Color has no local fade, but shares the other views' score fades.
    const destination = channel === "keyboard" ? master : scoreGain;
    if (!destination) return;

    let bus = voiceBuses.get(channel);
    if (!bus) {
      bus = audioContext.createGain();
      bus.gain.setValueAtTime(busLevel(channel), audioContext.currentTime);
      if (isPercussion(channel)) {
        if (!masterLimiter) return;
        percussionRoom ??= createPercussionRoom(audioContext, masterLimiter);
        const eq = createPercussionEQ(bus, percussionRoom.input);
        percussionEQ.set(channel, eq);
        updatePercussionEQ();
      } else if (channel === "forms" || channel === "enums") {
        rhythmPan ??= createSpacePan(audioContext, destination);
        bus.connect(rhythmPan.input);
      } else bus.connect(destination);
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
    mandelbrotOutput?.gain.setTargetAtTime(introMix.master, now, 0.025);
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

  let mandelbrotPresence = 0;
  let mandelbrot: ReturnType<typeof playMandelbrot> | undefined;
  const crossfadeSeconds = 0.85;
  // Two halvings for the outer bands, with another 48 dB cut at 950 Hz.
  // Linear progress in dB gives an exponential fade in amplitude.
  const fade = (progress: number) => 2 ** (-2 * progress);
  const mandelbrotRise = () => (fade(1 - mandelbrotPresence) - fade(1)) / (1 - fade(1));
  const midCutDb = () => -48 * mandelbrotPresence;
  function mixMandelbrot() {
    if (audioContext && scoreMidCut) {
      scoreMidCut.gain.setTargetAtTime(midCutDb(), audioContext.currentTime, crossfadeSeconds);
    }
    const rise = mandelbrotRise();
    if (audioContext && scoreReturn) {
      const now = audioContext.currentTime;
      const gain = scoreReturn.gain;
      // Reach true silence, even after a fast scroll straight to the picture.
      const current = gain.value;
      gain.cancelScheduledValues(now);
      gain.setValueAtTime(current, now);
      gain.linearRampToValueAtTime(1 - rise, now + 0.12);
    }
    mandelbrot?.mix(0.25 * rise, crossfadeSeconds, mixLevel("identity"));
  }

  function scoreLevelForEnvironment() {
    return Math.max(0.62, 1 - environmentLayerPresence * 0.38) * fade(mandelbrotPresence);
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
    farWet = context.createGain();
    farSend.gain.value = 0;
    farInput.type = "lowpass";
    farInput.frequency.value = 1_400;
    farInput.Q.value = 0.4;
    highpass.type = "highpass";
    highpass.frequency.value = 90;
    predelay.delayTime.value = 0.18;
    convolver.normalize = true;
    convolver.buffer = impulse;
    source.connect(farSend);
    farInput.connect(highpass).connect(predelay).connect(convolver).connect(farWet).connect(destination);
    // Keep the drops' attack dry. Only the upper part of each drop feeds
    // the distant tail, so the bass never accumulates in the map.
    graphDrops = context.createGain();
    // Keep the attack distinct without exposing the full treble of the
    // clicks when the backing recedes. Soften the reflections too.
    const air = context.createBiquadFilter();
    air.type = "highshelf";
    air.frequency.value = 2000;
    air.gain.value = -4;
    graphDrops.connect(air).connect(destination);
    const dropTail = context.createBiquadFilter();
    dropTail.type = "highpass";
    dropTail.frequency.value = 420;
    dropTail.Q.value = -3;
    air.connect(dropTail).connect(predelay);
    farConnected = false;
    updateRoom(true);
  }

  // Crossing the hole retires clamp. Only the distance effect reverses
  // when Macro rises, so the computation never starts up again below it.
  let macroRise = 0;
  let colorBend = 0;
  let graphZoom = 0;
  let graphRelease = 0;
  let graphSpace = 0;

  function syncGraphSpace() {
    const space = graphZoom * (1 - graphRelease);
    if (graphSpace === space) return;
    graphSpace = space;
    if (audioContext && functionSwimVoices) {
      functionSwimVoices.output.gain.setTargetAtTime(colorLevel(), audioContext.currentTime, 0.25);
    }
    updateRoom(false, 0.18);
  }

  // Move the backing away without turning up the whole room.
  // Read scroll state at startup too: sound can be enabled mid-zoom.
  function updateRoom(initial = false, glide = 0.045) {
    if (!audioContext || !masterDryGain || !masterReverbWet || !farWet || !graphShelf || !graphDrops) return;
    const now = audioContext.currentTime;
    const set = (node: GainNode | BiquadFilterNode, value: number) => {
      if (initial) node.gain.value = value;
      else node.gain.setTargetAtTime(value, now, glide);
    };
    set(masterDryGain, 0.96 - 0.52 * graphSpace);
    set(masterReverbWet, 0.32 - 0.18 * graphSpace);
    set(graphShelf, -14 * graphSpace);
    set(graphDrops, graphSpace);
    set(farWet, Math.max(FAR_REVERB_WET * (1 - macroRise), 0.28 * graphSpace));
    updateFarReverb(initial ? 0.01 : 0.045);
  }

  function holeCrossing() {
    return smoothRange(0.12, 1, pastMembersPresence);
  }

  function holeDepth() {
    return holeCrossing() * (1 - macroRise);
  }

  function updateCabinet(initial = false, glideTime = 0.28) {
    if (!audioContext || !directOutput || !cabinetOutput) return;
    const depth = holeDepth();
    const now = audioContext.currentTime;
    const glide = (param: AudioParam, level: number) => {
      if (initial) param.setValueAtTime(level, now);
      else param.setTargetAtTime(level, now, glideTime);
    };
    glide(directOutput.gain, 1 - depth);
    glide(cabinetOutput.gain, 0.46 * depth);
  }

  function farReverbLevel() {
    if (perfOff("reverb")) return 0;
    return Math.max(environmentLayerPresence * FAR_REVERB_SEND, 0.32 * holeDepth());
  }

  function updateFarReverb(timeConstant: number) {
    if (!audioContext || !farSend || !farInput) return;
    const level = farReverbLevel();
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
        if (farReverbLevel() > 0.002 || !farConnected || send !== farSend) return;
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

  // Scrolling down introduces each part once. It stays in the mix
  // until an explicit musical transition, even after its figure leaves.
  const figurePeakLevel = 0.92;

  function layerEntry(name: PlaceName, full = 0.85, stretch = 1) {
    const target = places.get(name);
    if (!target) return 0;
    const content = target.querySelector(".identityExpression, .shapeStage, .codePiece") ?? target;
    const rect = content.getBoundingClientRect();
    const span = (window.innerHeight + rect.height) / 2;
    // Stretch around the same midpoint so the beat stays aligned to its figure.
    const padding = full * span * (stretch - 1) / 2;
    return smoothRange(-padding, full * span + padding, window.innerHeight - rect.top);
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
    const functionFigure = figure("functionToday");
    for (const target of [
      figure("line"),
      figure("triangle"),
      figure("enumToday"),
      figure("constructToday"),
      functionFigure,
      figure("square"),
    ]) {
      if (!target) continue;
      const position = figureScrollPosition(target);
      const { distancePastCenter, entryStartDistance, centerRadius } = position;
      // Re-arm even when one fast scroll skips the intermediate phases.
      if (target === functionFigure && distancePastCenter <= entryStartDistance) {
        functionStartTick = undefined;
      }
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
          state.phase = phaseForFigurePosition(position);
        }
      } else if (state.phase === "passed" && movingUp) {
        state.phase = phaseForFigurePosition(position);
      }

      state.lastDistance = distancePastCenter;
      exposeFigurePhase(target, state);
    }
    stopShaderAnimation();
  }

  // Each band moves in octaves toward a quieter low register at the dots.
  // [open centre, deep centre, dB retained from the broad 24 dB cut]
  const percussionBands = [
    [165, 65, 10],
    [330, 105, 12],
    [800, 165, 10],
    [1450, 250, 7],
    [2400, 390, 6],
  ] as const;

  // One small room for both instruments. Keep the direct transient intact;
  // the first reflections arrive separately, followed by a diffuse tail.
  function createPercussionRoom(context: AudioContext, destination: AudioNode) {
    const pan = createSpacePan(context, destination);
    if (perfOff("reverb")) return pan;
    const rate = context.sampleRate;
    const impulse = context.createBuffer(2, Math.round(rate * 1.1), rate);
    let seed = 0x451f;
    for (let ear = 0; ear < 2; ear++) {
      const samples = impulse.getChannelData(ear);
      for (let i = Math.round(rate * 0.028); i < samples.length; i++) {
        seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0;
        const noise = seed / 2147483648 - 1;
        samples[i] = noise * 0.04 * Math.exp(-6.5 * i / rate);
      }
      samples[Math.round(rate * (0.012 + ear * 0.003))] = 0.7;
      samples[Math.round(rate * (0.024 - ear * 0.004))] = -0.38;
    }
    const room = context.createConvolver();
    room.buffer = impulse;
    const lowCut = context.createBiquadFilter();
    lowCut.type = "highpass";
    lowCut.frequency.value = 150;
    const highCut = context.createBiquadFilter();
    highCut.type = "lowpass";
    highCut.frequency.value = 3500;
    lowCut.Q.value = highCut.Q.value = -3;
    const wet = context.createGain();
    wet.gain.value = 0.22;
    pan.input.connect(lowCut).connect(highCut).connect(room).connect(wet).connect(destination);
    return {
      input: pan.input,
      dispose() {
        pan.dispose();
        room.disconnect();
        wet.disconnect();
      },
    };
  }

  // Keep one EQ per bus so a scroll also shapes strikes already ringing.
  function createPercussionEQ(source: GainNode, destination: AudioNode) {
    const context = source.context;
    const shelf = context.createBiquadFilter();
    shelf.type = "highshelf";
    shelf.frequency.value = 40;
    let tail: AudioNode = source.connect(shelf);
    const bands = percussionBands.map(([open, deep, relief]) => {
      const band = context.createBiquadFilter();
      band.type = "peaking";
      band.Q.value = 1.6;
      tail = tail.connect(band);
      return { band, open, deep, relief };
    });
    const rolloff = context.createBiquadFilter();
    rolloff.type = "lowpass";
    rolloff.Q.value = -3;
    tail.connect(rolloff).connect(destination);
    let lastDepth = -1, lastDistance = -1;
    return (depth: number, distance: number) => {
      if (depth === lastDepth && distance === lastDistance) return;
      const now = context.currentTime;
      const glide = (param: AudioParam, value: number) => {
        if (lastDepth < 0) param.value = value;
        else param.setTargetAtTime(value, now, 0.12);
      };
      glide(shelf.gain, -24 * distance);
      for (const { band, open, deep, relief } of bands) {
        glide(band.frequency, open * (deep / open) ** depth);
        glide(band.gain, relief * distance);
      }
      glide(rolloff.frequency, 16_000 * (390 / 16_000) ** depth);
      lastDepth = depth;
      lastDistance = distance;
    };
  }

  function updatePercussionEQ() {
    if (!percussionEQ.size) return;
    const depth = percussionDepth();
    const space = Math.max(graphSpace, mandelbrotPresence, environmentLayerPresence);
    for (const [bus, tune] of percussionEQ) {
      let clarity = 0;
      if (depth < 1 && space < 1) {
        const entry = layerEntry(bus === "triangle" ? "triangle" : "square", 0.85, 2);
        clarity = entry * (1 - pastMembersPresence);
        if (bus === "triangle") {
          clarity = Math.max(clarity, layerEntry("returningTriangle", 0.85, 2)) * (1 - 0.45 * cosmosLayerPresence);
        }
      }
      tune(depth, 1 - clarity * (1 - space) * (1 - depth));
    }
  }

  // Scale the hits before routing: the graph sends the triangle through
  // the shared room, where lowering the whole bus would mute other voices.
  function shapePercussionLevel() {
    return figurePeakLevel * (thingLayerPresence >= 1 ? 0.2 : 1);
  }

  function playMemberHiss(accent: number, pan: number) {
    if (!audioEnabled || !audioContext) return;
    const destination = voiceOutput("properties");
    if (!destination) return;
    const now = audioContext.currentTime;
    const pitchRatio = pitchRatioFor("properties");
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
        // A soft start (no click) and plain noise, a little smoothed: a
        // "tss", not a tick. (It used to start in 1.5 ms, brightened.)
        const attack = Math.min(1, time / 0.006);
        seed = (seed * 1664525 + 1013904223) >>> 0;
        const noise = seed / 2147483648 - 1;
        previousNoise += (noise - previousNoise) * 0.6;
        const envelope = Math.exp(-time * 24);
        samples[index] = previousNoise * envelope * attack * 0.22;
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
    lowpass.frequency.setValueAtTime(4000 * pitchRatio, now);
    lowpass.frequency.setTargetAtTime(2400 * pitchRatio, now + 0.008, 0.045);
    lowpass.Q.setValueAtTime(0.18, now);
    gain.gain.setValueAtTime(0.16 * shapePercussionLevel() * accent, now);
    stereo.pan.setValueAtTime(Math.max(-1, Math.min(1, pan)), now);
    strike
      .connect(highpass)
      .connect(lowpass)
      .connect(gain)
      .connect(stereo);
    stereo.connect(destination);
    strike.start(now);
  }

  // One strong beat and two lighter ones: it breathes, and not every hit is a peak.
  const TRIANGLE_ACCENTS = [1, 0.6, 0.45];
  function pulseTriangle(beat: number) {
    triangleBeat = beat;
    const pan = Math.sin(trianglePanPhase) * trianglePanDepth;
    trianglePanPhase = (trianglePanPhase + trianglePanStep) % (Math.PI * 2);
    playTriangleKnock(beat, shapePercussionLevel() * TRIANGLE_ACCENTS[beat % 3], pan);
  }

  function nextEnumCase() {
    if (enumCases.length < 2) return 0;
    if (enumCaseBeat < 0) return Math.floor(Math.random() * enumCases.length);
    const previous = enumCaseBeat;
    const offset = 1 + Math.floor(Math.random() * (enumCases.length - 1));
    return (previous + offset) % enumCases.length;
  }

  // In the home key, alternate Do and Mi independently of the case order.
  const directionBells = [264, 330] as const;
  let bellIndex = -1;
  let bellsLeft = 0;

  function pulseEnumSplit() {
    const volume = figurePeakLevel * layerEntry("enumToday", 1);
    if (volume <= 0.01) {
      bellIndex = -1;
      bellsLeft = 0;
      return false;
    }
    enumPulse = enumPulse === 0 ? 1 : 0;
    enumCaseBeat = nextEnumCase();
    enumLitAt[enumCaseBeat] = sweepClock();
    if (!audioEnabled || !audioContext) return false;
    if (bellsLeft === 0) {
      bellIndex = (bellIndex + 1) % directionBells.length;
      bellsLeft = 3 + Math.floor(Math.random() * 3);
    }
    playDirectionBell(directionBells[bellIndex], volume, Math.random() * 1.7 - 0.85);
    bellsLeft -= 1;
    return true;
  }

  function playDirectionBell(caseNote: number, volumeScale: number, pan: number) {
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
    // The note is held steady, no bend. It is keyed as a held note, so it takes the
    // hum's key and its drone table: never a tritone against the hum, even
    // while a key change is being handed over.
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

  // Only steps that execute make a sound.
  type MicrobeatKind = "wait" | "resolve";
  const microbeatVoices: Record<MicrobeatKind, { frequencies: number[]; type: OscillatorType; level: number; seconds: number }> = {
    // A condition being evaluated: a soft, unresolved B, a question hanging.
    wait: { frequencies: [987.77], type: "sine", level: 0.01, seconds: 0.035 },
    // An outcome that runs, or the final return: lands on A and E.
    resolve: { frequencies: [440, 659.26], type: "sine", level: 0.016, seconds: 0.05 },
  };

  // The pan sweeps once per call. The return lands near the centre.
  function functionSwayPan(at: number, amount = 0.6) {
    return Math.sin((2 * Math.PI * at) / callSeconds) * amount;
  }

  function playMicrobeat(kind: MicrobeatKind, opening: boolean) {
    if (mandelbrotPresence > 0) return;
    const entry = layerEntry("functionToday");
    if (!entry) return;
    const level = figurePeakLevel * (opening ? Math.max(0.5, entry) : entry);
    const volume = level * (1 - holeCrossing());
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
    soften.frequency.value = 3_200;
    soften.Q.value = 0.5;
    soften.connect(pan).connect(destination);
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
    }, (voice.seconds * 2.6 + 0.3) * 1_000);
  }

  function stepFunction() {
    if (!audioEnabled) return;
    if (functionStartTick === undefined) {
      // Wait for a downbeat with an open channel, including when sound is
      // enabled while the reader is already looking at the function.
      if (step % triangleEdgeTicks !== 0 || !busLevel("forms") || !layerEntry("functionToday")) return;
      functionStartTick = rhythmTick;
    }
    const elapsed = rhythmTick - functionStartTick;
    const call = Math.floor(elapsed / callTicks);
    // The low clamp returns early: two checks and the result one beat later.
    const example = functionExamples[(call + 1) % functionExamples.length];
    functionClock = elapsed % callTicks;
    functionClockAt = sweepClock();
    functionView = functionFrame(example, functionClock);
    const index = functionView.activeStep;
    if (index < 0 || functionClock % stepTicks !== 0) return;
    const current = functionView.steps[index];
    if (functionView.result !== undefined && functionView.landed) {
      functionShownResult = functionView.result;
    }
    // Keep both checks visible but phrase them as a single opening note.
    if (call !== 0 || index === 0 || current.part !== "condition") {
      playMicrobeat(current.part === "condition" ? "wait" : "resolve", call === 0);
    }
  }

  const phraseNotes = [495, 586.67, 660, 880] as const;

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
    pan.pan.value = sway === undefined ? 0 : functionSwayPan(at, sway);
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

  // Tick, timbre, accent and pan. Leave space around the rattle (12–13).
  type ColorHit = "click" | "clack" | "drop";
  const colorHits: Readonly<Record<number, readonly [ColorHit, number, number]>> = {
    3: ["click", 0.7, -0.5],
    8: ["clack", 1, 0.3],
    9: ["click", 0.5, 0.6],
    17: ["drop", 1, 0.25],
    21: ["click", 0.8, -0.2],
    26: ["clack", 0.7, -0.6],
    33: ["click", 0.6, 0.5],
    34: ["click", 0.9, 0.1],
    39: ["clack", 0.8, 0.4],
    43: ["drop", 0.7, -0.25],
    45: ["click", 0.5, -0.4],
  };
  let clackNoise: AudioBuffer | undefined;
  function routeDrop(source: AudioNode, destination: GainNode) {
    if (!audioContext || !graphDrops || graphDrops.gain.value === 0) {
      source.connect(destination);
      return;
    }
    // Sample the audible blend, not the scroll target. Otherwise a fast
    // reverse scroll can briefly play a full hit through both paths.
    const backing = audioContext.createGain();
    backing.gain.value = 1 - graphDrops.gain.value;
    source.connect(backing).connect(destination);
    const clear = audioContext.createGain();
    clear.gain.value = 0.56 * introMix.master * busLevel("forms") * scoreLevelForEnvironment();
    source.connect(clear).connect(graphDrops);
  }

  function playColorHit(kind: ColorHit, accent: number, panAt: number) {
    if (mandelbrotPresence > 0 || !audioEnabled || !audioContext || accent * 0.08 <= 0.0005) return;
    const destination = voiceOutput("forms");
    if (!destination) return;
    const context = audioContext;
    const at = context.currentTime + 0.005;
    const gain = context.createGain();
    const pan = context.createStereoPanner();
    pan.pan.value = panAt;
    gain.connect(pan);
    routeDrop(pan, destination);
    gain.gain.setValueAtTime(0, at);
    if (kind === "drop") {
      // A glassy tap: a brief bright edge, not a rising bubble.
      const drop = context.createOscillator();
      const pitch = keyed(2640) * pitchRatioFor("forms");
      const peak = at + 0.0006;
      drop.frequency.setValueAtTime(pitch * 1.05, at);
      drop.frequency.exponentialRampToValueAtTime(pitch, at + 0.002);
      gain.gain.linearRampToValueAtTime(0.0007 * accent, peak);
      gain.gain.setTargetAtTime(0, peak, 0.005);
      drop.connect(gain);
      drop.start(at);
      drop.stop(at + 0.04);
      return;
    }
    // A click rings high and thin; a clack rings lower, like wood.
    if (!clackNoise) {
      clackNoise = context.createBuffer(1, Math.ceil(context.sampleRate * 0.05), context.sampleRate);
      const data = clackNoise.getChannelData(0);
      for (let index = 0; index < data.length; index++) data[index] = Math.random() * 2 - 1;
    }
    const seconds = kind === "click" ? 0.012 : 0.03;
    const source = context.createBufferSource();
    source.buffer = clackNoise;
    const ring = context.createBiquadFilter();
    ring.type = "bandpass";
    ring.frequency.value = kind === "click" ? 3_400 : 1_250;
    ring.Q.value = kind === "click" ? 5 : 7;
    gain.gain.linearRampToValueAtTime(0.08 * accent, at + 0.001);
    gain.gain.exponentialRampToValueAtTime(0.0001, at + seconds);
    source.connect(ring).connect(gain);
    source.onended = () => {
      ring.disconnect();
      gain.disconnect();
      pan.disconnect();
    };
    source.start(at);
    source.stop(at + seconds + 0.01);
  }

  function followMandelbrot(saliency: number, seconds: number) {
    if (seconds <= 0) return;
    mandelbrot?.saliency(saliency, seconds);
  }

  // A quiet pair of low notes for the member lookup and its answer.
  function playRequirementNote(frequency: number, level: number, delaySeconds: number, seconds: number) {
    if (!audioEnabled || !audioContext || level <= 0.0005) return;
    const destination = voiceOutput("forms");
    if (!destination) return;
    const context = audioContext;
    const at = context.currentTime + 0.005 + delaySeconds;
    const gain = context.createGain();
    gain.gain.setValueAtTime(0, at);
    gain.gain.linearRampToValueAtTime(level, at + 0.012);
    gain.gain.exponentialRampToValueAtTime(0.0001, at + seconds);
    routeDrop(gain, destination);
    for (const [ratio, part] of [[1, 1], [2, 0.3]] as const) {
      const oscillator = context.createOscillator();
      const partGain = context.createGain();
      oscillator.type = "sine";
      oscillator.frequency.value = keyed(frequency) * ratio * pitchRatioFor("forms");
      partGain.gain.value = part;
      oscillator.connect(partGain).connect(gain);
      activeOscillators.add(oscillator);
      oscillator.onended = () => {
        activeOscillators.delete(oscillator);
        partGain.disconnect();
        if (ratio === 2) gain.disconnect();
      };
      oscillator.start(at);
      oscillator.stop(at + seconds + 0.02);
    }
  }

  function stepMacroTracks(tick: number) {
    const phase = (tick - 1) % 24;
    if (phase === 0 || phase === 4) {
      const level = layerEntry("requirement", 0.55);
      playRequirementNote(phase === 0 ? 220 : 165, 0.012 * level, 0, phase === 0 ? 0.15 : 0.32);
    }
    // A short strum when the phrase comes into view.
    if ((tick - 1) % 48 === 12) {
      const phraseLevel = 0.0112 * layerEntry("phrase", 0.55);
      const step = 0.24 / (phraseNotes.length - 1);
      phraseNotes.forEach((frequency, index) => {
        playDampedTwin("glottal", frequency, phraseLevel, index * step, 0.045);
      });
    }
    const hit = colorHits[(tick - 1) % 48];
    if (hit) playColorHit(hit[0], hit[1] * layerEntry("requirement", 0.55), hit[2]);
    // @codable: two syncopated 3–3–6 phrases, resolving on the second.
    const pulse = phase % 12;
    if (pulse !== 0 && pulse !== 3 && pulse !== 6) return;
    const level = layerEntry("macroExample", 0.55);
    if (level <= 0.01) return;
    if (pulse === 6) {
      playDampedTwin("sine", 880, 0.007 * level, 0, 0.04, 0.2);
      if (phase === 18) playDampedTwin("sine", 1_320, 0.005 * level, 0, 0.04, 0.2);
    } else {
      const accent = pulse === 0 ? 0.0065 : 0.004;
      playDampedTwin("sine", 1_320, accent * level, 0, 0.025, 0.6);
    }
  }

  function clearEnumVisuals() {
    enumPulse = -1;
    enumCaseBeat = -1;
  }

  // Color shares the choir's resting harmony, with a common bass and filter.
  // Recede by 3 dB with the map, without changing the drops or their tail.
  const colorLevel = () => 0.002 * 10 ** (-3 * graphSpace / 20);
  const colorShelfDb = -4;

  type FunctionSwimVoices = {
    oscillators: { oscillator: OscillatorNode; pitch: () => number }[];
    focus: { node: BiquadFilterNode; target: number }[];
    skin: BiquadFilterNode[]; // the one filter, in two steps
    output: GainNode;
    nodes: AudioNode[];
  };
  let functionSwimVoices: FunctionSwimVoices | undefined;
  let functionSwimFrame: number | undefined;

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

  // Its wave: smooth, with enough above the note for the filter to uncover.
  let fluidWave: PeriodicWave | undefined;
  function startFunctionSwimVoices() {
    if (functionSwimVoices || !audioContext) return;
    const destination = voiceOutput("hum");
    if (!destination) return;
    const context = audioContext;
    const now = context.currentTime;
    const pitchRatio = pitchRatioFor("forms");
    fluidWave ??= choirWave(context);
    const output = context.createGain();
    output.gain.value = 0;
    output.gain.setTargetAtTime(colorLevel(), now, 0.12);
    output.connect(destination);
    const skin = [0.6, 0.8].map((q) => {
      const filter = context.createBiquadFilter();
      filter.type = "lowpass";
      filter.frequency.value = FLUID_REST;
      filter.Q.value = q;
      return filter;
    });
    skin[0]!.connect(skin[1]!).connect(output);
    const nodes: AudioNode[] = [output, ...skin];
    const chord = [0, 2, 4, 6];
    const focus: FunctionSwimVoices["focus"] = [];
    const start = (degree: number, pan: number) => {
      const oscillator = context.createOscillator();
      const level = context.createGain();
      const place = context.createStereoPanner();
      if (degree >= 0) {
        oscillator.setPeriodicWave(fluidWave!);
        const shelf = context.createBiquadFilter();
        shelf.type = "highshelf";
        shelf.frequency.value = 720;
        shelf.gain.value = colorShelfDb;
        focus.push({ node: shelf, target: shelf.gain.value });
        nodes.push(shelf);
        oscillator.connect(shelf).connect(level);
      } else oscillator.connect(level);
      // Bend all five voices together, leaving detune for the breathing cycle.
      const pitch = () => choirPitch(degree, degree <= 0 || degree === 4) * 2 ** (-colorBend / 12);
      oscillator.frequency.value = pitch() * pitchRatio;
      level.gain.value = degree < 0 ? 0.08 : 0.15 / chord.length;
      place.pan.value = pan;
      level.connect(place).connect(skin[0]!);
      oscillator.start(now);
      nodes.push(oscillator, level, place);
      return { oscillator, pitch };
    };
    const notes = chord.map((degree, index) => start(degree, (index / (chord.length - 1) - 0.5) * 0.5));
    const mass = start(-7, 0);
    functionSwimVoices = {
      oscillators: [...notes, mass],
      focus,
      skin,
      output,
      nodes,
    };
  }

  function stopFunctionSwimVoices() {
    const voices = functionSwimVoices;
    functionSwimVoices = undefined;
    if (!voices || !audioContext) return;
    const now = audioContext.currentTime;
    voices.output.gain.cancelScheduledValues(now);
    voices.output.gain.setTargetAtTime(0, now, 0.06);
    for (const { oscillator } of voices.oscillators) {
      try {
        oscillator.stop(now + 0.45);
      } catch {
        // Already stopped.
      }
    }
    window.setTimeout(() => {
      for (const node of voices.nodes) node.disconnect();
    }, 600);
  }

  // Color breathes twice per phrase. The softer swell drifts by one subdivision.
  const constructCycleSeconds = beatSeconds * 12;
  const colorPeriod = constructCycleSeconds / 2;
  function colorPhrase() {
    const drift = (Math.floor(Math.random() * 3) - 1) * subdivisionMilliseconds / 1000;
    return [{ at: 0, strength: 1 }, { at: colorPeriod + drift, strength: 0.68 }];
  }
  let colorAttacks = colorPhrase();
  let constructSweepAt = -Infinity;

  function sweepClock() {
    return audioContext?.currentTime ?? performance.now() / 1_000;
  }

  // Keep upper partials audible between swells without raising the peak.
  const FLUID_REST = 1200; // Hz
  function colorFlash(since: number, attacks = colorAttacks) {
    for (const { at, strength } of attacks) {
      // One beat up, four down, one at rest. The bend and glow share this clock.
      const t = (since - at) / beatSeconds;
      if (t < 0 || t >= 5) continue;
      const phase = t < 1 ? t : 1 + (t - 1) / 4;
      const swell = strength * Math.sin(Math.PI * phase / 2) ** 2;
      const cents = -9 * swell * Math.cos(3 * Math.PI * t / 5);
      return { swell, cents };
    }
    return { swell: 0, cents: 0 };
  }

  // Refresh the phrasing every twelve beats.
  const humStartsOn = (tick: number) => (tick - 1) % 48 === 0;

  function startConstructSweep() {
    colorAttacks = colorPhrase();
    constructSweepAt = sweepClock() + 0.01;
    singConstructSweep();
  }

  // Schedules the running cycle on the voices, from now on: all of it on its
  // downbeat, or what is left of it when the voices only start part way.
  function singConstructSweep() {
    const voices = functionSwimVoices;
    if (!voices || !audioContext) return;
    const at = Math.max(constructSweepAt, audioContext.currentTime);
    const begun = at - constructSweepAt;
    // One set of curves, ending just before the next cycle.
    const duration = constructCycleSeconds - 0.05 - begun;
    if (!(duration > 0.1 && duration < constructCycleSeconds)) return;
    const points = Math.ceil(duration / 0.005) + 1;
    const opening = new Float32Array(points);
    const bend = new Float32Array(points);
    const firstAttack = colorAttacks.slice(0, 1);
    const depth = graphSpace * 0.45;
    for (let index = 0; index < points; index += 1) {
      const since = begun + (index / (points - 1)) * duration;
      const { swell, cents } = colorFlash(since);
      // In the graph, stretch the first breath over the whole phrase.
      // Blend envelopes, not clocks, so the second attack fades in place.
      const slow = colorFlash(since / 2, firstAttack);
      const lift = swell * (1 - graphSpace) + slow.swell * depth;
      bend[index] = cents * (1 - graphSpace) + slow.cents * depth;
      opening[index] = FLUID_REST * 2 ** (0.46 * lift);
    }
    for (const filter of voices.skin) setCurveSafely(filter.frequency, opening, at, duration);
    for (const { oscillator } of voices.oscillators) setCurveSafely(oscillator.detune, bend, at, duration);
  }

  function setCurveSafely(
    parameter: AudioParam,
    curve: Float32Array,
    from: number,
    duration: number,
  ) {
    try {
      // A late beat can start before the last cycle's curve has ended; that
      // curve gives way, or the new strum would be refused and silent.
      parameter.cancelScheduledValues(from);
      parameter.setValueCurveAtTime(curve, from, duration);
    } catch {
      // Still refused: the voices keep what they have for this cycle.
    }
  }

  // The synth follows the key, with this time constant.
  function retuneHeld(timeConstant: number) {
    const voices = functionSwimVoices;
    if (!voices || !audioContext) return;
    const now = audioContext.currentTime;
    for (const { oscillator, pitch } of voices.oscillators) {
      oscillator.frequency.setTargetAtTime(pitch() * pitchRatioFor("forms"), now, timeConstant);
    }
  }

  // Whether the figures or any code piece is on (or near) the screen. Only
  // then does the swim run every frame and write the highlights into the
  // page's state; otherwise it runs once per scroll frame, for Color's
  // line EQ alone, and nothing on the page re-renders.
  let swimShown = false;
  let swimRunning = false;
  function scheduleFunctionSwim() {
    if (functionSwimFrame === undefined) {
      functionSwimFrame = perfFrame("figures+code/swim", updateFunctionSwim);
    }
  }
  function updateFunctionSwim() {
    functionSwimFrame = undefined;
    updatePercussionEQ();
    if (swimShown && swimRunning) scheduleFunctionSwim();
    // The highlights' clock: the audio time being heard right now.
    if (swimShown) {
      highlightNow = audioContext
        ? audioContext.currentTime - (audioContext.outputLatency || audioContext.baseLatency || 0)
        : performance.now() / 1_000;
    }
    // Ease the highlighted path between the original call's beats.
    if (playing && swimShown && !perfOff("code")) {
      const elapsed = Math.max(0, highlightNow - functionClockAt);
      const frame = functionFrame(functionView.example, functionClock + elapsed * 1_000 / subdivisionMilliseconds);
      functionPathFade = frame.example.value === functionView.example.value ? frame.pathFade : 0;
    }
    // Color's highlights use the same attack schedule as the voices.
    if (playing && swimShown && Number.isFinite(constructSweepAt)) {
      colorTime = Math.max(0, highlightNow - constructSweepAt);
    }
    if (!functionSwimVoices || !audioContext) return;
    const now = audioContext.currentTime;
    // Reveal only the upper harmonics of the line in focus. No boost, even
    // when the line sits exactly at the viewport center.
    const lines = places.get("constructToday")?.querySelectorAll(".codeLine");
    functionSwimVoices.focus.forEach((focus, index) => {
      const rect = lines?.[index + 1]?.getBoundingClientRect();
      if (!rect?.height) return;
      const distance = (rect.top + rect.height / 2 - innerHeight / 2) / rect.height;
      const target = colorShelfDb * (1 - Math.exp(-0.5 * distance * distance));
      if (Math.abs(target - focus.target) < 0.05) return;
      focus.target = target;
      focus.node.gain.setTargetAtTime(target, now, 0.16);
    });
  }




  function playTriangleKnock(
    beat: number,
    volumeScale: number,
    pan: number,
  ) {
    if (!audioEnabled || !audioContext || volumeScale <= 0.01) return;
    const destination = voiceOutput("triangle");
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
    bodyGain.gain.linearRampToValueAtTime(0.36 * volumeScale, now + 0.005);
    bodyGain.gain.exponentialRampToValueAtTime(0.0001, now + 0.062);
    knockGain.gain.setValueAtTime(0.0001, now);
    knockGain.gain.linearRampToValueAtTime(0.13 * volumeScale, now + 0.004);
    knockGain.gain.exponentialRampToValueAtTime(0.0001, now + 0.038);
    stereo.pan.setValueAtTime(Math.max(-1, Math.min(1, pan)), now);

    bodyGain.connect(stereo);
    knockGain.connect(stereo);
    // As the map opens, return the wood to the score's room instead of
    // stacking its 390 Hz filter with the graph's own distance treatment.
    // Stay on that path through Mandelbrot so the choir takes over cleanly.
    const room = graphZoom > 0 ? voiceOutput("forms") : undefined;
    if (!room) {
      stereo.connect(destination);
    } else if (graphZoom >= 1) {
      stereo.connect(room);
    } else {
      const low = audioContext.createGain();
      const resonant = audioContext.createGain();
      low.gain.value = 1 - graphZoom;
      resonant.gain.value = graphZoom;
      stereo.connect(low).connect(destination);
      stereo.connect(resonant).connect(room);
    }
    strike.connect(bodyFilter).connect(bodyGain);
    strike.connect(knockFilter).connect(knockGain);
    strike.start(now);
    strike.stop(now + 0.065);
  }

  // Its four hits are not one strength either: strong, light, medium, light.
  const SQUARE_ACCENTS = [1, 0.6, 0.78, 0.55];
  function pulsePentacle(hit: number) {
    const point = pentacleStroke[hit];
    squareBeat = point;
    const pan = ((pentaclePoints[point].x - 160) / 100) * 0.14;
    playMemberHiss(SQUARE_ACCENTS[hit % 4], pan);
  }

  function pulseSquare(beat: number) {
    squareBeat = beat;
    const pan = squareBeatPan[beat % squareBeatPan.length] ?? 0;
    playMemberHiss(SQUARE_ACCENTS[beat % 4], pan);
  }

  // One downbeat per triangle turn: travel to Value, then hold until Identity.
  const triangleLoopTicks = 3 * triangleEdgeTicks;
  const lineTicks = triangleLoopTicks / 2;
  const openingLine = [1, 0, 2, 0] as const;
  const returningLine = [1, 2, 0, 1, 1, 2, 0, 0] as const;
  let returningLineStart: number | undefined;
  const currentLine = () => thingLayerPresence < 1 ? openingLine : returningLine;
  const lineSeconds = subdivisionMilliseconds * lineTicks / 1_000;

  function triangleTurns(now: number) {
    if (!rhythmTick) return 0;
    // Interpolate the same transport ticks that trigger the notes.
    const fraction = Math.max(0, Math.min(1, 1 - (nextStepAt - now) / subdivisionMilliseconds));
    return (rhythmTick - 1 + fraction) / triangleLoopTicks;
  }

  const LINE_OCTAVE = 0.22; // the octave's level, of the note's
  function pulseLine(beat: number) {
    const linePhrase = currentLine();
    const slot = beat % linePhrase.length;
    const note = linePhrase[slot];
    if (!note) return;
    const side = note === 1 ? "identity" : "value";
    const echo = note === linePhrase[slot - 1];
    const panStart = identityValuePan[side];
    const frequency = keyed(side === "identity" ? 82.4069 : 55, { drone: true }) * pitchRatioFor("identity");
    const volume = 0.03 * figurePeakLevel * layerEntry("line");
    // The note, and its octave quietly over it: at 55 and 82 Hz a phone's
    // speaker plays nothing of the note itself, and the hits were left alone.
    for (const [ratio, level] of [[1, 0.85], [2, LINE_OCTAVE]] as const) {
      playTone(
        "identity",
        frequency * ratio,
        "sine",
        volume * level * (echo ? 0.6 : 1),
        lineSeconds,
        panStart,
        linePhrase === openingLine || linePhrase[slot + 1] === 2 ? identityValuePan.value : panStart,
      );
    }
  }

  function playStep() {
    if (!playing) return;

    const now = performance.now();
    if (nextStepAt < now - subdivisionMilliseconds) {
      nextStepAt = now;
    }

    step = (step + 1) % triangleLoopTicks;
    rhythmTick += 1;
    // The walk (black hole section) moves on step boundaries.
    walkTick();
    const onsetAllowed = walkOnsetAllowed(Math.floor((rhythmTick - 1) / 4));
    soundManager?.publishRhythmBeat?.({
      step,
      tick: rhythmTick,
      audioTime: audioContext?.currentTime,
    });

    // Three accents divide the shared 12-step cycle into groups of four.
    if (step % triangleEdgeTicks === 0 && onsetAllowed) pulseTriangle(step / triangleEdgeTicks);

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

    const start = thingLayerPresence < 1 ? undefined : returningLineStart;
    const lineTick = rhythmTick - 1 - (start ?? 0);
    if (lineTick % lineTicks === 0 && (start === undefined || lineTick > 0) && returnLevel("identity") > 0) {
      pulseLine(lineTick / lineTicks);
    }

    if (rhythmTick % enumTicks === 1 + enumTicks / 2 && onsetAllowed) pulseEnumSplit();
    stepFunction();

    // The construct: one member per triangle beat, then rest. It hums once
    // per cycle, on the downbeat where its first member lights.
    if (humStartsOn(rhythmTick)) startConstructSweep();
    stepMacroTracks(rhythmTick);

    nextStepAt += subdivisionMilliseconds;
    loopTimer = window.setTimeout(
      playStep,
      Math.max(0, nextStepAt - now),
    );
  }

  function startRhythm() {
    // The silent animation already owns a timer on first play. Replace it
    // before resetting the clock so it cannot advance the new phrase.
    window.clearTimeout(loopTimer);
    bellIndex = -1;
    bellsLeft = 0;
    playing = true;
    step = -1;
    rhythmTick = 0;
    returningLineStart = undefined;
    functionStartTick = undefined;
    trianglePanPhase = -Math.PI / 2;
    nextStepAt = performance.now();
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
    colorTime = -1;
    stopShaderAnimation();
  }

  const figureChannels = () => [
    [figure("line"), "identity"],
    [figure("triangle"), "forms"],
    [figure("enumToday"), "enums"],
    [figure("square"), "properties"],
  ] as const;

  function setTransportLayerLevel(
    channel: IntroMixChannel,
    level: number,
    timeConstant = 0.2,
  ) {
    transportLayerLevels.set(channel, level);
    if (!audioContext) return;
    const now = audioContext.currentTime;
    for (const bus of channel === "forms" ? ["forms", "hum"] as const : [channel]) {
      if (isPercussion(bus)) continue;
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
    stopFunctionSwimVoices();
    mandelbrot?.stop();
    mandelbrot = undefined;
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
    // Stopping or unmounting invalidates any pending resume.
    if (generation !== transportRestoreGeneration) return;

    trackFigureAudioStates();
    const encountered = figureChannels().filter(([figure]) =>
      figure && figureAudioStates.get(figure)?.phase !== "before"
    );
    for (const [, channel] of figureChannels()) {
      setTransportLayerLevel(channel, encountered.some(([, active]) => active === channel) ? 0 : 1);
    }

    audioEnabled = true;
    soundManager.setEnabled(true);
    if (mandelbrotOutput) mandelbrot = playMandelbrot(audioContext, mandelbrotOutput, pitchRatioFor("identity"));
    mixMandelbrot();
    setEnvironmentScoreTreatment(0.12);
    startFunctionSwimVoices();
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

  // The canvas spans the figures: from the top of the first figure's point
  // (with the gap above it: its list's and its own margin) to the bottom of
  // the last one's, as wide as the first. It lies over them in the page's
  // column, which it is placed in.
  function spanPaths() {
    const canvas = places.get("paths");
    const first = places.get("line")?.closest<HTMLElement>(".pagePoint");
    const last = places.get("square")?.closest<HTMLElement>(".pagePoint");
    const column = canvas?.offsetParent;
    if (!canvas || !first || !last || !column) return;
    const from = first.getBoundingClientRect();
    const to = last.getBoundingClientRect();
    const box = column.getBoundingClientRect();
    const gap = first.parentElement ? parseFloat(getComputedStyle(first.parentElement).rowGap) || 0 : 0;
    const top = from.top - parseFloat(getComputedStyle(first).marginTop) - gap - box.top - column.clientTop;
    canvas.style.left = `${from.left - box.left - column.clientLeft}px`;
    canvas.style.top = `${top}px`;
    canvas.style.width = `${from.width}px`;
    canvas.style.height = `${to.bottom - box.top - column.clientTop - top}px`;
  }

  onMount(() => {
    spanPaths();
    const column = places.get("paths")?.offsetParent;
    const spans = new ResizeObserver(spanPaths);
    for (const element of [column, places.get("line"), places.get("square")]) {
      if (element) spans.observe(element);
    }
    trackFigureAudioStates();
    const stopTrackingLayout = layoutTracker?.observe(
      () => places.get("paths") ?? null,
      trackFigureAudioStates,
    );
    return () => {
      spans.disconnect();
      stopTrackingLayout?.();
    };
  });

  onMount(() => soundManager?.subscribeLayerPresence(
    "mandelbrot",
    (presence) => {
      mandelbrotPresence = presence;
      mixMandelbrot();
      if (audioEnabled) setScoreGain(scoreLevelForEnvironment(), crossfadeSeconds);
    },
  ));

  onMount(() => soundManager?.subscribeLayerPresence?.(
    "environment",
    (presence) => {
      environmentLayerPresence = presence;
      if (audioEnabled) {
        setEnvironmentScoreTreatment(0.9);
        updateIdentityLayer(1.15);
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
    "reentry",
    (presence) => {
      const exitingThing = reentryLayerPresence === 0 && presence > 0;
      reentryLayerPresence = presence;
      updateBusLevels(0.4);
      if (exitingThing && playing && audioEnabled) {
        // Strike now, then count from the nearest subdivision on the shared
        // clock. If that tick is still ahead, don't strike it a second time.
        returningLineStart = rhythmTick - 1 + Number(nextStepAt - performance.now() < subdivisionMilliseconds / 2);
        pulseLine(0);
      }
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
    "pastMembers",
    (presence) => {
      pastMembersPresence = presence;
      updateCabinet();
      updateFarReverb(0.38);
      updateBusLevels(0.4);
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
    const canvas = places.get<HTMLCanvasElement>("paths");
    if (
      !canvas ||
      !places.get("lineTrack") ||
      !places.get("triangleStage")
    ) {
      return;
    }
    const shaderCanvas: HTMLCanvasElement = canvas;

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
    const spaceLocation = context.getUniformLocation(program, "u_space");
    const reducedMotion = window.matchMedia("(prefers-reduced-motion: reduce)");
    let frame = 0;

    const readAccent = () => {
      const colorElement = document.createElement("span");
      colorElement.style.color = "var(--range)";
      colorElement.style.display = "none";
      shaderCanvas.parentElement?.append(colorElement);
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
      const width = Math.max(1, Math.round(shaderCanvas.clientWidth * density));
      const height = Math.max(1, Math.round(shaderCanvas.clientHeight * density));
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
      const rootRect = layoutTracker?.locate(shaderCanvas).rect
        ?? shaderCanvas.getBoundingClientRect();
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

    // A figure's labels, one for each corner in the order the light passes
    // them, `position` corners round; none is lit while it does not run.
    const lightLabels = (stage: HTMLElement, position: number | undefined) => {
      const labels = stage.querySelectorAll<SVGTextElement>("text");
      labels.forEach((label, corner) => {
        const lit = position === undefined ? "0" : cornerLight(position, corner, labels.length).toFixed(2);
        if (label.style.getPropertyValue("--lit") !== lit) label.style.setProperty("--lit", lit);
      });
    };

    const render = (now: number) => {
      const identityTrack = places.get("lineTrack");
      const triangleStage = places.get("triangleStage");
      const squareStage = places.get("squareStage");
      if (
        !shaderCanvas.isConnected ||
        !identityTrack ||
        !triangleStage ||
        !squareStage
      ) {
        frame = 0;
        return;
      }

      const density = resize();

      context.useProgram(program);
      context.bindBuffer(context.ARRAY_BUFFER, positionBuffer);
      context.enableVertexAttribArray(positionLocation);
      context.vertexAttribPointer(positionLocation, 2, context.FLOAT, false, 0, 0);
      context.uniform3f(accentLocation, accent[0], accent[1], accent[2]);
      {
        const rootRect = layoutTracker?.locate(shaderCanvas).rect
          ?? shaderCanvas.getBoundingClientRect();
        context.uniform3f(
          spaceLocation,
          (spaceCircle.x - rootRect.left) * density,
          (rootRect.bottom - spaceCircle.y) * density,
          spaceCircle.radius * density,
        );
      }
      context.enable(context.SCISSOR_TEST);
      context.scissor(0, 0, shaderCanvas.width, shaderCanvas.height);
      context.clearColor(0, 0, 0, 0);
      context.clear(context.COLOR_BUFFER_BIT);

      const turns = triangleTurns(now);
      drawTarget(identityTrack, 0, Math.min(1, turns % 2), density);
      drawTarget(triangleStage, 1, turns, density);
      drawTarget(squareStage, members === "pentacle" ? 3 : 2, turns * beatSeconds * 3, density);
      const running = playing && !reducedMotion.matches;
      lightLabels(triangleStage, running ? turns * 3 : undefined);
      lightLabels(squareStage, running ? turns * triangleLoopTicks / 3 : undefined);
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
      redraw();
    };
    stopShaderAnimation = redraw;

    const observer = new ResizeObserver(redraw);
    observer.observe(shaderCanvas);
    const shownObserver = new IntersectionObserver(
      ([entry]) => {
        const shown = entry?.isIntersecting ?? false;
        if (shown !== shaderShown) {
          shaderShown = shown;
          if (shown) redraw();
        }
      },
      { rootMargin: "0px" },
    );
    shownObserver.observe(shaderCanvas);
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
    // The song has no button here: #graph is its switch.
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
    // The canvas covers the figures.
    const paths = places.get("paths");
    if (paths) swimObserver.observe(paths);
    // Keep the code highlights running below the geometry canvas.
    const observePieces = setTimeout(() => {
      for (const name of ["thing", "enumToday", "constructToday", "functionToday"] as const) {
        const piece = places.get(name)?.querySelector(".codePiece");
        if (piece) swimObserver.observe(piece);
      }
    }, 0);
    const onSwimScroll = () => {
      if (swimRunning || percussionEQ.size) scheduleFunctionSwim();
    };
    const unfollowScroll = pageScroll.subscribe(onSwimScroll);
    if (swimRunning) scheduleFunctionSwim();
    // The chord is always sounding, including on the downbeat.
    const unsubscribeKey = onSongKeyChange(() => retuneHeld(0.16));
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
      unfollowScroll();
      stopFunctionSwimVoices();
      stopRhythm();
    };
  });

  onDestroy(() => {
    transportRestoreGeneration += 1;
    mandelbrot?.stop();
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
    percussionEQ.clear();
    percussionRoom?.dispose();
    rhythmPan?.dispose();
    rhythmPan = undefined;
    scoreGain?.disconnect();
    scoreReturn?.disconnect();
    graphShelf?.disconnect();
    graphDrops?.disconnect();
    mandelbrotOutput?.disconnect();
    scoreMidCut?.disconnect();
    scoreEnvironmentFilter?.disconnect();
    masterGain?.disconnect();
    masterDryGain?.disconnect();
    masterReverbCenter?.disconnect();
    masterReverb?.disconnect();
    masterReverbWet?.disconnect();
    enumReverbSend?.disconnect();
    masterLimiter?.disconnect();
    directOutput?.disconnect();
    cabinetOutput?.disconnect();
    audioRoute?.dispose();
    audioRoute = undefined;
  });

  return {
    // The members figure's shape.
    members,
    // Whether the clock is running (the light on the figures runs with it).
    get playing() {
      return playing;
    },
    get step() {
      return step;
    },
    followMandelbrot,
    setGraphSpace(space: number) {
      graphZoom = space;
      syncGraphSpace();
    },
    setGraphRelease(progress: number) {
      graphRelease = smoothRange(0, 1, progress);
      syncGraphSpace();
    },
    setMacroRise(rise: number, bend: number) {
      if (colorBend !== bend) {
        colorBend = bend;
        retuneHeld(0.012); // Smooth between scroll frames without trailing the lift.
      }
      if (macroRise === rise) return;
      macroRise = rise;
      updateCabinet(false, 0.045);
      updateRoom();
    },
    // The returning triangle follows the same clock as the opening shader.
    trianglePhase(now: number) {
      return (triangleTurns(now) % 1) * 3;
    },
    get triangleBeat() {
      return triangleBeat;
    },
    // The member last struck: the square's (or the pentagon's) lit label.
    get squareBeat() {
      return squareBeat;
    },
    get enumCodeLines() {
      return enumCodeLines;
    },
    get constructCodeLines() {
      return constructCodeLines;
    },
    get functionCodeLines() {
      return functionCodeLines;
    },
    get functionCallTokens() {
      return functionCallTokens;
    },
    get functionSwim() {
      return functionSwim;
    },
  };
}
