<script lang="ts">
  // The page's text stays where it is. Only in the last sliver of the window,
  // at the top and at the bottom, its lines soften as they flow off.
  //
  // Every paragraph on the page is set as a full box, all to one width
  // (text-box.ts).
  import { onMount } from "svelte";
  import { pageScroll } from "$lib/layout/page-scroll";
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
    // The sentence under #graph is a box as wide as the running text's, as
    // seen: it lies in a drawing that is scaled, so its width there is the
    // running text's divided by that scale. One line, its spaces opened.
    let bridgeShift = 0; // px in the drawing, to the right
    const fitBridge = () => {
      const bridge = document.querySelector<HTMLElement>(".introBody .macroBridge p");
      const column = document.querySelector<HTMLElement>(".introBody .textPoint.boxedText p");
      if (!bridge || !column || !bridge.offsetWidth) return;
      const scale = bridge.getBoundingClientRect().width / bridge.offsetWidth;
      if (!scale) return;
      const width = `${(column.getBoundingClientRect().width / scale).toFixed(2)}px`;
      bridge.classList.add("boxedText");
      if (bridge.style.getPropertyValue("--box-width") !== width) bridge.style.setProperty("--box-width", width);
      // And it stands where the running text does, edge to edge.
      bridgeShift += (column.getBoundingClientRect().left - bridge.getBoundingClientRect().left) / scale;
      const translate = `${bridgeShift.toFixed(2)}px 0`;
      if (bridge.style.translate !== translate) bridge.style.translate = translate;
    };
    // Boxing depends only on the room the texts stand in and on their type, so
    // it is done once for each of those, however often it is asked for.
    let boxedFor = "";
    const again = () => {
      const room = boxes
        .map((element) => `${element.parentElement!.clientWidth}:${getComputedStyle(element).fontSize}`)
        .join(" ");
      if (room !== boxedFor) {
        boxedFor = room;
        boxText(running);
        for (const element of larger) boxText([element]);
        // Only now is the text shown: it never arrives unboxed and then jumps.
        document.querySelector(".introBody")?.classList.add("textSet");
      }
      fitBridge();
      flow();
    };
    const sizes = new ResizeObserver(again);
    // And what they stand in: a box keeps its own width.
    for (const element of boxes) {
      sizes.observe(element);
      sizes.observe(element.parentElement!);
    }
    again();
    void document.fonts?.ready.then(() => {
      boxedFor = "";
      again();
    });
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

  /* The sentence under #graph may be wider than the room the drawing gives it. */
  :global(.introBody foreignObject:has(.macroBridge)) {
    overflow: visible;
  }

  :global(.introBody .macroBridge p.boxedText) {
    max-width: none;
    white-space: nowrap;
  }

  /* Until the text is boxed it is not shown. If that never happens (no
     scripting), it is shown as it is after a moment. */
  :global(.introBody:not(.textSet) :is(.textPoint, p.statement, .macroBridge p, .identityQuote)) {
    visibility: hidden;
    animation: readingTextUnboxed 0s 3s forwards;
  }

  @keyframes -global-readingTextUnboxed {
    to {
      visibility: visible;
    }
  }

  :global(.introBody .atEdge) {
    --soft: linear-gradient(transparent, black var(--edge), black calc(100% - var(--edge)), transparent);
    -webkit-mask: var(--soft) 0 var(--window-top) / 100% var(--window) no-repeat;
    mask: var(--soft) 0 var(--window-top) / 100% var(--window) no-repeat;
  }
</style>
