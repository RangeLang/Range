<script lang="ts">
  // The page's text stays where it is. Only in the last sliver of the window,
  // at the top and at the bottom, its lines soften as they flow off.
  //
  // Every paragraph on the page is set as a full box, all to one width
  // (text-box.ts).
  import { onMount } from "svelte";
  import { boxText } from "./text-box";

  const EDGE = 0.07; // window heights over which the lines soften

  onMount(() => {
    const texts = [...document.querySelectorAll<HTMLElement>(".introBody .textPoint, .introBody p.statement:not(.understand)")];
    // The running text shares one width; the larger lines have their own.
    const running = [...document.querySelectorAll<HTMLElement>(".introBody .textPoint, .introBody p.statement")];
    const larger = [...document.querySelectorAll<HTMLElement>(".introBody .macroBridge p, .introBody .identityQuote")];
    const boxes = [...running, ...larger];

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
    const again = () => {
      boxText(running);
      for (const element of larger) boxText([element]);
      flow();
    };
    const sizes = new ResizeObserver(again);
    // And what they stand in: a box keeps its own width.
    for (const element of boxes) {
      sizes.observe(element);
      sizes.observe(element.parentElement!);
    }
    void document.fonts?.ready.then(again);
    window.addEventListener("scroll", flow, { passive: true });
    window.addEventListener("resize", flow);
    return () => {
      sizes.disconnect();
      window.removeEventListener("scroll", flow);
      window.removeEventListener("resize", flow);
    };
  });
</script>

<style>
  /* Some room to choose the box's width in. */
  :global(.introBody .textPoint.boxedText) {
    max-width: 37em;
  }

  :global(.introBody.introBody .boxedText p),
  :global(.introBody.introBody .boxedText:is(p, blockquote)) {
    box-sizing: border-box;
    width: var(--box-width);
    margin-inline: auto;
    text-align: justify;
    text-align-last: justify;
    text-wrap: wrap;
  }

  :global(.introBody .atEdge) {
    --soft: linear-gradient(transparent, black var(--edge), black calc(100% - var(--edge)), transparent);
    -webkit-mask: var(--soft) 0 var(--window-top) / 100% var(--window) no-repeat;
    mask: var(--soft) 0 var(--window-top) / 100% var(--window) no-repeat;
  }
</style>
