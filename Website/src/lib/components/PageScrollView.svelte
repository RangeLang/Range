<script lang="ts">
  // The page in Sveltely's scroll view, in place of the browser's own
  // scrolling: the view fills the window, the page is its content, and
  // where the content is drawn goes to pageScroll in the step that draws it.
  import { onDestroy, onMount, type Snippet } from "svelte";
  import { ScrollView, type ScrollViewHandle } from "sveltely";
  import { pageScroll } from "$lib/layout/page-scroll";

  let { children }: { children: Snippet } = $props();

  let view = $state<ScrollViewHandle | null>(null);
  let page: HTMLDivElement;
  // The page's own size, measured here: the view then never walks the page
  // to measure it, however much the figures in it change.
  let size = $state({ width: 0, height: 0 });

  // On a phone the browser draws the page under its bars, past the window's
  // top and bottom. The view reaches that far too, and the page starts as
  // much lower in it: every place in the page stays where it was.
  const BLEED = 140; // px, as SpaceBall's
  const bleed = typeof window !== "undefined" && window.matchMedia("(hover: none) and (pointer: coarse)").matches ? BLEED : 0;

  // A place asked for before the page is tall enough to be there (a reload
  // restoring where the reader was): gone to again as the page grows.
  let wanted: number | undefined;
  const go = (top: number, behavior?: ScrollBehavior) => {
    view?.scrollTo({ top, behavior });
    wanted = view && Math.abs(view.scrollTop - top) < 1 ? undefined : top;
  };

  const release = typeof window === "undefined"
    ? undefined
    : pageScroll.attach({
        height: () => page?.offsetHeight ?? 0,
        root: () => view?.element ?? document.querySelector(".pageScrollView [data-sveltely-scroll-viewport]"),
        bleed: () => bleed,
        scrollTo: go,
      });
  onDestroy(() => release?.());

  $effect(() => {
    void size.height;
    if (wanted !== undefined) go(wanted);
  });

  onMount(() => {
    // Any scrolling of the reader's own ends the wait.
    const forget = () => (wanted = undefined);
    for (const type of ["wheel", "pointerdown", "keydown"]) window.addEventListener(type, forget, { passive: true });
    const sizes = new ResizeObserver(() => {
      const next = { width: page.offsetWidth, height: page.offsetHeight };
      if (next.width !== size.width || next.height !== size.height) size = next;
    });
    sizes.observe(page);
    return () => {
      sizes.disconnect();
      for (const type of ["wheel", "pointerdown", "keydown"]) window.removeEventListener(type, forget);
    };
  });
</script>

<div class="pageScrollView" style:--bleed={`${bleed}px`}>
  <ScrollView
    page
    bind:viewport={view}
    contentSize={{ width: size.width, height: size.height + 2 * bleed }}
    padding={0}
    scrollGradient={false}
    showIndicators={false}
    onPlace={(place) => pageScroll.place(place.y)}
  >
    <div class="bled">
      <div class="page" bind:this={page}>
        {@render children()}
      </div>
    </div>
  </ScrollView>
</div>

<style>
  .pageScrollView {
    position: fixed;
    inset: calc(-1 * var(--bleed)) 0;
  }

  .bled {
    padding-block: var(--bleed);
  }

  /* The paper lies in the scrolled content itself. The ball inverts what is
     behind it, and sees nothing further back than the view's content: with
     the paper only on the body, nearly opaque backings turned grey in space. */
  .page {
    background: var(--paper);
  }
</style>
