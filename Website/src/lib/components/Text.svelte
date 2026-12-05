<script lang="ts">
  // A text of the page: one paragraph, a point of its own, drawn by
  // Sveltely's Text. Every word the page says outside a figure is one of
  // these, so all of them are set the same way: in the page's serif, at its
  // text size and leading (--text-size, --text-leading), centred and
  // balanced; as full boxes, all to the width of the page's TextBoxGroup
  // (Sveltely's Text `box`), hidden until they are boxed; and softened at the
  // window's ends (ReadingText). On a phone a box leaves a line it did not
  // break itself centred and balanced.
  //   statement   a line that stands as a figure: it keeps its own size and
  //               width, where a plain text is the page's narrow measure; a
  //               statement that fits on one line is left as it is
  //   backed      drawn on a soft, nearly opaque white backing, as wide as
  //               its words, over what passes under it (the whirlpool's
  //               arms, layer 1)
  //   name        what this text is to the page ("opening"): data-text, and
  //               its place in the introduction's places
  //   layer       the layer its point is drawn in (Point's)
  // The point's spacing parameters are Point's; data attributes go on the
  // paragraph. Sveltely's Text takes no class.
  import type { Snippet } from "svelte";
  import { MediaQuery } from "svelte/reactivity";
  import { Text as SveltelyText, type TextBoxLook } from "sveltely";
  import Point, { type PointSpace } from "$lib/components/Point.svelte";
  import { getIntroduction } from "$lib/intro/introduction";
  import type { PlaceName } from "$lib/intro/places";

  let {
    statement = false,
    backed = false,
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
    backed?: boolean;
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

  // A phone: the page's own (max-width: 640px).
  const phone = new MediaQuery("max-width: 640px");

  // Where its box is, and the mask that softens it at the window's ends.
  let boxState = $state<TextBoxLook["state"]>("pending");
  let mask = $state<string>();

  // A plain text, once boxed, has some room to choose the box's width in.
  const measure = $derived(!statement && boxState === "set" ? "37em" : undefined);

  // In the introduction every text is among its places' texts, and a named
  // one is there under its name too: the text itself, its point (or a
  // statement's paragraph, which is a figure).
  const places = getIntroduction()?.places;
  const place = (set: HTMLElement) => {
    const element = statement ? set.firstElementChild : set.parentElement;
    if (!places || !element) return;
    const soften = (next: string | undefined) => {
      if (next !== mask) mask = next;
    };
    const leave = [places.text(soften, name)(element), name ? places.at(name)(element) : undefined];
    return () => leave.forEach((left) => left?.());
  };

  // The backing: the same white as the page's other backed pieces.
  const backing = "rgb(255 255 255 / 0.93)";
</script>

<Point kind={statement ? "figure" : "text"} {layer} {measure} mask={statement ? undefined : mask} {...space}>
  <div class="set" {@attach place}>
    <SveltelyText
      as="p"
      display="block"
      width={backed ? undefined : "fill"}
      maxWidth={statement ? "32em" : undefined}
      fontSize="var(--text-size, 14px)"
      lineHeight="var(--text-leading, 1.62)"
      textAlign="center"
      balance
      box={statement ? "wrapped" : true}
      boxAlign={phone.current ? "own" : "justify"}
      hiddenUntilBoxed
      bind:boxState
      mask={statement ? mask : undefined}
      position={backed ? "relative" : undefined}
      zIndex={backed ? 2 : undefined}
      background={backed ? backing : undefined}
      borderRadius={backed ? 0 : undefined}
      shadow={backed ? `0 0 36px 28px ${backing}` : undefined}
      data-text={name}
      {...rest}>{@render children()}</SveltelyText>
  </div>
</Point>

<style>
  /* Sveltely's Text has no margin of its own and takes the colour and the
     typeface around it: the paragraph is centred, coloured and set in the
     page's serif by what holds it. */
  .set {
    display: grid;
    justify-items: center;
    color: oklch(0.4 0.004 255);
    font-family: var(--font-range-serif);
  }
</style>
