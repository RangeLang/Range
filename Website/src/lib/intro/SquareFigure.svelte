<script lang="ts">
  // The members: a square of four (let, state, binding, derived), or a
  // pentagon of five with case, as the song's members are. The song's
  // canvas draws it on the stage and lights each member's label as the light
  // on the path reaches it.
  import { getIntroduction } from "$lib/intro/introduction";
  import { pentaclePoints } from "$lib/intro/song.svelte";

  const { places, song } = getIntroduction()!;
</script>

<figure
  class="shapeFigure squareFigure"
  aria-label={song.members === "pentacle"
    ? "Let, state, binding, derived, and case rhythm"
    : "Let, state, binding, and derived rhythm"}
  {@attach places.at("square")}
>
  <div class="shapeStage squareStage" {@attach places.at("squareStage")}>
    {#if song.members === "pentacle"}
      <svg viewBox="0 0 320 260" aria-hidden="true">
        {#each pentaclePoints as point}
          <text
            class="shapeLabel"
            x={point.x + (point.x > 170 ? 14 : point.x < 150 ? -14 : 0)}
            y={point.y + (point.y < 60 ? -12 : point.y > 200 ? 30 : 5)}
            text-anchor={point.x > 170 ? "start" : point.x < 150 ? "end" : "middle"}
          >{point.label}</text>
        {/each}
      </svg>
    {:else}
    <svg viewBox="0 0 320 260" aria-hidden="true">
        <text
          class="shapeLabel"
          x="42"
          y="18"
        >Let</text>
        <text
          class="shapeLabel"
          x="278"
          y="18"
          text-anchor="end"
        >State</text>
        <text
          class="shapeLabel"
          x="278"
          y="254"
          text-anchor="end"
        >Binding</text>
        <text
          class="shapeLabel"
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
    /* --lit is the song's: 1 while the light on the path is at its corner. */
    fill: color-mix(in oklab, var(--range) calc(var(--lit, 0) * 100%), color-mix(in oklch, var(--ink), transparent 48%));
    font-family: var(--font-geist-mono), monospace;
    font-size: 10px;
    letter-spacing: 0.06em;
    text-transform: uppercase;
  }

  @media (max-width: 520px) {
    .shapeFigure {
      margin-right: -4px;
      margin-left: -4px;
    }
  }
</style>
