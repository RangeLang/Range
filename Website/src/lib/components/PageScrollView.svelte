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

<div class="pageScrollView">
  <ScrollView
    page
    bind:viewport={view}
    contentSize={size}
    padding={0}
    scrollGradient={false}
    showIndicators={false}
    onPlace={(place) => pageScroll.place(place.y)}
  >
    <div class="page" bind:this={page}>
      {@render children()}
    </div>
  </ScrollView>
</div>

<style>
  .pageScrollView {
    position: fixed;
    inset: 0;
  }

  /* The paper lies in the scrolled content itself. The ball inverts what is
     behind it, and sees nothing further back than the view's content: with
     the paper only on the body, nearly opaque backings turned grey in space. */
  .page {
    background: var(--paper);
  }
</style>
