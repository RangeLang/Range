<script lang="ts">
  // The page's text comes up like a genie, out of one tube that runs up the
  // window: narrow and round at the bottom, opening along an S, and flat and
  // at full size from the middle up. All the text on the page lies on that
  // one straight tube, seen head-on: the lines stay level, and the text
  // narrows as a whole, letters and all, never line by line. No timing and no
  // memory: the tube's shape depends only on the height in the window (0 the
  // top, 1 the bottom), and scrolling back rolls the text up again.
  //
  //   0 ====== FULL_TO ......... NECK_FROM ====== 1
  //       flat, full     S-curve      the tube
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
  const NECK_FROM = 0.92;
  const NECK = 0.68; // the tube's width, of the text's
  const ROUND = 0.6; // how far round the tube the text reaches each side, radians
  const STRETCH = 0.7; // 1: letters keep their proportions, 0: their height

  const smooth = (t: number) => {
    const bounded = Math.max(0, Math.min(1, t));
    return bounded * bounded * (3 - 2 * bounded);
  };
  const sizeAt = (at: number) => NECK + (1 - NECK) * smooth((NECK_FROM - at) / (NECK_FROM - FULL_TO));

  type Text = { element: HTMLElement; canvas: HTMLCanvasElement; picture?: Picture; bent: boolean };

  // Where each point of a text goes whose top is `top` down a window `view`
  // tall. `reach`: half the width of the column of text, the same for all.
  function onTube({ height, rows }: Picture, top: number, view: number, reach: number): Place {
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
      const size = sizes[row]!;
      const round = ROUND * (1 - size) / (1 - NECK);
      const angle = (x / reach) * round;
      const radius = round > 0.001 ? (reach * size) / round : 0;
      const back = 1 - Math.cos(angle);
      out.x = radius ? radius * Math.sin(angle) : x * size;
      out.y = start + downs[row]!;
      out.light = 1 - 0.6 * back;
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
    let reach = 0;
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
        tube.draw(picture, onTube(picture, top, view, reach), canvas, scale);
      });
    };

    const again = () => {
      for (const element of elements) if (element.classList.contains("textPoint")) boxText(element);
      if (!tube) return;
      scale = Math.min(2, window.devicePixelRatio || 1);
      reach = Math.max(...elements.map((element) => element.clientWidth)) / 2;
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
