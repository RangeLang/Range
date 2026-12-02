<script lang="ts">
  // The page's text comes up like a genie, out of one tube that runs up the
  // window: narrow and round at the bottom, opening along an S, and flat and
  // at full size from the middle up. All the text on the page lies on that
  // one tube, seen a little from above, so it bends as a whole, letters and
  // all, and never line by line. No timing and no memory: the tube's shape
  // depends only on the height in the window (0 the top, 1 the bottom), and
  // scrolling back rolls the text up again.
  //
  //   0 ====== FULL_TO ......... NECK_FROM ====== 1
  //       flat, full     S-curve      the tube
  //
  // A bent text is a drawing (text-tube.ts) over the page's own, which stays
  // in place, see-through, for selecting, searching and reading aloud.
  // Without WebGL the text is simply there.
  //
  // A funnel text (Point's funnel) also gets its lines broken here, into an
  // upside-down triangle.
  import { onMount } from "svelte";
  import { funnelBreaks } from "./funnel";
  import { createTextTube, type Picture, type Place } from "./text-tube";

  const FULL_TO = 0.5;
  const NECK_FROM = 0.94;
  const NECK = 0.3; // the tube's width, of the text's
  const ROUND = 1.2; // how far round the tube the text reaches each side, radians
  const FROM_ABOVE = 0.5; // how much the lines sag round the tube
  const ABOVE = 90; // px over a text that its drawing may use: the sides rise
  const STRETCH = 0.7; // 1: letters keep their proportions, 0: their height
  const FUNNEL_POINT = 12; // em, the width a funnel's last line aims for

  function wordsOf(element: HTMLElement): HTMLElement[] {
    const words: HTMLElement[] = [];
    const walker = document.createTreeWalker(element, NodeFilter.SHOW_TEXT);
    const nodes: globalThis.Text[] = [];
    while (walker.nextNode()) nodes.push(walker.currentNode as globalThis.Text);
    for (const node of nodes) {
      const parts = document.createDocumentFragment();
      for (const part of node.data.split(/(\s+)/)) {
        if (!part) continue;
        if (/^\s/.test(part)) {
          parts.append(" ");
          continue;
        }
        const word = document.createElement("span");
        word.className = "readingWord";
        word.textContent = part;
        parts.append(word);
        words.push(word);
      }
      node.replaceWith(parts);
    }
    return words;
  }

  function breakFunnel(element: HTMLElement, words: HTMLElement[]) {
    for (const old of element.querySelectorAll("br")) old.remove();
    const style = getComputedStyle(element);
    const size = parseFloat(style.fontSize);
    const paragraphs = [...element.querySelectorAll("p")];
    const text = getComputedStyle(paragraphs[0]!);
    const pen = document.createElement("canvas").getContext("2d");
    if (!pen) return;
    pen.font = `${text.fontWeight} ${text.fontSize} ${text.fontFamily}`;
    const breaks = funnelBreaks(
      words.map((word) => ({
        width: pen.measureText(word.textContent ?? "").width,
        paragraph: paragraphs.indexOf(word.closest("p")!),
      })),
      {
        width: paragraphs[0]!.clientWidth - 2,
        point: FUNNEL_POINT * size,
        space: pen.measureText(" ").width,
        paragraphGap: paragraphs[1]
          ? parseFloat(getComputedStyle(paragraphs[1]).marginTop) / parseFloat(text.lineHeight)
          : 0,
      },
    );
    for (const at of breaks) words[at]!.before(document.createElement("br"));
  }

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
      out.y = start + downs[row]! - radius * back * FROM_ABOVE;
      out.light = 1 - 0.6 * back;
    };
  }

  onMount(() => {
    const elements = [...document.querySelectorAll<HTMLElement>(".introBody .textPoint, .introBody p.statement")];
    const funnels = elements
      .filter((element) => element.classList.contains("funnel"))
      .map((element) => ({ element, words: wordsOf(element) }));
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
        tube.draw(picture, onTube(picture, top, view, reach), canvas, ABOVE, scale);
      });
    };

    const again = () => {
      for (const { element, words } of funnels) breakFunnel(element, words);
      if (!tube) return;
      scale = Math.min(2, window.devicePixelRatio || 1);
      reach = Math.max(...elements.map((element) => element.clientWidth)) / 2;
      for (const text of texts) {
        text.picture = tube.picture(text.element, scale, text.picture);
        if (!text.picture) continue;
        text.canvas.style.width = `${Math.ceil(text.picture.width * scale) / scale}px`;
        text.canvas.style.height = `${Math.ceil((text.picture.height + ABOVE) * scale) / scale}px`;
        text.canvas.style.top = `${-ABOVE}px`;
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
  :global(.readingWord) {
    display: inline-block;
  }

  :global(.introBody .textPoint),
  :global(.introBody p.statement) {
    position: relative;
  }

  :global(.tubeText) {
    position: absolute;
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
