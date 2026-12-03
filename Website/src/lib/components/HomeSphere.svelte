<script lang="ts" module>
  // Opened once, it stays open while moving between pages.
  let opened = false;
</script>

<script lang="ts">
  // The homepage's ball of space. On a first visit it is alone in the window:
  // one click, and the page appears while the ball, now a dot, floats to the
  // empty space beside the title. It haunts that space: it drifts after the
  // mouse, never out of it, and the nearer it comes to the title's scale the
  // smaller it is. It lies in the page, so it scrolls away with the
  // header. The click is also what lets the browser play sound.
  import { getContext, onMount } from "svelte";
  import { RANGE_SOUND_MANAGER_CONTEXT, type RangeSoundManager } from "$lib/audio/sound-manager";
  import SkyShader from "$lib/components/SkyShader.svelte";

  const STORAGE_KEY = "range:sound-onboarding:v1";
  const OPENING_SIZE = 260; // px, its diameter alone in the window (less in small ones)
  const DOT_SIZE = 56; // px, beside the title
  const NEAR_SIZE = 18; // px, its smallest: right by the title's scale
  const NEAR = 130; // px from there over which it grows to a dot again
  const ROOM = 160; // px beside the title it needs to roam, or it stays on the corner
  const MARGIN = 14; // px it keeps from the edges of its space
  const REVEAL_MS = 1_100;
  const STIFFNESS = 9; // the spring: low is lazier (damped just enough never to overshoot)
  const DAMPING = 2 * Math.sqrt(STIFFNESS);
  const FLOAT = 7; // px it bobs

  const soundManager = getContext<RangeSoundManager | undefined>(RANGE_SOUND_MANAGER_CONTEXT);
  let phase = $state<"waiting" | "opening" | "open">("waiting");
  let base = $state(OPENING_SIZE); // px it is drawn at, its largest
  let sphere: HTMLElement;
  let timer: number | undefined;

  // All in px, from the sphere's containing box.
  const ball = { x: 0, y: 0, size: 0, vx: 0, vy: 0, vsize: 0 };
  const space = { left: 0, right: 0, top: 0, bottom: 0 }; // for its middle
  const origin = { x: 0, y: 0 }; // of that box, in the page
  let nearest = Infinity; // the least x of its middle, at its smallest; Infinity: it stays a dot
  let mouse: { x: number; y: number } | undefined; // in the window

  function measure() {
    const title = document.querySelector(".heroPad")?.getBoundingClientRect();
    const hero = document.querySelector(".landingHero")?.getBoundingClientRect();
    const page = document.querySelector("[data-range-home-page]")?.getBoundingClientRect();
    const box = sphere.offsetParent?.getBoundingClientRect();
    if (!title || !hero || !page || !box) return false;
    origin.x = box.left + window.scrollX;
    origin.y = box.top + window.scrollY;
    base = Math.min(OPENING_SIZE, window.innerWidth * 0.5, window.innerHeight * 0.4);
    const reach = DOT_SIZE / 2 + MARGIN;
    if (page.right - title.right >= ROOM) {
      nearest = title.right - box.left + NEAR_SIZE / 2 + MARGIN;
      space.left = nearest;
      space.right = Math.max(space.left, page.right - box.left - reach);
      space.top = title.top - box.top + reach - MARGIN;
      space.bottom = hero.bottom - box.top - reach;
    } else {
      nearest = Infinity;
      space.left = space.right = Math.min(title.right - DOT_SIZE * 0.4, window.innerWidth - reach) - box.left;
      space.top = space.bottom = title.top - box.top;
    }
    return true;
  }

  const clamp = (value: number, low: number, high: number) => Math.max(low, Math.min(high, value));
  // Where it wants to be.
  function wish() {
    if (phase === "opening") {
      return {
        x: window.scrollX + window.innerWidth / 2 - origin.x,
        y: window.scrollY + window.innerHeight / 2 - origin.y,
        size: base,
      };
    }
    const x = mouse ? mouse.x + window.scrollX - origin.x : (space.left + space.right) / 2;
    const y = mouse ? mouse.y + window.scrollY - origin.y : (space.top * 2 + space.bottom) / 3;
    const at = clamp(x, space.left, space.right);
    const far = clamp((at - nearest) / NEAR, 0, 1);
    const size = nearest === Infinity ? DOT_SIZE : NEAR_SIZE + (DOT_SIZE - NEAR_SIZE) * far * far * (3 - 2 * far);
    return { x: at, y: clamp(y, space.top, space.bottom), size };
  }

  function draw(seconds: number) {
    const still = phase === "opening" ? 0 : FLOAT;
    const x = ball.x + Math.sin(seconds * 0.7) * still * 0.6;
    const y = ball.y + Math.sin(seconds * 1.1) * still;
    sphere.style.transform = `translate(${x.toFixed(2)}px, ${y.toFixed(2)}px) scale(${(ball.size / base).toFixed(4)})`;
  }

  function settle() {
    Object.assign(ball, wish(), { vx: 0, vy: 0, vsize: 0 });
    draw(0);
  }

  function step(seconds: number) {
    const to = wish();
    const steps = Math.max(1, Math.ceil(seconds / 0.008));
    const dt = seconds / steps;
    for (let i = 0; i < steps; i += 1) {
      ball.vx += (STIFFNESS * (to.x - ball.x) - DAMPING * ball.vx) * dt;
      ball.vy += (STIFFNESS * (to.y - ball.y) - DAMPING * ball.vy) * dt;
      ball.vsize += (STIFFNESS * (to.size - ball.size) - DAMPING * ball.vsize) * dt;
      ball.x += ball.vx * dt;
      ball.y += ball.vy * dt;
      ball.size += ball.vsize * dt;
    }
  }

  function show(value: "active" | "revealing" | undefined) {
    if (value) document.documentElement.dataset.rangeOnboarding = value;
    else delete document.documentElement.dataset.rangeOnboarding;
  }

  function open() {
    if (phase !== "opening") return;
    opened = true;
    if (!import.meta.env.DEV) {
      try {
        localStorage.setItem(STORAGE_KEY, "complete");
      } catch {
        // Storage can be unavailable in private windows.
      }
    }
    phase = "open";
    show("revealing");
    measure();
    if (window.matchMedia("(prefers-reduced-motion: reduce)").matches) settle();
    timer = window.setTimeout(() => show(undefined), REVEAL_MS);
    void playOpening();
  }

  // One soft breath, in and out, as long as the ball is on its way.
  async function playOpening() {
    const context = await soundManager?.resume();
    if (!context || !soundManager) return;
    soundManager.setEnabled(true);
    const route = soundManager.register("sound-onboarding", 1);
    if (!route) return;
    const now = context.currentTime;
    const end = now + 3.2;
    const filter = context.createBiquadFilter();
    const breath = context.createGain();
    filter.type = "lowpass";
    filter.Q.value = 0.14;
    filter.frequency.setValueAtTime(240, now);
    filter.frequency.linearRampToValueAtTime(560, now + 0.9);
    filter.frequency.linearRampToValueAtTime(220, end);
    breath.gain.setValueAtTime(0, now);
    breath.gain.linearRampToValueAtTime(0.029, now + 0.7);
    breath.gain.setTargetAtTime(0, now + 0.9, 0.5);
    filter.connect(breath).connect(route.input);
    const voices = ([
      [73.42, "sawtooth", 0.12],
      [110, "sawtooth", 0.08],
      [146.83, "sawtooth", 0.06],
      [220, "sine", 0.01],
    ] as const).map(([frequency, type, level]) => {
      const voice = context.createOscillator();
      const gain = context.createGain();
      voice.type = type;
      voice.frequency.value = frequency;
      gain.gain.value = level;
      voice.connect(gain).connect(filter);
      voice.start(now);
      voice.stop(end);
      return voice;
    });
    voices[0]!.onended = () => route.dispose();
  }

  onMount(() => {
    const skip = import.meta.env.DEV && new URLSearchParams(location.search).get("onboarding") === "skip";
    let before = false;
    try {
      before = !import.meta.env.DEV && localStorage.getItem(STORAGE_KEY) === "complete";
    } catch {
      // As above.
    }
    const first = !(opened || skip || before);
    if (first) show("active");

    const reduced = window.matchMedia("(prefers-reduced-motion: reduce)");
    let frame = 0;
    let last = performance.now();
    const loop = (now: number) => {
      frame = requestAnimationFrame(loop);
      const seconds = clamp((now - last) / 1000, 0, 0.1);
      last = now;
      // Out of sight, it rests.
      if (window.scrollY > origin.y + space.bottom + window.innerHeight * 0.2) return;
      step(seconds);
      draw(now / 1000);
    };
    const remeasure = () => {
      if (measure() && (phase === "opening" || reduced.matches)) settle();
    };
    const observer = new ResizeObserver(remeasure);
    // Coming from another page, the title can be there a moment after this.
    const begin = () => {
      if (!measure()) {
        frame = requestAnimationFrame(begin);
        return;
      }
      phase = first ? "opening" : "open";
      settle();
      for (const element of document.querySelectorAll(".heroPad, [data-range-home-page]")) observer.observe(element);
      if (!reduced.matches) frame = requestAnimationFrame(loop);
    };
    begin();

    const onMove = (event: PointerEvent) => {
      if (event.pointerType === "mouse") mouse = { x: event.clientX, y: event.clientY };
    };
    const onLeave = () => (mouse = undefined);
    if (!reduced.matches) window.addEventListener("pointermove", onMove, { passive: true });
    document.documentElement.addEventListener("pointerleave", onLeave);
    window.addEventListener("resize", remeasure);
    return () => {
      window.clearTimeout(timer);
      cancelAnimationFrame(frame);
      observer.disconnect();
      window.removeEventListener("pointermove", onMove);
      document.documentElement.removeEventListener("pointerleave", onLeave);
      window.removeEventListener("resize", remeasure);
      show(undefined);
    };
  });
</script>

<div
  class="homeSphere {phase}"
  style:--base={`${base}px`}
  bind:this={sphere}
>
  <div class="sky" aria-hidden="true"><SkyShader /></div>
  {#if phase === "opening"}
    <button type="button" aria-label="Open Range, with sound" onclick={open}></button>
  {/if}
</div>

<style>
  .homeSphere {
    position: absolute;
    z-index: 5;
    top: calc(var(--base) / -2);
    left: calc(var(--base) / -2);
    width: var(--base);
    height: var(--base);
    pointer-events: none;
    will-change: transform;
  }

  .waiting {
    visibility: hidden;
  }

  .sky {
    width: 100%;
    height: 100%;
    overflow: hidden;
    border-radius: 50%;
    background: oklch(0.12 0.025 265); /* until the sky is drawn */
  }

  button {
    position: absolute;
    inset: 0;
    padding: 0;
    border: 0;
    border-radius: 50%;
    background: transparent;
    cursor: pointer;
    pointer-events: auto;
    touch-action: manipulation;
    -webkit-tap-highlight-color: transparent;
  }

  button:focus-visible {
    outline: 2px solid var(--range);
    outline-offset: 6px;
  }

  :global(html[data-range-onboarding="active"]) {
    overflow: hidden;
  }

  :global(html[data-range-onboarding="active"] [data-range-site-content]) {
    visibility: hidden;
    opacity: 0;
  }

  :global(html[data-range-onboarding="revealing"] [data-range-site-content]) {
    transition: opacity 900ms ease 150ms;
  }
</style>
