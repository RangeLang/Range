<script lang="ts">
  import { VStack } from "sveltely";
  import { githubUrl } from "$lib/benchmarks";
  import FeaturedIntroPost from "$lib/components/FeaturedIntroPost.svelte";
  import GithubIcon from "$lib/components/GithubIcon.svelte";
  import LatestPosts from "$lib/components/LatestPosts.svelte";
  import SiteHeader from "$lib/components/SiteHeader.svelte";
  import RangeTitle from "$lib/components/RangeTitle.svelte";
</script>

<VStack as="main" spacing={0} data-range-home-page>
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
      <div class="landingActions"><a href={githubUrl} target="_blank" rel="noreferrer"><GithubIcon />GitHub</a></div>
    </VStack>
  </section>
  <FeaturedIntroPost />
  <LatestPosts />
</VStack>

<style>
  /* The letters stay on the page's left line, so the window hangs out into the
     gutter instead of pushing them in. */
  .landingHero {
    --hero-pad-inline: clamp(
      12px,
      calc(max(var(--page-gutter), (100vw - 1180px) / 2) - 16px),
      48px
    );
    margin-inline: calc(-1 * var(--hero-pad-inline));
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

  @media (max-width: 720px) {
    .heroPad {
      --hero-pad-major: 8px;
      --hero-pad-minor: 4px;
    }
  }
</style>
