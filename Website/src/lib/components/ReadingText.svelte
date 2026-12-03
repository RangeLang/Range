<script lang="ts">
  // The page's text comes up like a genie, through one trapezoid that stands
  // in the window: narrow at the bottom, widening along two straight sides,
  // and at full size from the middle up. All the text on the page passes
  // through that one shape, so it narrows as a whole, letters and all, with
  // level lines, and never line by line. No timing and no memory: the width
  // depends only on the height in the window (0 the top, 1 the bottom), and
  // scrolling back takes the text down again.
  //
  //   0 ====== FULL_TO \________/ NECK_FROM ====== 1
  //        full size    straight sides     NECK
  //
  // A bent text is a drawing (text-tube.ts) over the page's own, which stays
  // in place, see-through, for selecting, searching and reading aloud.
  // Without WebGL the text is simply there.
  //
  // Paragraphs are set as full boxes first (text-box.ts).
  import { onMount } from "svelte";
  import { boxText } from "./text-box";
  import { createTextTube, type Picture, type Place } from "./text-tube";

  const FULL_TO = 0.48;
  const NECK_FROM = 0.96;
  const NECK = 0.58; // the width at the bottom, of the full width
  const STRETCH = 0.7; // 1: letters keep their proportions, 0: their height
  const CORNER = 0.08; // how much of the sides is rounded off at each end

  // Straight from 0 to 1, eased only in its corners.
  const along = (t: number) => {
    if (t <= 0) return 0;
    if (t >= 1) return 1;
    if (t < CORNER) return t ** 2 / (2 * CORNER * (1 - CORNER));
    if (t > 1 - CORNER) return 1 - (1 - t) ** 2 / (2 * CORNER * (1 - CORNER));
    return (t - CORNER / 2) / (1 - CORNER);
  };
  // Lines get lower as they get narrower (size ** STRETCH), so a width that
  // fell evenly down the text would draw a curve. This one falls evenly down
  // the drawing: straight sides.
  const sizeAt = (at: number) => {
    const bend = 1 - STRETCH;
    return (1 + (NECK ** bend - 1) * along((at - FULL_TO) / (NECK_FROM - FULL_TO))) ** (1 / bend);
  };

  type Text = { element: HTMLElement; canvas: HTMLCanvasElement; picture?: Picture; bent: boolean };

  // Where each point of a text goes whose top is `top` down a window `view`
  // tall.
  function inTrapezoid({ height, rows }: Picture, top: number, view: number): Place {
    const sizes: number[] = [];
    const downs = [0];
    const tall = height / rows;
    for (let row = 0; row <= rows; row += 1) {
      sizes.push(sizeAt((top + row * tall) / view));
      if (row) downs.push(downs[row - 1]! + tall * ((sizes[row - 1]! + sizes[row]!) / 2) ** STRETCH);
    }
    // It stays around its own middle.
    const start = (height - downs[rows]!) / 2;
    return (x, row, out) => {
      out.x = x * sizes[row]!;
      out.y = start + downs[row]!;
    };
  }

  onMount(() => {
    const elements = [...document.querySelectorAll<HTMLElement>(".introBody .textPoint, .introBody p.statement")];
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
        tube.draw(picture, inTrapezoid(picture, top, view), canvas, scale);
      });
    };

    const again = () => {
      for (const element of elements) if (element.classList.contains("textPoint")) boxText(element);
      if (!tube) return;
      scale = Math.min(2, window.devicePixelRatio || 1);
      for (const text of texts) {
        text.picture = tube.picture(text.element, scale, text.picture);
        if (!text.picture) continue;
        text.canvas.style.width = `${Math.ceil(text.picture.width * scale) / scale}px`;
        text.canvas.style.height = `${Math.ceil(text.picture.height * scale) / scale}px`;
      }
      draw();
    };
    const sizes = new ResizeObserver(again);
    for (const element of elements) sizes.observe(element);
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

  :global(.introBody.introBody .boxedText p) {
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
