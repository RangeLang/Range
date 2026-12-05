<script lang="ts">
  // The members: a square of four (let, state, binding, derived), or a
  // pentagon of five with case, as the song's members are. The song's
  // canvas draws it on the stage; the member last struck is lit.
  import { getIntroduction } from "$lib/intro/introduction";
  import { pentaclePoints } from "$lib/intro/song.svelte";

  const { places, song } = getIntroduction()!;
</script>

<figure
  class="shapeFigure squareFigure"
  class:playing={song.playing}
  data-figures-shown={song.figuresShown === undefined ? undefined : String(song.figuresShown)}
  aria-label={song.members === "pentacle"
    ? "Let, state, binding, derived, and case rhythm"
    : "Let, state, binding, and derived rhythm"}
  {@attach places.at("square")}
>
  <div class="shapeStage squareStage" {@attach places.at("squareStage")}>
    {#if song.members === "pentacle"}
      <svg viewBox="0 0 320 260" aria-hidden="true">
        {#each pentaclePoints as point, index}
          <text
            class="shapeLabel squareLabel"
            class:activeSquareLabel={song.squareBeat === index}
            x={point.x + (point.x > 170 ? 14 : point.x < 150 ? -14 : 0)}
            y={point.y + (point.y < 60 ? -12 : point.y > 200 ? 30 : 5)}
            text-anchor={point.x > 170 ? "start" : point.x < 150 ? "end" : "middle"}
          >{point.label}</text>
        {/each}
      </svg>
    {:else}
    <svg viewBox="0 0 320 260" aria-hidden="true">
        <text
          class="shapeLabel squareLabel"
          class:activeSquareLabel={song.squareBeat === 0}
          x="42"
          y="18"
        >Let</text>
        <text
          class="shapeLabel squareLabel"
          class:activeSquareLabel={song.squareBeat === 1}
          x="278"
          y="18"
          text-anchor="end"
        >State</text>
        <text
          class="shapeLabel squareLabel"
          class:activeSquareLabel={song.squareBeat === 2}
          x="278"
          y="254"
          text-anchor="end"
        >Binding</text>
        <text
          class="shapeLabel squareLabel"
          class:activeSquareLabel={song.squareBeat === 3}
          x="42"
          y="254"
        >Derived</text>
    </svg>
    {/if}
  </div>
</figure>

<style>
  .shapeFigure {
    margin: 0;
  }

  .shapeStage {
    width: min(100%, 420px);
    margin: 22px auto 0;
  }

  svg {
    display: block;
    width: 100%;
    overflow: visible;
  }

  svg .shapeLabel {
    fill: color-mix(in oklch, var(--ink), transparent 48%);
    font-family: var(--font-geist-mono), monospace;
    font-size: 10px;
    letter-spacing: 0.06em;
    text-transform: uppercase;
  }

  /* While the song's clock runs, the labels bloom with the path; off the
     screen the blooming pauses. */
  .playing .shapeLabel {
    animation: corner-label-bloom 1.8s linear infinite;
  }

  [data-figures-shown="false"] .shapeLabel {
    animation-play-state: paused !important;
  }

  .squareLabel {
    transition: fill 180ms linear;
  }

  .squareLabel.activeSquareLabel {
    fill: var(--range);
  }

  @keyframes corner-label-bloom {
    0%,
    9% {
      fill: var(--range);
    }

    14%,
    100% {
      fill: color-mix(in oklch, var(--ink), transparent 48%);
    }
  }

  @media (max-width: 520px) {
    .shapeFigure {
      margin-right: -4px;
      margin-left: -4px;
    }
  }
</style>
