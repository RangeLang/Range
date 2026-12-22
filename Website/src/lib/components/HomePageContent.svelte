<script lang="ts">
  import { Link, VStack } from "sveltely";
  import SiteHeader from "$lib/components/SiteHeader.svelte";
  import RangeTitle from "$lib/components/RangeTitle.svelte";
  import DownloadRangeApp from "$lib/components/DownloadRangeApp.svelte";
</script>

<main data-range-home-page="true">
  <div class="firstScreen">
    <SiteHeader indexed />
    <range-scale
      aria-hidden="true"
      endpoint-gap="8"
      endpoint-gap-end="0"
      division-base="3"
      division-levels="3"
      mark-length="5"
      mark-thickness="0.25"
    ></range-scale>
    <section class="landingHero" aria-labelledby="range-title">
      <VStack spacing={20} alignment="end">
        <!-- The title and its line, with the page's rulers ending above and below. -->
        <div class="heroPad">
          <span class="scaleAnchorEnd" data-scale-end aria-hidden="true"></span>
          <VStack spacing={56} alignment="start">
            <h1 id="range-title"><RangeTitle /><span class="rangePerformanceAnchor" aria-hidden="true"></span></h1>
            <p>a love letter to electrons, logic and abstraction</p>
          </VStack>
          <div class="landingLowerScale" aria-hidden="true">
            <span class="landingLowerScaleStart" data-scale-zero></span>
            <range-scale
              reversed
              endpoint-gap="0"
              endpoint-gap-end="0"
              division-base="3"
              division-levels="3"
              mark-length="5"
              mark-thickness="0.25"
            ></range-scale>
            <span class="landingLowerScaleEnd" data-scale-end></span>
          </div>
        </div>
      </VStack>
    </section>
    <!-- The way in: the introduction, in its own type. -->
    <div class="introLink">
      <Link href="/introduction" padding={0} color="inherit" fontFamily="inherit" hoverOpacity={0.6}>Introduction&nbsp;→</Link>
    </div>
  </div>
  <DownloadRangeApp />
</main>

<style>
  /* Let the header and title take their natural height. Only the last
     row grows, so the link stays midway between the lower ruler and fold. */
  .firstScreen {
    position: relative;
    display: grid;
    grid-template-columns: minmax(0, 1fr);
    grid-template-rows: auto auto 1fr;
    min-height: 100vh;
    /* Keep both rows still as Safari collapses its toolbar. */
    min-height: 100svh;
    padding-top: clamp(24px, 6vh, 48px);
    padding-top: clamp(24px, 6svh, 48px);
  }

  .firstScreen > range-scale {
    position: absolute;
    z-index: 4;
    pointer-events: auto;
    touch-action: none;
  }

  /* Set as the introduction's text is: its serif, size, leading and grey. */
  .introLink {
    place-self: center;
    margin-block: 24px;
    color: oklch(0.4 0.004 255);
    font-family: var(--font-range-serif);
    font-size: 17px;
    line-height: 28px;
    --link-font-size: 1em;
    --link-line-height: 28px;
  }

  @media (max-width: 640px) {
    .introLink {
      font-size: 15px;
      line-height: 24px;
      --link-line-height: 24px;
    }
  }

  /* The letters stay on the page's left line, so the window hangs out into the
     gutter instead of pushing them in. */
  .landingHero {
    --hero-pad-inline: clamp(
      12px,
      calc(max(var(--page-gutter), (100vw - 1180px) / 2) - 16px),
      48px
    );
    margin-inline: calc(-1 * var(--hero-pad-inline));
    padding-block: clamp(24px, 10vh, 80px) 64px;
    padding-block-start: clamp(24px, 10svh, 80px);
  }

  /* The space around the title and its line; the rulers end on its edges. */
  .heroPad {
    position: relative;
    padding: 56px var(--hero-pad-inline);
  }

  /* The upper ruler ends on the top edge. */
  .heroPad > .scaleAnchorEnd {
    top: -1px;
  }

  /* The lower ruler starts on the bottom edge, beside the actions. */
  .heroPad > .landingLowerScale {
    position: absolute;
    top: calc(100% + 1px);
    left: calc(var(--hero-pad-inline) - 0.5px);
  }

  /* Take back the line boxes' slack, so the stack's spacing runs from Range's
     baseline to the description, and the padding from ink to the edges. */
  .heroPad h1 {
    margin-block: -0.0635em -0.23em;
  }

  /* The first letter centres on the rulers' marks. */
  .heroPad p {
    margin-block: -0.26em;
    margin-left: -0.177em;
  }

  @media (max-height: 520px) {
    .heroPad { padding-block: 16px; }
    .introLink { margin-block: 10px; }
  }

  @media (max-width: 720px) {
    .heroPad {
      --hero-pad-major: 8px;
      --hero-pad-minor: 4px;
    }
  }
</style>
