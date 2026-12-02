<script lang="ts">
  // The page's text comes up like a genie: out of a narrow neck at the
  // bottom of the window, widening line by line along an S, until it has its
  // full size. It only ever grows: a line keeps the largest size it has had,
  // whichever way the page is scrolled after that. No timing: the size comes
  // from the line's height in the window (0 the top, 1 the bottom):
  //
  //   0 ============ FULL_TO ............ 1
  //     full size       NECK to full, S-curve
  //
  // Full size is the page's own layout, so nothing is ever pushed into its
  // neighbours. A smaller line shrinks toward the middle of the page, and
  // the lines of one text close up around that text's own middle.
  import { onMount } from "svelte";

  const FULL_TO = 0.46;
  const NECK = 0.42;

  type Line = { words: { element: HTMLElement; x: number }[]; y: number; size: number };
  type Text = { element: HTMLElement; lines: Line[]; grown: boolean };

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

  const smooth = (t: number) => {
    const bounded = Math.max(0, Math.min(1, t));
    return bounded * bounded * (3 - 2 * bounded);
  };
  const sizeAt = (at: number) => NECK + (1 - NECK) * smooth((1 - at) / (1 - FULL_TO));

  onMount(() => {
    if (window.matchMedia("(prefers-reduced-motion: reduce)").matches) return;
    const texts = [...document.querySelectorAll<HTMLElement>(".introBody .textPoint, .introBody p.statement")]
      .map((element) => ({
        words: wordsOf(element),
        text: { element, lines: [], grown: false } as Text,
      }));

    // The lines as they lie at full size.
    const measure = ({ words, text }: (typeof texts)[number]) => {
      for (const word of words) word.style.transform = "";
      const box = text.element.getBoundingClientRect();
      const width = document.documentElement.clientWidth;
      const lines: Line[] = [];
      for (const element of words) {
        const bounds = element.getBoundingClientRect();
        const y = bounds.top + bounds.height / 2 - box.top;
        let line = lines.at(-1);
        if (!line || Math.abs(line.y - y) > bounds.height / 2) {
          line = { words: [], y, size: text.lines[lines.length]?.size ?? NECK };
          lines.push(line);
        }
        line.words.push({ element, x: bounds.left + bounds.width / 2 - width / 2 });
      }
      text.lines = lines;
    };

    const draw = () => {
      const tall = window.innerHeight;
      const tops = texts.map(({ text }) => text.element.getBoundingClientRect().top);
      texts.forEach(({ text }, index) => {
        const top = tops[index]!;
        if (text.grown || !text.lines.length) return;
        const sizes = text.lines.map((line) => (line.size = Math.max(line.size, sizeAt((top + line.y) / tall))));
        text.grown = sizes.every((size) => size === 1);
        // Each gap between two lines closes with the two.
        const places = [0];
        for (let at = 1; at < sizes.length; at += 1) {
          const gap = text.lines[at]!.y - text.lines[at - 1]!.y;
          places.push(places[at - 1]! + (gap * (sizes[at - 1]! + sizes[at]!)) / 2);
        }
        const first = text.lines[0]?.y ?? 0;
        const last = text.lines.at(-1)?.y ?? 0;
        const start = (first + last - places.at(-1)!) / 2;
        text.lines.forEach((line, at) => {
          const size = sizes[at]!;
          const down = start + places[at]! - line.y;
          for (const { element, x } of line.words) {
            element.style.transform = size === 1 && Math.abs(down) < 0.01
              ? ""
              : `translate(${(x * (size - 1)).toFixed(2)}px, ${down.toFixed(2)}px) scale(${size.toFixed(4)})`;
          }
        });
      });
    };

    const again = () => {
      texts.forEach(measure);
      draw();
    };
    const sizes = new ResizeObserver(again);
    for (const { text } of texts) sizes.observe(text.element);
    void document.fonts?.ready.then(again);
    window.addEventListener("scroll", draw, { passive: true });
    // (A phone's address bar coming or going measures nothing again.)
    window.addEventListener("resize", draw);
    return () => {
      sizes.disconnect();
      window.removeEventListener("scroll", draw);
      window.removeEventListener("resize", draw);
    };
  });
</script>

<style>
  :global(.readingWord) {
    display: inline-block;
  }
</style>
