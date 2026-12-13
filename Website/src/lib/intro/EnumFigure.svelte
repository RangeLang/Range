<script lang="ts">
  // Direction, an enum of four cases in the earlier spelling: the song
  // lights the case it chooses.
  import CodePiece from "$lib/components/CodePiece.svelte";
  import { getIntroduction } from "$lib/intro/introduction";

  const { places, song } = getIntroduction()!;
</script>

<figure
  class="enumFigure"
  aria-label="A Direction enum with four alternative cases"
  {@attach places.at("enum")}
>
  <div class="enumStage">
    <CodePiece lines={song.enumCodeLines} label="enum Direction" />
  </div>
</figure>

<style>
  .enumFigure {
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

  .enumStage {
    width: fit-content;
    max-width: 100%;
  }

  @media (max-width: 520px) {
    .enumFigure {
      padding: 0 22px;
    }
  }
</style>
