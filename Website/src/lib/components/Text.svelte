<script lang="ts">
  // A text of the page: one paragraph, a point of its own, drawn by
  // Sveltely's Text. Every word the page says outside a figure is one of
  // these, so all of them are set the same way: as full boxes, all to the
  // width of the page's TextBoxGroup (Sveltely's Text `box`), and softened at
  // the window's ends (ReadingText).
  //   statement   a line that stands as a figure: it keeps its own size and
  //               width, where a plain text is the page's narrow measure; a
  //               statement that fits on one line is left as it is
  //   name        what this text is to the page ("opening"): data-text, and
  //               its place in the introduction's places
  //   layer       the layer its point is drawn in (Point's)
  // The point's spacing parameters are Point's; data attributes go on the
  // paragraph. Sveltely's Text takes no class.
  import type { Snippet } from "svelte";
  import { Text as SveltelyText } from "sveltely";
  import Point, { type PointSpace } from "$lib/components/Point.svelte";
  import { getIntroduction } from "$lib/intro/introduction";
  import type { PlaceName } from "$lib/intro/places";

  let {
    statement = false,
    name,
    spaceAbove,
    spaceBelow,
    extraAbove,
    extraBelow,
    layer,
    children,
    ...rest
  }: PointSpace & {
    statement?: boolean;
    name?: PlaceName;
    layer?: number;
    children: Snippet;
    [data: `data-${string}`]: string | undefined;
  } = $props();

  // Only the parameters that were given: Point's defaults stand for the rest.
  const space = $derived(
    Object.fromEntries(
      Object.entries({ spaceAbove, spaceBelow, extraAbove, extraBelow }).filter(([, value]) => value !== undefined),
    ) as PointSpace,
  );

  // In the introduction every text is among its places' texts, and a named
  // one is there under its name too: the text itself, its point (or a
  // statement's paragraph, which is a figure).
  const places = getIntroduction()?.places;
  const place = (set: HTMLElement) => {
    const element = statement ? set.firstElementChild : set.parentElement;
    if (!places || !element) return;
    const leave = [places.among("texts")(element), name ? places.at(name)(element) : undefined];
    return () => leave.forEach((left) => left?.());
  };
</script>

<Point kind={statement ? "figure" : "text"} {layer} {...space}>
  <div class="set" {@attach place}>
    <SveltelyText as="p" display="block" box={statement ? "wrapped" : true} data-statement={statement ? "" : undefined} data-text={name} {...rest}>{@render children()}</SveltelyText>
  </div>
</Point>

<style>
  /* Sveltely's Text has no margin of its own and takes the colour around
     it: the paragraph is centred, and coloured, by what holds it. */
  .set {
    display: grid;
    justify-items: center;
    color: oklch(0.4 0.004 255);
  }

  /* As wide as its room allows, unless the page gives it a width. */
  .set :global(:where(p)) {
    width: 100%;
  }

  /* Some room to choose the box's width in. */
  :global(.textPoint:has(> .set > p[data-sveltely-box="set"])) {
    max-width: 37em;
  }

  /* Until the text is boxed it is not shown: it never arrives unboxed and
     then jumps. If that never happens (no scripting), it is shown as it is
     after a moment. */
  .set :global(p[data-sveltely-box="pending"]) {
    visibility: hidden;
    animation: textUnboxed 0s 3s forwards;
  }

  @keyframes textUnboxed {
    to {
      visibility: visible;
    }
  }
</style>
