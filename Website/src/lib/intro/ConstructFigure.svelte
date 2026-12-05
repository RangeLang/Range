<script lang="ts">
  // Color, a construct in the earlier spelling: the song strums its members
  // in turn, and each is lit as the strum crosses it.
  import CodePiece from "$lib/components/CodePiece.svelte";
  import { getIntroduction } from "$lib/intro/introduction";

  const { places, song } = getIntroduction()!;
</script>

<figure
  class="constructFigure"
  aria-label="The Color construct, its members strummed in turn"
  {@attach places.at("construct")}
>
  <div class="constructStage">
    <CodePiece lines={song.constructCodeLines} label="construct Color, from Language/Core/Color.range" />
  </div>
</figure>

<style>
  .constructFigure {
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

  .constructStage {
    position: relative;
    width: fit-content;
    max-width: 100%;
  }
</style>
