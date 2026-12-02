<script lang="ts">
  import { VStack } from "sveltely";
  import { githubUrl } from "$lib/benchmarks";
  import FeaturedIntroPost from "$lib/components/FeaturedIntroPost.svelte";
  import GithubIcon from "$lib/components/GithubIcon.svelte";
  import LatestPosts from "$lib/components/LatestPosts.svelte";
  import RangeNucleus from "$lib/components/RangeNucleus.svelte";
  import SiteHeader from "$lib/components/SiteHeader.svelte";
  import RangeTitle from "$lib/components/RangeTitle.svelte";

  let padActive = $state(false);
  let padX = $state("50%");
  let padY = $state("50%");

  function trackPad(event: PointerEvent) {
    const bounds = (event.currentTarget as HTMLElement).getBoundingClientRect();
    const x = Math.min(1, Math.max(0, (event.clientX - bounds.left) / bounds.width));
    const y = Math.min(1, Math.max(0, (event.clientY - bounds.top) / bounds.height));
    padX = `${(x * 100).toFixed(2)}%`;
    padY = `${(y * 100).toFixed(2)}%`;
    padActive = true;
  }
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
      <!-- The hero is an XY pad: a window with axis ticks drawn in from its
           edges. The pointer's x and y move the glow around the letters
           (RangeTitle tracks the pointer itself); the pad only marks the
           pointer on its edges, written on pointermove, so nothing runs
           while the pointer rests. The rulers end on its top edge and start
           on its bottom edge. -->
      <div
        class="heroPad"
        role="presentation"
        class:heroPadActive={padActive}
        style:--hero-pad-x={padX}
        style:--hero-pad-y={padY}
        onpointermove={trackPad}
        onpointerleave={() => (padActive = false)}
      >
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
      <div class="landingActions"><a class="primaryAction" href="/benchmarks">Benchmarks</a><a class="secondaryAction" href={githubUrl} target="_blank" rel="noreferrer"><GithubIcon />GitHub</a></div>
    </VStack>
  </section>
  <FeaturedIntroPost />
  <LatestPosts />
  <RangeNucleus />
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

  /* A sharp rounded window. Ticks come in from every edge: a minor tick at
     each 24th, a longer one at each 4th of that, kept clear of the corner
     radius. Two pseudo-elements, both static; only --hero-pad-x/y move. */
  .heroPad {
    --hero-pad-line: color-mix(in oklch, var(--ink), transparent 82%);
    --hero-pad-tick: color-mix(in oklch, var(--ink), transparent 70%);
    --hero-pad-radius: 14px;
    --hero-pad-minor: 5px;
    --hero-pad-major: 11px;
    position: relative;
    padding: 56px var(--hero-pad-inline);
    border: 1px solid var(--hero-pad-line);
    border-radius: var(--hero-pad-radius);
  }

  .heroPad::before,
  .heroPad::after {
    position: absolute;
    inset: 0;
    border-radius: inherit;
    content: "";
    pointer-events: none;
  }

  .heroPad::before {
    --minor-x: repeating-linear-gradient(
      to right,
      var(--hero-pad-tick) 0 1px,
      transparent 1px calc(100% / 24)
    );
    --major-x: repeating-linear-gradient(
      to right,
      var(--hero-pad-tick) 0 1px,
      transparent 1px calc(100% / 6)
    );
    --minor-y: repeating-linear-gradient(
      to bottom,
      var(--hero-pad-tick) 0 1px,
      transparent 1px calc(100% / 12)
    );
    --major-y: repeating-linear-gradient(
      to bottom,
      var(--hero-pad-tick) 0 1px,
      transparent 1px calc(100% / 3)
    );
    background:
      var(--major-x) top / calc(100% - 2 * var(--hero-pad-radius)) var(--hero-pad-major) no-repeat,
      var(--major-x) bottom / calc(100% - 2 * var(--hero-pad-radius)) var(--hero-pad-major) no-repeat,
      var(--minor-x) top / calc(100% - 2 * var(--hero-pad-radius)) var(--hero-pad-minor) no-repeat,
      var(--minor-x) bottom / calc(100% - 2 * var(--hero-pad-radius)) var(--hero-pad-minor) no-repeat,
      var(--major-y) left / var(--hero-pad-major) calc(100% - 2 * var(--hero-pad-radius)) no-repeat,
      var(--major-y) right / var(--hero-pad-major) calc(100% - 2 * var(--hero-pad-radius)) no-repeat,
      var(--minor-y) left / var(--hero-pad-minor) calc(100% - 2 * var(--hero-pad-radius)) no-repeat,
      var(--minor-y) right / var(--hero-pad-minor) calc(100% - 2 * var(--hero-pad-radius)) no-repeat;
  }

  /* The pointer's place, as one longer tick on each edge. */
  .heroPad::after {
    --mark: var(--ink);
    --length: calc(var(--hero-pad-major) + 6px);
    background:
      linear-gradient(var(--mark), var(--mark)) var(--hero-pad-x) top / 1px var(--length) no-repeat,
      linear-gradient(var(--mark), var(--mark)) var(--hero-pad-x) bottom / 1px var(--length) no-repeat,
      linear-gradient(var(--mark), var(--mark)) left var(--hero-pad-y) / var(--length) 1px no-repeat,
      linear-gradient(var(--mark), var(--mark)) right var(--hero-pad-y) / var(--length) 1px no-repeat;
    opacity: 0;
    transition: opacity 240ms ease;
  }

  .heroPadActive::after {
    opacity: 0.55;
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

  /* The actions end where the description does. */
  .landingActions {
    margin-right: var(--hero-pad-inline);
  }

  @media (max-width: 720px) {
    .heroPad {
      --hero-pad-major: 8px;
      --hero-pad-minor: 4px;
    }
  }
</style>
