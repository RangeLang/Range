<script lang="ts">
  // The three forms, a triangle: the song's canvas draws it on the stage, and
  // its corners' labels light in turn while the song's clock runs.
  import { getIntroduction } from "$lib/intro/introduction";

  const { places, song } = getIntroduction()!;
</script>

<figure
  class="shapeFigure triangleFigure"
  class:playing={song.playing}
  data-figures-shown={song.figuresShown === undefined ? undefined : String(song.figuresShown)}
  aria-label="Construct, enum, and function"
  {@attach places.at("triangle")}
>
  <div class="figureHeader">
    <span>3 concrete substrate forms</span>
  </div>

  <div class="shapeStage" {@attach places.at("triangleStage")}>
    <svg viewBox="0 0 320 255" aria-hidden="true">
      <text
        class="shapeLabel triangleLabel triangleLabel0"
        x="160"
        y="17"
        text-anchor="middle"
      >Construct</text>
      <text
        class="shapeLabel triangleLabel triangleLabel1"
        x="292"
        y="247"
        text-anchor="end"
      >Enum</text>
      <text
        class="shapeLabel triangleLabel triangleLabel2"
        x="28"
        y="247"
      >Function</text>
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
    fill: color-mix(in oklch, var(--ink), transparent 48%);
    font-family: var(--font-geist-mono), monospace;
    font-size: 10px;
    letter-spacing: 0.06em;
    text-transform: uppercase;
  }

  /* While the song's clock runs, each corner's label lights as the path
     reaches it; off the screen the lighting pauses. */
  .playing .shapeLabel {
    animation: corner-label-bloom 1.8s linear infinite;
  }

  [data-figures-shown="false"] .shapeLabel {
    animation-play-state: paused !important;
  }

  .playing .triangleLabel1 {
    animation-delay: 0.6s;
  }

  .playing .triangleLabel2 {
    animation-delay: 1.2s;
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
