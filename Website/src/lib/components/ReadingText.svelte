<script lang="ts">
  // The page's text lies on one sheet that stands in the window, and is seen
  // from straight above. From the side the sheet is an S: low and flat at the
  // bottom of the window, then a steep climb, then high and flat, where the
  // text is at its full size.
  //
  //                            ________  FULL_TO, and up to the top
  //                          /
  //                         |
  //   NECK_FROM ________ /
  //
  // What is nearer looks larger, so the same S is the edge of the text on
  // both sides; and on the climb the lines lie closer, as on any slope. All
  // the text passes over that one sheet: it widens as a whole, letters and
  // all, with level lines, never line by line. No timing and no memory: it
  // depends only on the height in the window (0 the top, 1 the bottom), and
  // scrolling back takes the text down again.
  //
  // A bent text is a drawing (text-tube.ts) over the page's own, which stays
  // in place, see-through, for selecting, searching and reading aloud.
  // Without WebGL the text is simply there.
  //
  // Every paragraph on the page is set as a full box first (text-box.ts), the
  // ones that do not come up over the sheet too.
  import { onMount } from "svelte";
  import { boxText } from "./text-box";
  import { createTextTube, type Picture, type Place } from "./text-tube";

  const FULL_TO = 0.6;
  const NECK_FROM = 0.78;
  const NECK = 0.66; // the size on the low part, of the full size
  const CLIMB = 0.25; // how high the sheet climbs, of the length it climbs over

  // The S, 0 to 1, flat and without any bend left at both ends
  // (6t⁵ - 15t⁴ + 10t³), and how steep it is.
  const rise = (t: number) => t ** 3 * (t * (6 * t - 15) + 10);
  const slope = (t: number) => 30 * t ** 2 * (1 - t) ** 2;
  const climbed = (at: number) => Math.max(0, Math.min(1, (NECK_FROM - at) / (NECK_FROM - FULL_TO)));
  const sizeAt = (at: number) => NECK + (1 - NECK) * rise(climbed(at));
  // How tall a piece of text looks there: its size, and the sheet's slant.
  const tallAt = (at: number) => sizeAt(at) / Math.hypot(1, CLIMB * slope(climbed(at)));

  type Text = { element: HTMLElement; canvas: HTMLCanvasElement; picture?: Picture; bent: boolean };

  // Where each point of a text goes whose top is `top` down a window `view`
  // tall. Its middle stays where it is; from there the rows are laid up and
  // down the sheet, each as tall as it looks at the height it comes to lie.
  function onSheet({ height, rows }: Picture, top: number, view: number): Place {
    const tall = height / rows;
    const middle = rows / 2;
    const downs: number[] = [];
    downs[middle] = top + height / 2;
    for (const way of [-1, 1]) {
      for (let row = middle; row !== (way < 0 ? 0 : rows); row += way) {
        const from = downs[row]!;
        const half = from + (way * tall * tallAt(from / view)) / 2;
        downs[row + way] = from + way * tall * tallAt(half / view);
      }
    }
    const sizes = downs.map((down) => sizeAt(down / view));
    return (x, row, out) => {
      out.x = x * sizes[row]!;
      out.y = downs[row]! - top;
    };
  }

  onMount(() => {
    const elements = [...document.querySelectorAll<HTMLElement>(".introBody .textPoint, .introBody p.statement")];
    const boxes = [...elements, ...document.querySelectorAll<HTMLElement>(".introBody .macroBridge p, .introBody .identityQuote")];
    const still = window.matchMedia("(prefers-reduced-motion: reduce)").matches;
    const tube = still ? undefined : createTextTube();
    const texts: Text[] = elements.map((element) => {
      const canvas = document.createElement("canvas");
      canvas.className = "tubeText";
      canvas.ariaHidden = "true";
      if (tube) element.append(canvas);
      return { element, canvas, bent: false };
    });
    let scale = 1;

    const draw = () => {
      if (!tube) return;
      const view = window.innerHeight;
      const tops = texts.map(({ element }) => element.getBoundingClientRect().top);
      texts.forEach((text, index) => {
        const { element, canvas, picture } = text;
        if (!picture) return;
        const top = tops[index]!;
        const bent = !tube.lost() && (top + picture.height) / view > FULL_TO;
        if (bent !== text.bent) {
          text.bent = bent;
          element.classList.toggle("inTube", bent);
        }
        // Drawn a little before it comes up, so it is never late.
        if (!bent || top > view * 1.4) return;
        tube.draw(picture, onSheet(picture, top, view), canvas, scale);
      });
    };

    const again = () => {
      for (const element of boxes) boxText(element);
      if (!tube) return;
      scale = Math.min(2, window.devicePixelRatio || 1);
      for (const text of texts) {
        text.picture = tube.picture(text.element, scale, text.picture);
        if (!text.picture) continue;
        text.canvas.style.left = `${text.picture.left}px`;
        text.canvas.style.width = `${Math.ceil(text.picture.width * scale) / scale}px`;
        text.canvas.style.height = `${Math.ceil(text.picture.height * scale) / scale}px`;
      }
      draw();
    };
    const sizes = new ResizeObserver(again);
    // And what they stand in: a box keeps its own width.
    for (const element of boxes) {
      sizes.observe(element);
      sizes.observe(element.parentElement!);
    }
    void document.fonts?.ready.then(again);
    window.addEventListener("scroll", draw, { passive: true });
    window.addEventListener("resize", draw);
    return () => {
      sizes.disconnect();
      window.removeEventListener("scroll", draw);
      window.removeEventListener("resize", draw);
      for (const { element, canvas } of texts) {
        canvas.remove();
        element.classList.remove("inTube");
      }
      tube?.close();
    };
  });
</script>

<style>
  :global(.introBody .textPoint),
  :global(.introBody p.statement) {
    position: relative;
  }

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

  :global(.tubeText) {
    position: absolute;
    top: 0;
    left: 0;
    display: none;
    pointer-events: none;
  }

  :global(.inTube) {
    -webkit-text-fill-color: transparent;
  }

  :global(.inTube > .tubeText) {
    display: block;
  }
</style>
