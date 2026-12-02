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
  //   funnel      a text whose lines narrow toward the point below it, an
  //               upside-down triangle (ReadingText breaks the lines)
  //   spaceAbove  the gap above, in default gaps (1 by default)
  //   spaceBelow  extra space below, in default gaps (0 by default)
  //   extraAbove  extra space above on top of that, any CSS length ("70vh")
  //   extraBelow  extra space below on top of that, any CSS length
  import type { Snippet } from "svelte";

  let {
    kind = "figure",
    funnel = false,
    spaceAbove = 1,
    spaceBelow = 0,
    extraAbove = "0px",
    extraBelow = "0px",
    children,
  }: {
    kind?: "text" | "figure";
    funnel?: boolean;
    spaceAbove?: number;
    spaceBelow?: number;
    extraAbove?: string;
    extraBelow?: string;
    children: Snippet;
  } = $props();
</script>

<div
  class="pagePoint"
  class:textPoint={kind === "text"}
  class:funnel
  style={`--space-above: ${spaceAbove}; --space-below: ${spaceBelow}; --extra-above: ${extraAbove}; --extra-below: ${extraBelow}`}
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

  .pagePoint > :global(:first-child) {
    margin-top: 0;
  }

  .pagePoint > :global(:last-child) {
    margin-bottom: 0;
  }

  /* Text: the page's paragraphs, a narrow, compact measure, centred. */
  .textPoint {
    box-sizing: border-box;
    width: 100%;
    max-width: var(--text-measure, 32em);
    margin-inline: auto;
    font-size: var(--text-size, 14px);
  }

  /* Wider at the top, since it gives up its corners below. */
  .textPoint.funnel {
    max-width: 36em;
  }

  .textPoint :global(p) {
    margin: 0;
    font-size: inherit;
    line-height: var(--text-leading, 1.62);
  }

  .textPoint :global(p + p) {
    margin-top: var(--text-paragraph-gap, 0.85em);
  }
</style>
