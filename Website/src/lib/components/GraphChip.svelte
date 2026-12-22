<script lang="ts">
  // #graph, the song's switch: one button that is the large word in its place
  // on the page and a small chip at the top of the window, and everything in
  // between. It scrolls with the page and then sticks (position: sticky, or
  // a pin where the page is in a scroll view, so it never trails a fast
  // scroll); its shape is a function of one number,
  // how far the page has scrolled from where the word starts to change to
  // where the statement below it stands in the middle of the window:
  //
  //   along = (scroll - start) / (end - start), kept between 0 and 1
  //   p     = along² (2 - along)            0 the word, 1 the chip; it starts
  //                                         softly and shrinks to the very end
  //   scale = word size ^ (1 - p)           the same ratio for every step
  //
  // There is no timing in it: the scroll is the clock, both ways.
  import { getContext, onMount } from "svelte";
  import { pageScroll, scrollPin } from "sveltely";
  import { RANGE_SOUND_MANAGER_CONTEXT, toggleSound, type RangeSoundManager } from "$lib/audio/sound-manager";
  import { getIntroduction } from "$lib/intro/introduction";

  // How far below its place at the top it starts to change, in window heights.
  const REACH = 0.85;

  const soundManager = getContext<RangeSoundManager | undefined>(RANGE_SOUND_MANAGER_CONTEXT);
  // The word and the statement, where the introduction placed them.
  const places = getIntroduction()?.places;
  let songOn = $state(false);
  let track: HTMLDivElement;
  let stick: HTMLDivElement;
  // How far below the window's top it sticks, and a count of the times its
  // place was measured: a scroll view's pin is read again after each.
  let stickAt = $state(14);
  let measured = $state(0);
  const pin = $derived.by(() => {
    void measured;
    return scrollPin({ top: stickAt + pageScroll.bleed });
  });
  let button: HTMLButtonElement;
  let word: HTMLSpanElement;

  onMount(() => {
    // The word drawn in the page keeps the place and the size; this button
    // is what is seen and pressed there.
    const place = places?.get<SVGGElement>("graph");
    const label = place?.querySelector("text");
    const page = place?.closest<HTMLElement>("range-essay-page");
    if (!place || !label || !page) return;

    const statement = places?.get("opening");
    let start = 0; // the scroll where it starts to change
    let end = 1; // and where it is the chip
    let size = 1; // the word's size on the page over the chip's
    let aside = 0; // the word's centre on the page, from the window's
    let within = 0; // the word's centre in the chip, from the chip's

    const draw = () => {
      const along = Math.max(0, Math.min(1, (pageScroll.y - start) / (end - start)));
      const p = along * along * (2 - along);
      const scale = size ** (1 - p);
      button.style.setProperty("--p", p.toFixed(4));
      button.style.scale = scale.toFixed(4);
      // Upright text is drawn on whole pixels: as it shrinks, its letters
      // would hop up and down in the button. A tilt too small to see (under
      // half a pixel, end to end) lets them go between pixels on the way.
      button.style.rotate = along > 0 && along < 1 ? "0.06deg" : "";
      button.style.translate = `${((1 - p) * (aside - within * scale)).toFixed(2)}px 0`;
    };
    const measure = () => {
      const at = label.getBoundingClientRect();
      const parent = (track.offsetParent ?? document.documentElement).getBoundingClientRect();
      const middle = at.top + at.height / 2;
      const top = middle - button.offsetHeight / 2;
      track.style.top = `${top - parent.top}px`;
      track.style.left = `${-parent.left}px`;
      track.style.width = `${document.documentElement.clientWidth}px`;
      track.style.height = `${page.getBoundingClientRect().bottom - top}px`;
      stickAt = parseFloat(getComputedStyle(stick).scrollMarginTop) || 0;
      measured += 1;
      const sticks = top + pageScroll.y - stickAt;
      start = Math.max(0, sticks - REACH * window.innerHeight);
      const below = statement?.getBoundingClientRect();
      end = below ? below.top + below.height / 2 + pageScroll.y - window.innerHeight / 2 : sticks;
      // Never shorter than the way to the top, on a window so tall that the
      // statement is in its middle first.
      end = Math.max(end, sticks);
      const chip = button.getBoundingClientRect();
      const inner = word.getBoundingClientRect();
      const drawn = chip.width / button.offsetWidth; // the scale it has now
      size = (at.width / inner.width) * drawn;
      aside = at.left + at.width / 2 - document.documentElement.clientWidth / 2;
      within = (inner.left + inner.width / 2 - chip.left - chip.width / 2) / drawn;
      draw();
    };
    measure();
    place.style.visibility = "hidden";
    track.style.visibility = "visible";
    const sizes = new ResizeObserver(measure);
    sizes.observe(page);
    sizes.observe(word);
    void document.fonts?.ready.then(measure);
    const unfollowScroll = pageScroll.subscribe(draw);
    // Native scrolling already observes both the essay and label. Safari's
    // moving toolbar does not change either one's layout.
    if (pageScroll.inView) window.addEventListener("resize", measure);
    const unsubscribe = soundManager?.subscribe((enabled) => (songOn = enabled));
    return () => {
      unsubscribe?.();
      sizes.disconnect();
      unfollowScroll();
      window.removeEventListener("resize", measure);
      place.style.visibility = "";
    };
  });
</script>

<div class="graphTrack" bind:this={track}>
  <div class="graphStick" bind:this={stick} {@attach pin}>
  <button
    type="button"
    class="graphChip"
    class:songOn
    aria-pressed={songOn}
    aria-label={songOn ? "Turn the song off" : "Turn the song on"}
    onclick={() => soundManager && toggleSound(soundManager)}
    bind:this={button}
  >
    <svg viewBox="0 0 10 10" aria-hidden="true">
      {#if songOn}<rect x="1" y="1" width="8" height="8" />{:else}<path d="M 1 0 L 9.7 5 L 1 10 Z" />{/if}
    </svg>
    <span bind:this={word}>#graph</span>
  </button>
  </div>
</div>

<style>
  /* From the word's place to the end of the page: as far as it may stick. */
  .graphTrack {
    position: absolute;
    z-index: 40;
    display: flex;
    align-items: flex-start;
    justify-content: center;
    pointer-events: none;
    visibility: hidden;
  }

  /* What sticks. Its distance from the top is also its scroll margin, which
     the script reads as a number. */
  .graphStick {
    position: sticky;
    top: max(14px, env(safe-area-inset-top));
    scroll-margin-top: max(14px, env(safe-area-inset-top));
    display: flex;
  }

  /* In a scroll view nothing sticks by itself: the view pins it. */
  :global([data-sveltely-scroll-content]) .graphStick {
    position: relative;
    top: 0;
  }

  .graphChip {
    --word: oklch(0.72 0.01 255);
    --chip: oklch(0.6 0.01 255);
    /* The edge and its white come with the second half of the way. */
    --edge: clamp(0, (var(--p, 0) - 0.5) * 2, 1);
    display: flex;
    align-items: center;
    gap: 8px;
    height: 36px;
    padding: 0 16px 0 14px;
    border: 1px solid oklch(0.9 0.003 255 / var(--edge));
    border-radius: 999px;
    background: rgb(255 255 255 / var(--edge));
    color: color-mix(in oklch, var(--chip) calc(var(--p, 0) * 100%), var(--word));
    font-family: var(--font-geist-mono), monospace;
    font-size: 14px;
    font-weight: 600;
    letter-spacing: -0.035em;
    cursor: pointer;
    pointer-events: auto;
  }

  .graphChip.songOn {
    --word: oklch(0.7 0.16 295);
    --chip: oklch(0.62 0.18 295);
  }

  .graphChip:focus-visible {
    outline: 2px solid var(--range);
    outline-offset: 2px;
  }

  /* Beside the large word the mark is smaller and closer, for its size. */
  svg {
    width: 8px;
    height: 8px;
    fill: currentColor;
    transform-origin: 100% 50%;
    translate: calc((1 - var(--p, 0)) * 4px) 0;
    scale: calc(0.5 + 0.5 * var(--p, 0));
  }
</style>
