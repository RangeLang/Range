<script lang="ts">
  // clamp, a function in the parenthesised spelling: the song calls it on
  // one example after another and lights each line as it runs, the call
  // above it and its result rolling in.
  import CodePiece from "$lib/components/CodePiece.svelte";
  import { getIntroduction } from "$lib/intro/introduction";

  const { places, song } = getIntroduction()!;
</script>

<figure
  class="functionFigure"
  aria-label="clamp running on an example call, one line at a time"
  {@attach places.at("function")}
>
  <div class="functionStage">
    <CodePiece
      lines={song.functionCodeLines}
      eyebrow={song.functionCallTokens}
      breath={song.functionSwim}
      label="clamp, in the parenthesised function spelling Range used before 29 November 2026"
    />
  </div>
</figure>

<style>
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

  .functionStage {
    width: fit-content;
    max-width: 100%;
  }
</style>
