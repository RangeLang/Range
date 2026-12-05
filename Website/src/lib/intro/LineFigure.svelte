<script lang="ts">
  // Identity to value: a line from one end to the other, drawn by the song's
  // canvas on its track, the two ends sounding in turn.
  import { getIntroduction } from "$lib/intro/introduction";

  const { places } = getIntroduction()!;
</script>

<figure class="lineFigure" {@attach places.at("line")}>
  <div
    class="identityRelation"
    aria-label="Identity to Value"
  >
    <div class="identityExpression">
      <span>Identity</span><span aria-hidden="true">:</span><span>Value</span>
    </div>
  </div>
  <div
    class="identityValueTrack"
    aria-hidden="true"
    {@attach places.at("lineTrack")}
  ></div>
</figure>

<style>
  .lineFigure {
    position: relative;
    display: grid;
    gap: 56px;
    margin: 0;
    padding: 0 20px;
  }

  .identityRelation {
    position: relative;
  }

  .identityExpression {
    position: relative;
    z-index: 1;
    display: flex;
    justify-content: center;
    gap: 0.34em;
    color: var(--range);
    font-family: var(--font-geist-mono), monospace;
    font-size: clamp(18px, 2.4vw, 24px);
    font-weight: 520;
    letter-spacing: -0.035em;
    line-height: 1;
  }

  .identityValueTrack {
    position: relative;
    width: calc(100% - 10px);
    height: 4px;
    margin: 0 5px;
  }
</style>
