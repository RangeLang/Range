// Sets a text as a full box: every line, the last one too, runs from the left
// edge to the right. The box's width, each paragraph's tracking (a little
// looser or tighter) and the line breaks are chosen
// together, so that the spaces between words have to open as little and as
// evenly as possible (the browser then opens them: text-align justify).

const TRACKING = [0, -0.004, 0.004, -0.008, 0.008, -0.012, 0.012, -0.016, 0.016, -0.02, 0.02, 0.025]; // em

type Word = { node: Text; at: number; width: number; letters: number };

/** The paragraph's words, each measured in the type it is set in. Pieces with
    no space between them are one word, and so is a phrase that may not break. */
function wordsOf(paragraph: HTMLElement, pen: CanvasRenderingContext2D): Word[] {
  const words: Word[] = [];
  let open = false; // the last word may go on in the next piece
  const walker = document.createTreeWalker(paragraph, NodeFilter.SHOW_TEXT);
  while (walker.nextNode()) {
    const node = walker.currentNode as Text;
    const { fontStyle, fontWeight, fontSize, fontFamily, whiteSpace } = getComputedStyle(node.parentElement!);
    pen.font = `${fontStyle} ${fontWeight} ${fontSize} ${fontFamily}`;
    for (const { 0: piece, index } of node.data.matchAll(whiteSpace === "nowrap" ? /.+/gs : /\s+|\S+/g)) {
      if (/^\s/.test(piece)) {
        open = false;
        continue;
      }
      const width = pen.measureText(piece).width;
      if (open) {
        words.at(-1)!.width += width;
        words.at(-1)!.letters += piece.length;
      }
      else words.push({ node, at: index, width, letters: piece.length });
      open = true;
    }
  }
  return words;
}

/** The breaks that open the spaces least in a box `width` wide. */
function breakInto(words: Word[], width: number, space: number, tracking: number) {
  const costs = [0];
  const starts = [0];
  for (let end = 1; end <= words.length; end += 1) {
    costs[end] = Infinity;
    let line = -space;
    for (let start = end - 1; start >= 0; start -= 1) {
      line += words[start]!.width + words[start]!.letters * tracking + space;
      if (line > width) break;
      const gaps = end - start - 1;
      // How much wider each space gets, in spaces. A lone word cannot fill a line.
      const opened = gaps ? (width - line) / gaps / space : 10;
      const cost = costs[start]! + opened ** 3 + opened ** 2 / 4;
      if (cost < costs[end]!) {
        costs[end] = cost;
        starts[end] = start;
      }
    }
  }
  const firsts: number[] = [];
  for (let at = starts[words.length]!; at > 0; at = starts[at]!) firsts.push(at);
  return { cost: costs[words.length]!, lines: firsts.length + 1, firsts }; // the last line's first
}

/** Boxes texts, all their paragraphs to one width. A text is a block of
    paragraphs or a paragraph by itself, which is left as it is if it is a
    single line. Can be called again. */
export function boxText(texts: HTMLElement[], narrowest = 0.7) {
  const pen = document.createElement("canvas").getContext("2d");
  if (!pen) return;
  const leave = (text: HTMLElement) => {
    text.classList.remove("boxedText");
    text.style.removeProperty("--box-width");
  };
  const blocks = texts.flatMap((text) => {
    const alone = text.matches("p, blockquote");
    const paragraphs = alone ? [text] : [...text.querySelectorAll("p")];
    if (!paragraphs.length) return [];
    text.classList.add("boxedText");
    for (const paragraph of paragraphs) {
      for (const old of paragraph.querySelectorAll("br.boxed")) old.remove();
      paragraph.normalize();
      paragraph.style.letterSpacing = "";
    }
    if (alone) text.style.setProperty("--box-width", "100%"); // all the room it has
    const style = getComputedStyle(paragraphs[0]!);
    const size = parseFloat(style.fontSize);
    const set = parseFloat(style.letterSpacing) || 0; // px, the tracking it already has
    pen.font = `${style.fontWeight} ${style.fontSize} ${style.fontFamily}`;
    const space = pen.measureText(" ").width + set;
    const inside = getComputedStyle(text);
    const edges = parseFloat(inside.paddingLeft) + parseFloat(inside.paddingRight);
    const widest = Math.floor(text.clientWidth - edges);
    // What the box's width holds besides the words.
    const around = alone ? edges + text.offsetWidth - text.clientWidth : 0;
    const all = paragraphs.map((paragraph) => wordsOf(paragraph, pen));
    for (const word of all.flat()) word.width += word.letters * set;
    if (alone && all[0]!.reduce((line, word) => line + word.width + space, -space) <= widest) {
      leave(text);
      return [];
    }
    return [{ text, widest, around, lines: paragraphs.map((paragraph, index) => ({ paragraph, words: all[index]!, size, set, space })) }];
  });
  if (!blocks.length) return;
  const all = blocks.flatMap(({ lines }) => lines);
  const widest = Math.min(...blocks.map((block) => block.widest));

  let best: { cost: number; width: number; fits: { firsts: number[]; tracking: number }[] } | undefined;
  for (let width = widest; width >= widest * narrowest; width -= 2) {
    let cost = 0;
    const fits = all.map(({ words, size, space }) => {
      let fit = { cost: Infinity, firsts: [] as number[], tracking: 0 };
      for (const tracking of TRACKING) {
        const broken = breakInto(words, width - 1, space + tracking * size, tracking * size);
        const each = broken.cost / broken.lines + Math.abs(tracking);
        if (each < fit.cost) fit = { cost: each, firsts: broken.firsts, tracking };
      }
      cost = Math.max(cost, fit.cost);
      return fit;
    });
    if (!best || cost < best.cost) best = { cost, width, fits };
  }
  if (!best || !Number.isFinite(best.cost)) {
    for (const { text } of blocks) leave(text);
    return;
  }
  for (const { text, around } of blocks) text.style.setProperty("--box-width", `${best.width + around}px`);
  best.fits.forEach(({ firsts, tracking }, index) => {
    const { paragraph, words, size, set } = all[index]!;
    paragraph.style.letterSpacing = tracking ? `${set + tracking * size}px` : "";
    // From the end, so the words before keep their places.
    for (const first of firsts) {
      const { node, at } = words[first]!;
      const br = document.createElement("br");
      br.className = "boxed";
      (at ? node.splitText(at) : node).before(br);
    }
  });
}
