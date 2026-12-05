<script lang="ts">
  // The page's text stays where it is. Only in the last sliver of the window,
  // at the top and at the bottom, its lines soften as they flow off.
  //
  // (Every paragraph is set as a full box by Sveltely's Text, see Text.svelte.)
  import { onMount } from "svelte";
  import { pageScroll } from "$lib/layout/page-scroll";
  import { getIntroduction } from "$lib/intro/introduction";

  const EDGE = 0.07; // window heights over which the lines soften

  // The page's texts, where the introduction placed them; all but the
  // statement after the whirlpool, which stands in the empty space.
  const places = getIntroduction()?.places;

  onMount(() => {
    const understand = places?.get("understand");
    const texts = (places?.all("texts") ?? []).filter((text) => text !== understand);

    // The same window-tall mask for all of them, kept still in the window.
    const flow = () => {
      const view = window.innerHeight;
      const places = texts.map((element) => element.getBoundingClientRect());
      texts.forEach((element, index) => {
        const { top, bottom } = places[index]!;
        const atEdge = bottom > 0 && top < view && (top < view * EDGE || bottom > view * (1 - EDGE));
        element.classList.toggle("atEdge", atEdge);
        if (!atEdge) return;
        element.style.setProperty("--window-top", `${-top}px`);
        element.style.setProperty("--window", `${view}px`);
        element.style.setProperty("--edge", `${view * EDGE}px`);
      });
    };
    // A text that is boxed again changes its height, and so its place.
    const sizes = new ResizeObserver(flow);
    for (const element of texts) sizes.observe(element);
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

<style>
  :global(.introBody .atEdge) {
    --soft: linear-gradient(transparent, black var(--edge), black calc(100% - var(--edge)), transparent);
    -webkit-mask: var(--soft) 0 var(--window-top) / 100% var(--window) no-repeat;
    mask: var(--soft) 0 var(--window-top) / 100% var(--window) no-repeat;
  }
</style>
