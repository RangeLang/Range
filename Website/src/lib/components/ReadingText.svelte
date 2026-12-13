<script lang="ts">
  // The page's text stays where it is. Only in the last sliver of the window,
  // at the top and at the bottom, its lines soften as they flow off.
  //
  // (Every paragraph is set as a full box by Sveltely's Text; see the
  // introduction's paragraph.)
  import { onMount } from "svelte";
  import { pageScroll } from "$lib/layout/page-scroll";
  import { getIntroduction } from "$lib/intro/introduction";

  const EDGE = 0.07; // window heights over which the lines soften

  // The page's texts, where the introduction placed them; all but the
  // statement after the whirlpool, which stands in the empty space.
  const places = getIntroduction()?.places;

  onMount(() => {
    const texts = (places?.texts ?? []).filter((text) => text.name !== "understand");

    // The same window-tall mask for all of them, kept still in the window:
    // each text is told its own, or none away from the ends.
    const flow = () => {
      const view = window.innerHeight;
      const edge = view * EDGE;
      const places = texts.map(({ element }) => element.getBoundingClientRect());
      texts.forEach(({ soften }, index) => {
        const { top, bottom } = places[index]!;
        const atEdge = bottom > 0 && top < view && (top < view * EDGE || bottom > view * (1 - EDGE));
        soften(
          atEdge
            ? `linear-gradient(transparent, black ${edge}px, black calc(100% - ${edge}px), transparent) 0 ${-top}px / 100% ${view}px no-repeat`
            : undefined,
        );
      });
    };
    // A text that is boxed again changes its height, and so its place.
    const sizes = new ResizeObserver(flow);
    for (const { element } of texts) sizes.observe(element);
    flow();
    const unfollowScroll = pageScroll.subscribe(flow);
    window.addEventListener("resize", flow);
    return () => {
      sizes.disconnect();
      unfollowScroll();
      window.removeEventListener("resize", flow);
    };
  });
</script>
