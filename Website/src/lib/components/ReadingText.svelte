<script lang="ts">
  // The page's text stays where it is. Only in the last sliver of the window,
  // at the top and at the bottom, its lines soften as they flow off.
  //
  // (Every paragraph is set as a full box by Sveltely's Text; see the
  // introduction's paragraph.)
  import { onMount } from "svelte";
  import { pageScroll } from "sveltely";
  import { getIntroduction } from "$lib/intro/introduction";

  const EDGE = 0.07; // window heights over which the lines soften

  // The page's texts, where the introduction placed them; all but the
  // statement after the whirlpool, which stands in the empty space.
  const places = getIntroduction()?.places;

  onMount(() => {
    const texts = (places?.texts ?? []).filter((text) => text.name !== "understand");

    // The same window-tall mask for all of them, kept still in the window:
    // each text is told its own, or none away from the ends.
    // Where each text is in the page, measured when the page's layout
    // changes and not on every scroll: reading it there made the browser lay
    // the page out again each time something else had just changed a style.
    let spans: { top: number; bottom: number }[] = [];
    const measure = () => {
      const scroll = pageScroll.y;
      spans = texts.map(({ element }) => {
        const { top, bottom } = element.getBoundingClientRect();
        return { top: top + scroll, bottom: bottom + scroll };
      });
      flow();
    };
    const flow = () => {
      const view = window.innerHeight;
      const edge = view * EDGE;
      const scroll = pageScroll.y;
      texts.forEach(({ soften }, index) => {
        const span = spans[index];
        if (!span) return;
        const top = span.top - scroll;
        const bottom = span.bottom - scroll;
        const atEdge = bottom > 0 && top < view && (top < view * EDGE || bottom > view * (1 - EDGE));
        soften(
          atEdge
            ? `linear-gradient(transparent, black ${edge}px, black calc(100% - ${edge}px), transparent) 0 ${-top}px / 100% ${view}px no-repeat`
            : undefined,
        );
      });
    };
    // A text that is boxed again changes its height, and so its place; so
    // does anything above it in the page that changes size.
    const sizes = new ResizeObserver(measure);
    for (const { element } of texts) sizes.observe(element);
    const page = texts[0]?.element.closest("range-essay-page");
    if (page) sizes.observe(page);
    measure();
    const unfollowScroll = pageScroll.subscribe(flow);
    window.addEventListener("resize", measure);
    return () => {
      sizes.disconnect();
      unfollowScroll();
      window.removeEventListener("resize", measure);
    };
  });
</script>
