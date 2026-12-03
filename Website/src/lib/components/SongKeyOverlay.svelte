<script lang="ts">
  // Local only (dev, or the preview started with RANGE_LOCAL_PREVIEW=1): a
  // small panel showing the scale the song is in: A aeolian, unless one is
  // chosen here. Choosing one holds it, marked with a dot, until
  // it is chosen again or the page is reloaded. Visitors never see this.
  import { dev } from "$app/environment";
  import { fixedInWindow } from "$lib/layout/page-scroll";
  import { onMount } from "svelte";
  import { holdSongKey, onSongKeyChange, songKey, songKeys, type SongKey } from "$lib/audio/song-key";

  let shown = $state(false);
  let current = $state.raw<SongKey>(songKey());
  let held = $state.raw<SongKey | undefined>();

  function choose(key: SongKey) {
    held = key === held ? undefined : key;
    holdSongKey(held);
  }

  onMount(() => {
    shown = dev || document.documentElement.hasAttribute("data-range-local-preview");
    if (!shown) return;
    const unsubscribe = onSongKeyChange((key) => (current = key));
    current = songKey();
    // Keys 1 to 5 pick a scale, unless typing in a field.
    const onKey = (event: KeyboardEvent) => {
      const target = event.target as HTMLElement | null;
      if (target?.closest("input, textarea, select, [contenteditable]")) return;
      if (event.metaKey || event.ctrlKey || event.altKey) return;
      const index = Number(event.key) - 1;
      if (Number.isInteger(index) && index >= 0 && index < songKeys.length) choose(songKeys[index]);
    };
    window.addEventListener("keydown", onKey);
    return () => {
      unsubscribe();
      holdSongKey(undefined);
      window.removeEventListener("keydown", onKey);
    };
  });
</script>

{#if shown}
  <div class="songKeys" data-perf="overlay" role="group" aria-label="Song scale (local preview only)" {@attach fixedInWindow}>
    {#each songKeys as key, index}
      <button
        type="button"
        class:current={key.mode === current.mode}
        class:held={key === held}
        aria-pressed={key === held}
        title={`Key ${index + 1}`}
        onclick={() => choose(key)}
      >{key.mode}</button>
    {/each}
  </div>
{/if}

<style>
  .songKeys {
    position: fixed;
    left: 12px;
    bottom: 12px;
    z-index: 50;
    display: flex;
    flex-direction: column;
    gap: 2px;
    padding: 6px;
    border: 1px solid color-mix(in oklch, var(--ink, #000), transparent 85%);
    border-radius: 6px;
    background: color-mix(in oklch, white, transparent 8%);
    font: 11px/1.3 var(--font-geist-mono, monospace);
  }

  button {
    all: unset;
    cursor: pointer;
    padding: 1px 6px;
    border-radius: 3px;
    color: color-mix(in oklch, var(--ink, #000), transparent 40%);
  }

  button:focus-visible {
    outline: 1px solid var(--range, #7c5cff);
  }

  button.held::after {
    content: " •";
  }

  button.current {
    color: white;
    background: oklch(0.7 0.16 295);
  }
</style>
