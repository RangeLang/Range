<script lang="ts">
  // Local only (dev, or the preview started with RANGE_LOCAL_PREVIEW=1): a
  // small panel to choose the scale the song is in. Nothing else changes it.
  // Visitors never see this.
  import { dev } from "$app/environment";
  import { onMount } from "svelte";
  import { homeKey, keyOf, onSongKeyChange, setSongKey, songKey, songKeys, type SongKey, type SongMode } from "$lib/audio/song-key";

  const STORAGE = "range-song-mode";
  let shown = $state(false);
  let current = $state.raw<SongKey>(songKey());

  function choose(key: SongKey) {
    if (key === homeKey) localStorage.removeItem(STORAGE);
    else localStorage.setItem(STORAGE, key.mode);
    setSongKey(key);
  }

  onMount(() => {
    shown = dev || document.documentElement.hasAttribute("data-range-local-preview");
    if (!shown) return;
    const unsubscribe = onSongKeyChange((key) => (current = key));
    const saved = localStorage.getItem(STORAGE);
    if (saved !== null && songKeys.some((key) => key.mode === saved)) setSongKey(keyOf(saved as SongMode));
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
      window.removeEventListener("keydown", onKey);
    };
  });
</script>

{#if shown}
  <div class="songKeys" data-perf="overlay" role="group" aria-label="Song scale (local preview only)">
    {#each songKeys as key, index}
      <button
        type="button"
        class:current={key === current}
        aria-pressed={key === current}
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

  button.current {
    color: white;
    background: oklch(0.7 0.16 295);
  }
</style>
