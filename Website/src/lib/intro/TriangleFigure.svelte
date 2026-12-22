<script lang="ts">
  // The three forms, a triangle: the song's canvas draws it on the stage, and
  // it lights each corner's label as the light on the path reaches it.
  import { getIntroduction } from "$lib/intro/introduction";

  const { places } = getIntroduction()!;
</script>

<figure
  class="shapeFigure triangleFigure"
  aria-label="Construct, function, and enum"
  {@attach places.at("triangle")}
>
  <div class="figureHeader">
    <span>3 concrete substrate forms</span>
  </div>

  <div class="shapeStage" {@attach places.at("triangleStage")}>
    <svg viewBox="0 0 320 255" aria-hidden="true">
      <text
        class="shapeLabel"
        x="160"
        y="17"
        text-anchor="middle"
      >Construct</text>
      <text
        class="shapeLabel"
        x="292"
        y="247"
        text-anchor="end"
      >Function</text>
      <text
        class="shapeLabel"
        x="28"
        y="247"
      >Enum</text>
    </svg>
  </div>
</figure>

<style>
  .shapeFigure {
    margin: 0;
  }

  .figureHeader {
    display: flex;
    align-items: center;
    justify-content: center;
    gap: 16px;
    min-height: 32px;
    color: color-mix(in oklch, var(--ink), transparent 38%);
    font-family: var(--font-geist-mono), monospace;
    font-size: 10px;
    letter-spacing: 0.08em;
    text-transform: uppercase;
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

  /* Phones: centred, as everything read on the page is. */
  @media (max-width: 640px) {
    .figureHeader {
      justify-content: center;
      text-align: center;
    }
  }

  @media (max-width: 520px) {
    .shapeFigure {
      margin-right: -4px;
      margin-left: -4px;
    }

    .figureHeader {
      align-items: flex-start;
    }
  }
</style>
