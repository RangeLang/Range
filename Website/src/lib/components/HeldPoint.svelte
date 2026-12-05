<script lang="ts">
  import { frame as perfFrame } from "$lib/local-perf";
  import { pageScroll } from "$lib/layout/page-scroll";
  import { keyed } from "$lib/audio/song-key";
  import Point, { type PointSpace } from "$lib/components/Point.svelte";
  import { getContext, onMount } from "svelte";
  import CodePiece from "$lib/components/CodePiece.svelte";
  import { highlightPiece } from "$lib/range-highlight";
  import { getIntroduction } from "$lib/intro/introduction";
  import {
    RANGE_SOUND_MANAGER_CONTEXT,
    type RangeSoundManager,
    type RangeSoundRoute,
  } from "$lib/audio/sound-manager";

  // Everything has collapsed into one point. The first song is gone by the
  // time the dot is centred; then, once, one very low, very quiet A sounds,
  // almost all of it in a long reverb so it reads as distant, and dies away
  // to silence. The space after it is real quiet until the today's pieces
  // bring in their own tracks below Thing.

  // The level of that one low note. 0 turns it off.
  const COLLAPSE_NOTE_LEVEL = 0.014;
  const COLLAPSE_NOTE_FREQUENCY = 55; // A1

  // The page places the dot and Thing as two points: `dot` and `thing` are
  // their spacing parameters.
  let {
    dot = {},
    thing = {},
  }: { dot?: PointSpace; thing?: PointSpace } = $props();

  // In the introduction the dot and Thing's code are in its places.
  const places = getIntroduction()?.places;

  const soundManager = getContext<RangeSoundManager | undefined>(
    RANGE_SOUND_MANAGER_CONTEXT,
  );

  let element: HTMLElement;
  let pointElement: HTMLElement | undefined = $state();
  let thingElement: HTMLElement | undefined = $state();
  // The newest shape, in current Range: a bare name with braces declares it.
  const thingLines = highlightPiece("thing");
  let visible = $state(false);

  onMount(() => {
    let route: RangeSoundRoute | undefined;
    let reverb: ConvolverNode | undefined;

    // A long, dark impulse: noise decaying over about five seconds.
    function longReverb(context: AudioContext) {
      const seconds = 5;
      const length = Math.round(context.sampleRate * seconds);
      const buffer = context.createBuffer(2, length, context.sampleRate);
      for (let channel = 0; channel < 2; channel += 1) {
        const samples = buffer.getChannelData(channel);
        let seed = 0x1f2e3d4c + channel * 7919;
        for (let index = 0; index < length; index += 1) {
          seed = (seed * 1664525 + 1013904223) >>> 0;
          const noise = seed / 2147483648 - 1;
          samples[index] = noise * Math.pow(1 - index / length, 3.2);
        }
      }
      const convolver = context.createConvolver();
      convolver.buffer = buffer;
      return convolver;
    }

    async function soundCollapseNote() {
      if (COLLAPSE_NOTE_LEVEL <= 0 || !soundManager?.isEnabled()) return;
      await soundManager.resume();
      route ??= soundManager.register("held-point", 1);
      if (!route) return;
      const context = route.audioContext;
      if (!reverb) {
        reverb = longReverb(context);
        reverb.connect(route.input);
      }
      const at = context.currentTime + 0.01;
      const oscillator = context.createOscillator();
      const shape = context.createGain();
      const dry = context.createGain();
      const wet = context.createGain();
      oscillator.type = "sine";
      oscillator.frequency.value = keyed(COLLAPSE_NOTE_FREQUENCY, { drone: true });
      shape.gain.value = 0;
      shape.gain.setValueAtTime(0, at);
      shape.gain.linearRampToValueAtTime(COLLAPSE_NOTE_LEVEL, at + 0.6);
      shape.gain.exponentialRampToValueAtTime(0.0001, at + 4);
      dry.gain.value = 0.12;
      wet.gain.value = 0.9;
      oscillator.connect(shape);
      shape.connect(dry).connect(route.input);
      shape.connect(wet).connect(reverb);
      oscillator.start(at);
      oscillator.stop(at + 4.1);
      oscillator.onended = () => {
        shape.disconnect();
        dry.disconnect();
        wet.disconnect();
      };
    }

    // How close the dot is to the middle of the screen, 0 to 1.
    function proximity() {
      const rect = (pointElement ?? element).getBoundingClientRect();
      const viewportHeight = window.innerHeight;
      if (rect.bottom <= 0 || rect.top >= viewportHeight) return 0;
      const offset = Math.abs(rect.top + rect.height / 2 - viewportHeight / 2);
      const linear = Math.max(0, 1 - offset / (viewportHeight / 2 + rect.height / 2));
      return linear * linear * (3 - 2 * linear);
    }

    const observer = new IntersectionObserver(
      ([entry]) => {
        visible = entry.isIntersecting;
      },
      { threshold: 0 },
    );
    observer.observe(element);

    // The note sounds once each time the dot reaches the centre; it re-arms
    // only after the dot has moved well away.
    let noteArmed = true;

    // The collapse: as the point nears the middle of the screen, every layer
    // the song has built folds into its one note and the space turns airy,
    // like the graph at the top. Scrolling back up brings the song back.
    let collapseFrame = 0;
    let lastCollapse = -1;
    function collapsePresence() {
      if (!pointElement) return proximity();
      const viewportHeight = window.innerHeight;
      const dot = pointElement.getBoundingClientRect();
      const dotCenter = dot.top + dot.height / 2;
      // Arriving: fold in as the dot approaches, completely by the time it
      // is centred.
      if (dotCenter > viewportHeight / 2) {
        const linear = Math.max(0, 1 - (dotCenter - viewportHeight / 2) / (viewportHeight * 0.55));
        return linear * linear * (3 - 2 * linear);
      }
      // Past the dot: stay airy until the Thing piece leaves the screen.
      const thing = thingElement?.getBoundingClientRect();
      if (!thing) return 1;
      if (thing.bottom <= 0) return 0;
      return Math.min(1, thing.bottom / (viewportHeight * 0.4));
    }

    // From the dot down to Thing: 0 while the dot is at or below the middle
    // of the screen, 1 once Thing's centre has reached it. The triangle's
    // sound fades out along it (the song, $lib/intro/song.svelte.ts).
    let lastThing = -1;
    function thingPresence() {
      if (!pointElement || !thingElement) return 0;
      const middle = window.innerHeight / 2;
      const dot = pointElement.getBoundingClientRect();
      const thing = thingElement.getBoundingClientRect();
      const dotCenter = dot.top + dot.height / 2;
      const span = thing.top + thing.height / 2 - dotCenter;
      if (span <= 0) return 0;
      return Math.max(0, Math.min(1, (middle - dotCenter) / span));
    }

    // Below Thing the song comes back a layer at a time (the song):
    // 0 with Thing centred, 1 this many window heights of scroll further.
    const REENTRY_OVER = 1.2;
    let lastReentry = -1;
    function reentryPresence() {
      if (!thingElement) return 0;
      const thing = thingElement.getBoundingClientRect();
      const below = window.innerHeight / 2 - (thing.top + thing.height / 2);
      return Math.max(0, Math.min(1, below / (window.innerHeight * REENTRY_OVER)));
    }

    function followCollapse() {
      const near = proximity();
      if (noteArmed && near > 0.92) {
        noteArmed = false;
        void soundCollapseNote();
      } else if (!noteArmed && near < 0.3) {
        noteArmed = true;
      }
      const presence = collapsePresence();
      if (presence !== lastCollapse && (Math.abs(presence - lastCollapse) > 0.004 || presence === 0 || presence === 1)) {
        lastCollapse = presence;
        soundManager?.setLayerPresence?.("collapse", presence);
      }
      const thing = thingPresence();
      if (thing !== lastThing && (Math.abs(thing - lastThing) > 0.004 || thing === 0 || thing === 1)) {
        lastThing = thing;
        soundManager?.setLayerPresence?.("thing", thing);
      }
      const reentry = reentryPresence();
      if (reentry !== lastReentry && (Math.abs(reentry - lastReentry) > 0.004 || reentry === 0 || reentry === 1)) {
        lastReentry = reentry;
        soundManager?.setLayerPresence?.("reentry", reentry);
      }
    }

    // The presences depend only on where the dot and Thing are, so they are
    // followed on scroll and resize (one pass per frame at most), and only
    // while the dot or Thing is within a screen of the window. Leaving that
    // range runs one more pass, so the values settle at their ends instead
    // of stopping mid-fade.
    let near = false;
    const nearOf = new Map<Element, boolean>();
    const schedule = () => {
      if (!collapseFrame) {
        collapseFrame = perfFrame("figures/held", () => {
          collapseFrame = 0;
          followCollapse();
        });
      }
    };
    const onScroll = () => {
      if (near) schedule();
    };
    const nearObserver = new IntersectionObserver(
      (entries) => {
        for (const entry of entries) nearOf.set(entry.target, entry.isIntersecting);
        near = [...nearOf.values()].some(Boolean);
        schedule();
      },
      { root: pageScroll.root, rootMargin: "100% 0px 100% 0px" },
    );
    nearObserver.observe(element);
    if (thingElement) nearObserver.observe(thingElement);
    const unfollowScroll = pageScroll.subscribe(onScroll);
    window.addEventListener("resize", schedule);
    schedule();

    return () => {
      cancelAnimationFrame(collapseFrame);
      nearObserver.disconnect();
      unfollowScroll();
      window.removeEventListener("resize", schedule);
      soundManager?.setLayerPresence?.("collapse", 0);
      soundManager?.setLayerPresence?.("thing", 0);
      soundManager?.setLayerPresence?.("reentry", 0);
      observer.disconnect();
      reverb?.disconnect();
      route?.dispose();
    };
  });
</script>

<Point {...dot}>
  <figure class="heldPoint" class:visible bind:this={element}>
    <span class="glow" aria-hidden="true"></span>
    <span class="point" aria-hidden="true" bind:this={pointElement} {@attach places?.at("dot")}></span>
  </figure>
</Point>
<Point {...thing}>
  <div class="thing">
    <div bind:this={thingElement} {@attach places?.at("thing")}>
      <CodePiece lines={thingLines} plain label="Thing, the newest shape" />
    </div>
  </div>
</Point>

<style>
  /* The quiet before the dot and before Thing are the page's spacing
     parameters on these two points (see the intro page). */
  .heldPoint {
    display: grid;
    justify-items: center;
    margin: 0;
  }

  /* Behind the dot, across the whole window: from a light grey above,
     gradually to white, white round the dot, and gradually to the same grey
     below; outside that, quickly the page's white. It stands still in the
     page. */
  .heldPoint {
    position: relative;
    isolation: isolate;
  }

  .glow {
    /* How far from the dot the page is white again. */
    --reach: 34vh;
    --ease: linear-gradient(
      to bottom,
      rgb(0 0 0 / 0) 0%,
      rgb(0 0 0 / 0.156) 3%,
      rgb(0 0 0 / 0.5) 6%,
      rgb(0 0 0 / 0.844) 9%,
      rgb(0 0 0 / 1) 12%,
      rgb(0 0 0 / 0.957) 16.12%,
      rgb(0 0 0 / 0.844) 20.25%,
      rgb(0 0 0 / 0.684) 24.37%,
      rgb(0 0 0 / 0.5) 28.5%,
      rgb(0 0 0 / 0.316) 32.62%,
      rgb(0 0 0 / 0.156) 36.75%,
      rgb(0 0 0 / 0.043) 40.88%,
      rgb(0 0 0 / 0) 45%,
      rgb(0 0 0 / 0) 55%,
      rgb(0 0 0 / 0.043) 59.12%,
      rgb(0 0 0 / 0.156) 63.25%,
      rgb(0 0 0 / 0.316) 67.38%,
      rgb(0 0 0 / 0.5) 71.5%,
      rgb(0 0 0 / 0.684) 75.62%,
      rgb(0 0 0 / 0.844) 79.75%,
      rgb(0 0 0 / 0.957) 83.88%,
      rgb(0 0 0 / 1) 88%,
      rgb(0 0 0 / 0.844) 91%,
      rgb(0 0 0 / 0.5) 94%,
      rgb(0 0 0 / 0.156) 97%,
      rgb(0 0 0 / 0) 100%
    );
    position: absolute;
    z-index: -1;
    top: 7px;
    left: 50%;
    width: 100vw;
    height: calc(2 * var(--reach));
    transform: translate(-50%, -50%);
    background: color-mix(in oklch, var(--ink), transparent 96.5%);
    -webkit-mask-image: var(--ease);
    mask-image: var(--ease);
    pointer-events: none;
  }

  .point {
    width: 14px;
    height: 14px;
    border-radius: 50%;
    background: var(--ink);
    transform: scale(0.4);
    transition: transform 1.4s cubic-bezier(0.2, 0.8, 0.2, 1);
  }

  .visible .point {
    transform: scale(1);
  }

  /* One screen, shared with the text after it, spread evenly: the same
     space (--thing-gap, the page's) above Thing, between the two, and below
     the text, which lies in the room kept for it at the end of this one
     (--thing-code and --thing-text are the two heights, the page's). */
  .thing {
    box-sizing: border-box;
    display: flex;
    flex-direction: column;
    align-items: center;
    min-height: max(100vh, var(--thing-code, 0px) + var(--thing-text, 0px));
    padding-top: var(--thing-gap, 0px);
  }
</style>
