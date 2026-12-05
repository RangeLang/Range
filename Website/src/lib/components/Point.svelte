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
  // One point of a page: a block of text or a figure (a shape, a code piece,
  // a statement). Every point sits one default gap (--gap-thing) below the
  // one before it; its parameters modify that default, Range style: a point
  // with none gets exactly the default.
  //   kind        "text" for real paragraphs (narrow, compact), "figure"
  //               for everything else (keeps its own size and width)
  //   spaceAbove  the gap above, in default gaps (1 by default)
  //   spaceBelow  extra space below, in default gaps (0 by default)
  //   extraAbove  extra space above on top of that, any CSS length ("70vh")
  //   extraBelow  extra space below on top of that, any CSS length
  //   layer       the layer it is drawn in, over the page's own (z-index);
  //               none by default
  //   measure     a text's width at most, any CSS length (the page's
  //               --text-measure by default)
  //   mask        any CSS mask over the whole point (none by default)
  // A text point's sides are padded by the page's --text-padding-inline
  // (none by default).
  import type { Snippet } from "svelte";

  let {
    kind = "figure",
    spaceAbove = 1,
    spaceBelow = 0,
    extraAbove = "0px",
    extraBelow = "0px",
    layer,
    measure,
    mask,
    children,
  }: {
    kind?: "text" | "figure";
    spaceAbove?: number;
    spaceBelow?: number;
    extraAbove?: string;
    extraBelow?: string;
    layer?: number;
    measure?: string;
    mask?: string;
    children: Snippet;
  } = $props();
</script>

<div
  class="pagePoint"
  class:textPoint={kind === "text"}
  class:layered={layer !== undefined}
  style={`--space-above: ${spaceAbove}; --space-below: ${spaceBelow}; --extra-above: ${extraAbove}; --extra-below: ${extraBelow}${layer === undefined ? "" : `; --layer: ${layer}`}${measure === undefined ? "" : `; max-width: ${measure}`}${mask === undefined ? "" : `; -webkit-mask: ${mask}; mask: ${mask}`}`}
>
  {@render children()}
</div>

<style>
  /* Points sit in a column (display: flex), so their margins add up and
     never collapse into each other. */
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

  /* Text: the page's paragraphs, a narrow, compact measure, centred. Its
     paragraph's own look is the Text's (Text.svelte). */
  .textPoint {
    box-sizing: border-box;
    width: 100%;
    max-width: var(--text-measure, 32em);
    margin-inline: auto;
    padding-inline: var(--text-padding-inline, 0px);
    font-size: var(--text-size, 14px);
  }
</style>
