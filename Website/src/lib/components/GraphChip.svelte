<script lang="ts">
  // #graph, once it is scrolled past: the word leaves its place on the page
  // and floats at the top as a small chip, still the song's switch. Back up
  // at its place it is the word again. Only one of the two is ever shown.
  import { getContext, onMount } from "svelte";
  import { RANGE_SOUND_MANAGER_CONTEXT, toggleSound, type RangeSoundManager } from "$lib/audio/sound-manager";

  const soundManager = getContext<RangeSoundManager | undefined>(RANGE_SOUND_MANAGER_CONTEXT);
  let floating = $state(false);
  let songOn = $state(false);
  let from = $state(1); // how much larger the word on the page is
  let word: HTMLSpanElement;
  let chip: HTMLButtonElement;

  onMount(() => {
    const place = document.querySelector<SVGGElement>(".graphSwitch");
    const label = place?.querySelector("text");
    if (!place || !label) return;
    const follow = () => {
      const bounds = label.getBoundingClientRect();
      const past = bounds.top + bounds.height / 2 < chip.offsetTop + chip.offsetHeight / 2;
      if (past === floating) return;
      from = bounds.width / word.offsetWidth;
      floating = past;
      place.style.visibility = past ? "hidden" : "";
    };
    follow();
    window.addEventListener("scroll", follow, { passive: true });
    window.addEventListener("resize", follow);
    const unsubscribe = soundManager?.subscribe((enabled) => (songOn = enabled));
    songOn = soundManager?.isEnabled() ?? false;
    return () => {
      unsubscribe?.();
      window.removeEventListener("scroll", follow);
      window.removeEventListener("resize", follow);
      place.style.visibility = "";
    };
  });
</script>

<button
  type="button"
  class="graphChip"
  class:floating
  class:songOn
  style={`--from: ${from.toFixed(3)}`}
  aria-pressed={songOn}
  aria-label={songOn ? "Turn the song off" : "Turn the song on"}
  onclick={() => soundManager && toggleSound(soundManager)}
  bind:this={chip}
>
  <svg viewBox="0 0 10 10" aria-hidden="true">
    {#if songOn}<rect x="1" y="1" width="8" height="8" />{:else}<path d="M 1 0 L 9.7 5 L 1 10 Z" />{/if}
  </svg>
  <span bind:this={word}>#graph</span>
</button>

<style>
  .graphChip {
    position: fixed;
    z-index: 40;
    top: max(14px, env(safe-area-inset-top));
    left: 50%;
    display: flex;
    align-items: center;
    gap: 8px;
    height: 36px;
    padding: 0 16px 0 14px;
    border: 1px solid oklch(0.9 0.003 255);
    border-radius: 999px;
    background: rgb(255 255 255 / 0.94);
    color: oklch(0.6 0.01 255);
    font-family: var(--font-geist-mono), monospace;
    font-size: 14px;
    font-weight: 600;
    letter-spacing: -0.035em;
    cursor: pointer;
    translate: -50% 0;
    visibility: hidden;
  }

  .graphChip.floating {
    visibility: visible;
    animation: settle 380ms cubic-bezier(0.22, 1, 0.36, 1);
  }

  .graphChip.songOn {
    color: oklch(0.62 0.18 295);
  }

  .graphChip:focus-visible {
    outline: 2px solid var(--range);
    outline-offset: 2px;
  }

  svg {
    width: 8px;
    height: 8px;
    fill: currentColor;
  }

  /* From the word's size on the page to the chip's, its edge coming last. */
  @keyframes settle {
    from {
      scale: var(--from);
      border-color: transparent;
      background: transparent;
    }
  }

  @media (prefers-reduced-motion: reduce) {
    .graphChip.floating {
      animation: none;
    }
  }
</style>
