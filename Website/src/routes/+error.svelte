<script lang="ts">
  import { page } from "$app/state";
  import { getContext, onMount } from "svelte";
  import ErrorBackgroundShader from "$lib/components/ErrorBackgroundShader.svelte";
  import RangeTitle from "$lib/components/RangeTitle.svelte";
  import {
    RANGE_SOUND_MANAGER_CONTEXT,
    toggleSound,
    type RangeSoundManager,
    type RangeSoundRoute,
  } from "$lib/audio/sound-manager";
  import {
    createErrorPageSynth,
    type ErrorPageSynth,
  } from "$lib/audio/error-page-synth";

  const soundManager = getContext<RangeSoundManager | undefined>(
    RANGE_SOUND_MANAGER_CONTEXT,
  );

  const status = $derived(page.status || 500);
  const stars = Array.from({ length: 112 }, (_, index) => {
    const random = (offset: number) => {
      const value = Math.sin((index + 1) * 91.173 + offset * 37.719) * 43_758.5453;
      return value - Math.floor(value);
    };
    return {
      x: random(1) * 100,
      y: random(2) * 100,
      size: 0.7 + random(3) * 2.1,
      opacity: 0.16 + random(4) * 0.58,
      duration: 5.5 + random(5) * 10,
      delay: random(6) * -14,
    };
  });

  let route: RangeSoundRoute | undefined;
  let synth: ErrorPageSynth | undefined;
  let soundOn = $state(false);
  // The page waits for its drawn number and comes in with it, all at once.
  let ready = $state(false);

  function startSynth() {
    if (!soundManager || route) return;
    route = soundManager.register("range-error", 0.75);
    if (!route) return;
    synth = createErrorPageSynth(route);
  }

  function removeSoundUnlockListeners() {
    window.removeEventListener("pointerdown", playIfOn);
    window.removeEventListener("keydown", playIfOn);
  }

  // Sound on, the page's drone plays once the browser lets it: at once if
  // it already may, else at the first press.
  async function playIfOn() {
    if (!soundManager?.isEnabled()) return;
    const audio = await soundManager.resume();
    if (!audio) return;
    startSynth();
    synth?.activate();
    removeSoundUnlockListeners();
  }

  onMount(() => {
    window.addEventListener("pointerdown", playIfOn);
    window.addEventListener("keydown", playIfOn);
    const unsubscribe = soundManager?.subscribe((enabled) => {
      soundOn = enabled;
      if (enabled) void playIfOn();
      else synth?.deactivate();
    });
    // If the drawing never comes (no WebGL), the plain number shows.
    const fallback = window.setTimeout(() => (ready = true), 2500);

    return () => {
      unsubscribe?.();
      window.clearTimeout(fallback);
      removeSoundUnlockListeners();
      synth?.dispose();
      synth = undefined;
      route = undefined;
    };
  });
</script>

<svelte:head>
  <title>{status} — Range</title>
  <meta name="robots" content="noindex" />
</svelte:head>

<noscript><style>.errorPage > * { opacity: 1 !important; }</style></noscript>

<section class="errorPage" class:ready aria-labelledby="error-status">
  <div class="starField" aria-hidden="true">
    <div class="nebula"></div>
    {#each stars as star}
      <i
        style={`--x:${star.x}%;--y:${star.y}%;--size:${star.size}px;--opacity:${star.opacity};--duration:${star.duration}s;--delay:${star.delay}s`}
      ></i>
    {/each}
  </div>

  <a class="wordmark" href="/">Range</a>

  <div class="statusWrap">
    <div class="statusStage">
      <ErrorBackgroundShader />
      <h1
        id="error-status"
        aria-label={String(status)}
        oncopy={(event) => event.preventDefault()}
      >
        <RangeTitle
          text={String(status)}
          base="white"
          effect="sphere"
          layout="error-status"
          sound={false}
          onready={() => (ready = true)}
        />
      </h1>
    </div>
  </div>

  <div class="controls">
    <a href="/">Return</a>
    <button
      type="button"
      class="soundState"
      class:on={soundOn}
      aria-pressed={soundOn}
      onclick={() => soundManager && toggleSound(soundManager)}
    >
      <span aria-hidden="true"></span>
      Sound
    </button>
  </div>
</section>

<style>
  :global(html:has(.errorPage)),
  :global(body:has(.errorPage)) {
    background: oklch(0.08 0.025 255);
  }

  .errorPage {
    position: relative;
    isolation: isolate;
    display: grid;
    min-height: 100svh;
    overflow: hidden;
    place-items: center;
    background:
      radial-gradient(circle at 50% 48%, oklch(0.19 0.055 255 / 0.52), transparent 42%),
      oklch(0.075 0.022 255);
    color: oklch(0.96 0.012 255);
  }

  .starField,
  .nebula {
    position: absolute;
    inset: 0;
  }

  .starField {
    z-index: -2;
    overflow: hidden;
  }

  .nebula {
    background:
      radial-gradient(ellipse at 35% 65%, oklch(0.22 0.075 275 / 0.32), transparent 40%),
      radial-gradient(ellipse at 70% 24%, oklch(0.18 0.055 230 / 0.24), transparent 36%);
    filter: blur(26px);
  }

  .starField i {
    position: absolute;
    top: var(--y);
    left: var(--x);
    width: var(--size);
    height: var(--size);
    border-radius: 50%;
    background: oklch(0.98 0.02 255);
    box-shadow: 0 0 calc(var(--size) * 4) oklch(0.84 0.08 255 / 0.72);
    opacity: var(--opacity);
    animation: twinkle var(--duration) var(--delay) ease-in-out infinite;
  }

  .wordmark {
    position: absolute;
    top: clamp(20px, 4vw, 48px);
    left: clamp(20px, 4vw, 54px);
    color: inherit;
    font-size: 18px;
    font-weight: 620;
    letter-spacing: -0.045em;
    text-decoration: none;
  }

  .statusWrap {
    width: 100%;
    padding-inline: 2vw;
    text-align: center;
  }

  .statusStage {
    position: relative;
    isolation: isolate;
    display: inline-grid;
    place-items: center;
  }

  h1 {
    position: relative;
    z-index: 1;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    margin: 0;
    color: oklch(0.93 0.018 255);
    font-size: clamp(11rem, 42vw, 42rem);
    font-weight: 850;
    letter-spacing: 0;
    line-height: 0.68;
    text-rendering: geometricPrecision;
    user-select: none;
    -webkit-user-select: none;
  }

  .controls {
    position: absolute;
    right: clamp(20px, 4vw, 54px);
    bottom: clamp(20px, 4vw, 44px);
    left: clamp(20px, 4vw, 54px);
    display: flex;
    align-items: center;
    justify-content: space-between;
    font-family: var(--font-geist-mono), monospace;
    font-size: 11px;
    letter-spacing: 0.04em;
    text-transform: uppercase;
  }

  .controls a,
  .soundState {
    color: oklch(0.76 0.02 255);
  }

  .controls a {
    text-decoration: none;
  }

  /* The sound switch: its dot lit while sound is on, hollow while off. */
  .soundState {
    display: inline-flex;
    align-items: center;
    gap: 8px;
    padding: 0;
    border: 0;
    background: none;
    font: inherit;
    letter-spacing: inherit;
    text-transform: inherit;
    cursor: pointer;
  }

  .soundState > span {
    width: 6px;
    height: 6px;
    border: 1px solid currentColor;
    border-radius: 50%;
    transition: background-color 200ms ease, box-shadow 200ms ease;
  }

  .soundState.on > span {
    background: currentColor;
    box-shadow: 0 0 10px currentColor;
  }

  /* Everything on the page waits for the drawn number, then comes in with it. */
  .errorPage > * {
    opacity: 0;
    transition: opacity 500ms ease;
  }

  .errorPage.ready > * {
    opacity: 1;
  }

  .controls a:hover,
  .controls a:focus-visible,
  .soundState:hover,
  .soundState:focus-visible {
    color: white;
    outline: none;
  }

  @keyframes twinkle {
    0%, 42%, 58%, 100% { opacity: calc(var(--opacity) * 0.54); transform: scale(0.78); }
    49% { opacity: var(--opacity); transform: scale(1); }
    51% { opacity: calc(var(--opacity) * 0.72); transform: scale(0.9); }
    53% { opacity: var(--opacity); transform: scale(1.12); }
  }

  @media (max-width: 640px) {
    h1 {
      font-size: clamp(9rem, 47vw, 19rem);
      line-height: 0.8;
    }
  }

  @media (prefers-reduced-motion: reduce) {
    .starField i {
      animation: none;
      opacity: var(--opacity);
    }
  }

</style>
