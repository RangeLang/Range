// Breaks a text's lines so they come closest to an upside-down triangle,
// cut off at the bottom: every way to spread the words over lines is
// weighed, and the one whose lines differ least from the triangle wins.

export type FunnelWord = { width: number; paragraph: number };

type Shape = {
  /** The widest a line may be. */
  width: number;
  /** The width the last line aims for. */
  point: number;
  space: number;
  /** A paragraph's gap, in lines. */
  paragraphGap: number;
};

/** One paragraph over lines of the wanted widths: the first word of each
    line, and how far off the lines are. */
function breakInto(words: number[], wanted: number[], { width, space }: Shape) {
  const count = words.length;
  const ends = [0];
  for (const word of words) ends.push(ends.at(-1)! + word + space);
  let costs = new Array<number>(count + 1).fill(Infinity);
  costs[0] = 0;
  const from: number[][] = [];
  for (const want of wanted) {
    const next = new Array<number>(count + 1).fill(Infinity);
    const starts = new Array<number>(count + 1).fill(0);
    for (let end = 1; end <= count; end += 1) {
      for (let start = end - 1; start >= 0; start -= 1) {
        const line = ends[end]! - ends[start]! - space;
        if (line > width) break;
        const cost = costs[start]! + (line - want) ** 2;
        if (cost < next[end]!) {
          next[end] = cost;
          starts[end] = start;
        }
      }
    }
    from.push(starts);
    costs = next;
  }
  const firsts: number[] = [];
  let at = count;
  for (let line = wanted.length - 1; line >= 0; line -= 1) {
    at = from[line]![at]!;
    firsts.unshift(at);
  }
  return { firsts, cost: costs[count]! };
}

/** The words that start a new line (a paragraph's first word never does). */
export function funnelBreaks(words: FunnelWord[], shape: Shape): number[] {
  const paragraphs: { first: number; widths: number[] }[] = [];
  words.forEach(({ width, paragraph }, index) => {
    (paragraphs[paragraph] ??= { first: index, widths: [] }).widths.push(width);
  });
  let best = { cost: Infinity, breaks: [] as number[] };

  const weigh = (counts: number[]) => {
    const lines = counts.reduce((sum, count) => sum + count, 0);
    const tall = lines - 1 + (counts.length - 1) * shape.paragraphGap;
    let down = 0;
    let cost = 0;
    const breaks: number[] = [];
    counts.forEach((count, index) => {
      const { first, widths } = paragraphs[index]!;
      const wanted = Array.from({ length: count }, (_, line) =>
        shape.width + (shape.point - shape.width) * ((down + line) / Math.max(1, tall)));
      const broken = breakInto(widths, wanted, shape);
      cost += broken.cost;
      breaks.push(...broken.firsts.slice(1).map((word) => first + word));
      down += count + shape.paragraphGap;
    });
    if (cost / lines < best.cost) best = { cost: cost / lines, breaks };
  };

  const spread = (counts: number[]) => {
    const paragraph = paragraphs[counts.length];
    if (!paragraph) return weigh(counts);
    const long = paragraph.widths.reduce((sum, width) => sum + width + shape.space, 0);
    const most = Math.min(paragraph.widths.length, Math.ceil(long / shape.point) + 1);
    for (let count = Math.ceil(long / (shape.width + shape.space)); count <= most; count += 1) {
      spread([...counts, count]);
    }
  };
  spread([]);
  return best.breaks;
}
