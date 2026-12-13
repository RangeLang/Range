<script lang="ts" module>
  // A point's spacing parameters, for components that place points of
  // their own (HeldPoint's dot and Thing).
  export type PointSpace = {
    spaceAbove?: number;
    spaceBelow?: number;
    extraAbove?: string;
    extraBelow?: string;
  };
</script>

<script lang="ts">
  // One figure of a page (a shape, a code piece), a point in its list. The
  // list puts one default gap (--gap-thing) between any two of its points;
  // a point's parameters add to it, Range style: a point with none is
  // exactly one gap below the last.
  //   spaceAbove  extra space above, in default gaps (0 by default)
  //   spaceBelow  extra space below, in default gaps (0 by default)
  //   extraAbove  extra space above on top of that, any CSS length ("70vh")
  //   extraBelow  extra space below on top of that, any CSS length
  //   layer       the layer it is drawn in, over the page's own (z-index);
  //               none by default
  // The page's texts are Sveltely Texts in the same list.
  import type { Snippet } from "svelte";

  let {
    spaceAbove = 0,
    spaceBelow = 0,
    extraAbove = "0px",
    extraBelow = "0px",
    layer,
    children,
  }: {
    spaceAbove?: number;
    spaceBelow?: number;
    extraAbove?: string;
    extraBelow?: string;
    layer?: number;
    children: Snippet;
  } = $props();
</script>

<div
  class="pagePoint"
  class:layered={layer !== undefined}
  style={`--space-above: ${spaceAbove}; --space-below: ${spaceBelow}; --extra-above: ${extraAbove}; --extra-below: ${extraBelow}${layer === undefined ? "" : `; --layer: ${layer}`}`}
>
  {@render children()}
</div>

<style>
  /* Points sit in a column (display: flex), so their margins add to its gap
     and never collapse into each other. */
  .pagePoint {
    min-width: 0;
    margin-top: calc(var(--gap-thing, 48px) * var(--space-above) + var(--extra-above));
    margin-bottom: calc(var(--gap-thing, 48px) * var(--space-below) + var(--extra-below));
  }

  .layered {
    position: relative;
    z-index: var(--layer);
  }

  .pagePoint > :global(:first-child) {
    margin-top: 0;
  }

  .pagePoint > :global(:last-child) {
    margin-bottom: 0;
  }
</style>
