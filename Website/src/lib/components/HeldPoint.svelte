<script lang="ts">
  import { frame as perfFrame } from "$lib/local-perf";
  import { pageScroll } from "sveltely";
  import Point, { type PointSpace } from "$lib/components/Point.svelte";
  import { getContext, onMount } from "svelte";
  import CodePiece from "$lib/components/CodePiece.svelte";
  import { highlightPiece } from "$lib/range-highlight";
  import { thingWindow } from "$lib/intro/color-drift";
  import { getIntroduction } from "$lib/intro/introduction";
  import {
    RANGE_SOUND_MANAGER_CONTEXT,
    type RangeSoundManager,
    type RangeSoundRoute,
  } from "$lib/audio/sound-manager";

  // A continuous sub-bass, independent of the song's key and beat.
  const droneHz = 38;
  const droneLevel = 0.0003;

  // The page places the dot and Thing as two points: `dot` and `thing` are
  // their spacing parameters.
  let {
    dot = {},
    thing = {},
  }: { dot?: PointSpace; thing?: PointSpace } = $props();

  // In the introduction the dot and Thing's code are in its places.
  const introduction = getIntroduction();
  const places = introduction?.places;
  const song = introduction?.song;

  const soundManager = getContext<RangeSoundManager | undefined>(
    RANGE_SOUND_MANAGER_CONTEXT,
  );

  let element: HTMLElement;
  let pointElement: HTMLElement | undefined = $state();
  let thingElement: HTMLElement | undefined = $state();
  // Everything begins with a name: in the silence only the name is shown.
  const nameLine = [{ indent: 0, tokens: highlightPiece("thing")[0].tokens.filter((token) => token.text.trim() === "Thing") }];
  // What follows a name. When the line returns after Thing, its two notes
  // are a pair's two ends: Identity opens it and Value closes it, one pair
  // after another. The name and the room for its pair are centred together
  // from the beginning, so nothing moves when a pair arrives. Braces stand a
  // space after the name; the others are written against it.
  const PAIRS = [
    { open: "{", close: "}", apart: true },
    { open: "<", close: ">", apart: false },
    { open: "(", close: ")", apart: false },
  ];
  let reduced = $state(false);
  // Without the song, or without motion, the name stands alone.
  const cycling = $derived(!!song?.playing && !reduced);
  const pair = $derived(song?.linePair.pair ?? -1);
  const active = $derived(pair < 0 ? -1 : pair % PAIRS.length);
  const closed = $derived(song?.linePair.closed ?? false);
  let visible = $state(false);

  onMount(() => {
    const motion = matchMedia("(prefers-reduced-motion: reduce)");
    const followMotion = () => { reduced = motion.matches; };
    followMotion();
    motion.addEventListener("change", followMotion);
    return () => motion.removeEventListener("change", followMotion);
  });

  onMount(() => {
    let route: RangeSoundRoute | undefined;
    let drone: OscillatorNode | undefined;
    let volume: GainNode | undefined;

    // Hold through the dots, then roll off in dB. A sine has no upper
    // partials to filter, so shape its amplitude without a resonant tail.
    function envelope(near: number, thing: number) {
      if (thing === 0) return near;
      const t = Math.max(0, (thing - 0.35) / 0.65);
      const fade = t * t * (3 - 2 * t);
      return (1 - fade) * 2 ** (-5 * fade);
    }

    function followDrone(near: number, thing: number) {
      const level = soundManager?.isEnabled() ? droneLevel * envelope(near, thing) : 0;
      if (!volume) {
        if (!level) return;
        route = soundManager?.register("held-point", 1);
        if (!route) return;
        const context = route.audioContext;
        volume = context.createGain();
        volume.gain.value = 0;
        drone = context.createOscillator();
        drone.type = "sine";
        drone.frequency.value = droneHz;
        // The shelf reaches half its cut at the fundamental and approaches
        // -3 dB below it. Keep this gentle roll-off local to the drone.
        const shelf = context.createBiquadFilter();
        shelf.type = "lowshelf";
        shelf.frequency.value = droneHz;
        shelf.gain.value = -3;
        drone.connect(shelf).connect(volume).connect(route.input);
        // Never restart on scroll or reversal: even in silence phase advances.
        drone.start();
      }
      volume.gain.setTargetAtTime(level, volume.context.currentTime, 0.12);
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

    // Measure the interval between the two code centres, not a fixed
    // number of screens: Direction and the text above it can reflow.
    let lastReentry = -1;
    function reentryPresence() {
      if (!thingElement) return 0;
      const thing = thingElement.getBoundingClientRect();
      const start = thing.top + thing.height / 2;
      const middle = window.innerHeight / 2;
      if (start >= middle) return 0;
      const color = places?.get("constructToday")?.getBoundingClientRect();
      if (!color) return 0;
      const end = color.top + color.height / 2;
      return end <= middle ? 1 : (middle - start) / (end - start);
    }

    function followCollapse() {
      const presence = collapsePresence();
      if (presence !== lastCollapse && (Math.abs(presence - lastCollapse) > 0.004 || presence === 0 || presence === 1)) {
        lastCollapse = presence;
        soundManager?.setLayerPresence?.("collapse", presence);
      }
      const bounds = thingElement?.getBoundingClientRect();
      soundManager?.setLayerPresence?.("thingWindow",
        bounds ? thingWindow(bounds.top, bounds.bottom, window.innerHeight) : 0);
      const thing = thingPresence();
      followDrone(proximity(), thing);
      if (thing !== lastThing && (Math.abs(thing - lastThing) > 0.004 || thing === 0 || thing === 1)) {
        lastThing = thing;
        soundManager?.setLayerPresence?.("thing", thing);
      }
      const reentry = reentryPresence();
      if (reentry !== lastReentry && (lastReentry === 0 || Math.abs(reentry - lastReentry) > 0.004 || reentry === 0 || reentry === 1)) {
        lastReentry = reentry;
        soundManager?.setLayerPresence?.("reentry", reentry);
      }
    }

    // Keep following the interval even if neither endpoint is visible.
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
      if (near || (lastReentry > 0 && lastReentry < 1)) schedule();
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
    const color = places?.get("constructToday");
    if (color) nearObserver.observe(color);
    const unfollowSound = soundManager?.subscribe(schedule);
    const unfollowScroll = pageScroll.subscribe(onScroll);
    window.addEventListener("resize", schedule);
    schedule();

    return () => {
      cancelAnimationFrame(collapseFrame);
      nearObserver.disconnect();
      unfollowScroll();
      unfollowSound?.();
      drone?.stop();
      drone?.disconnect();
      volume?.disconnect();
      window.removeEventListener("resize", schedule);
      soundManager?.setLayerPresence?.("collapse", 0);
      soundManager?.setLayerPresence?.("thingWindow", 0);
      soundManager?.setLayerPresence?.("thing", 0);
      soundManager?.setLayerPresence?.("reentry", 0);
      observer.disconnect();
      route?.dispose();
    };
  });
</script>

<Point {...dot}>
  <div class="dotTrack">
    <figure class="heldPoint" class:visible bind:this={element} {@attach places?.at("dot")}>
      <span class="glow" aria-hidden="true"></span>
      <span class="point" aria-hidden="true" bind:this={pointElement}></span>
    </figure>
  </div>
</Point>
<Point {...thing}>
  <div class="thing">
    <div class="named">
      <div bind:this={thingElement} {@attach places?.at("thing")}>
        <CodePiece lines={nameLine} plain label="Thing, a name" />
      </div>
      <!-- Always there, so the ball of space can make room for them. -->
      <span class="pairs" aria-hidden="true" {@attach places?.at("thingPairs")}>
        {#each PAIRS as each, index}
          <span class="pair" class:apart={each.apart} class:on={cycling && active === index} class:closed>
            <span class="open">{each.open}</span><span class="close">{each.close}</span>
          </span>
        {/each}
      </span>
    </div>
  </div>
</Point>

<style>
  /* The dots travel with the page, centred in one viewport of space. */
  .dotTrack {
    --dot-height: var(--intro-height, 100dvh);
    display: grid;
    align-items: center;
    height: var(--dot-height);
  }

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
    height: var(--dot-height);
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

  /* One screen, the name and the room for its pair in the middle of it. The page draws its sentence about them up into the lower half
     (--thing-text-below, the page's). */
  .thing {
    display: grid;
    place-items: center;
    min-height: 100vh;
  }

  .named {
    display: flex;
    align-items: center;
  }

  /* The code piece's own face and size (CodePiece.svelte, at its default size). */
  .pairs {
    display: grid;
    font-family: var(--font-geist-mono), monospace;
    font-size: max(13px, calc(clamp(24px, min(4.4vw, 7.2svh), 68px) * 0.75));
    font-weight: 500;
    line-height: 1.15;
    color: var(--ink);
  }

  .pair {
    grid-area: 1 / 1;
    display: flex;
    gap: 0.45em;
  }

  .pair.apart {
    padding-left: 0.5em;
  }

  /* Struck, a mark is there at once, and gone at once on the next pair. */
  .pair span {
    visibility: hidden;
  }

  .pair.on .open,
  .pair.on.closed .close {
    visibility: visible;
  }
</style>
