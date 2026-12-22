type Label = { x: number; y: number; half: number };

export function relaxColumns<T extends Label>(
  columns: T[][],
  links: { from: T; to: T; weight: number }[],
  gap = 54,
  passes = 72,
  reorder = false,
) {
  // Relax in vertical lanes. Connection counts strengthen attraction.
  // The gradient of a Gaussian around each label pushes neighbours out
  // of dense areas. Hard bounds preserve reading order and clearance.
  const nodes = columns.flat();
  for (let pass = 0; pass < passes; pass++) {
    const delta = new Map(nodes.map((n) => [n, -n.y * 0.015]));
    for (const { from, to, weight } of links) {
      // Bound the influence of long-range references on dense local groups.
      const dy = to.y - from.y;
      const pull = (reorder ? Math.tanh(dy / (gap * 6)) * gap * 6 : dy) * 0.031 * weight;
      delta.set(from, delta.get(from)! + pull);
      delta.set(to, delta.get(to)! - pull);
    }
    // The Gaussian is negligible beyond five rows. At atlas scale
    // scan a moving window instead of every pair of declarations.
    const ordered = nodes.length > 128 ? [...nodes].sort((a, b) => a.y - b.y) : nodes;
    let start = 0;
    for (const a of ordered) {
      if (ordered !== nodes) while (ordered[start].y < a.y - gap * 5) start++;
      for (let i = start; i < ordered.length; i++) {
        const b = ordered[i];
        if (ordered !== nodes && b.y > a.y + gap * 5) break;
        const dx = Math.max(0, Math.abs(b.x - a.x) - a.half - b.half);
        const dy = a.y - b.y;
        const density = Math.exp(-0.5 * ((dx / 30) ** 2 + (dy / gap) ** 2));
        delta.set(a, delta.get(a)! + 0.38 * dy * density);
      }
    }
    for (const column of columns) {
      if (reorder) column.sort((a, b) => a.y + delta.get(a)! - (b.y + delta.get(b)!));
      column.forEach((node, i) => {
        const min = i ? column[i - 1].y + gap : -Infinity;
        node.y = reorder ? (i - (column.length - 1) / 2) * gap : Math.max(min, node.y + delta.get(node)!);
      });
    }
  }
}
