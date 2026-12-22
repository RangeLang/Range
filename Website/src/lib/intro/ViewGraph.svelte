<script lang="ts">
  import { onMount } from "svelte";
  import { pageScroll } from "sveltely";
  import { getIntroduction } from "./introduction";
  import snapshot from "./declarations.json?url";
  import type { declarationMap } from "./declaration-map";

  const { places, song } = getIntroduction()!;
  let graph: HTMLDivElement;
  let canvas: HTMLCanvasElement;
  let lights: HTMLCanvasElement;

  onMount(() => {
    const reduced = matchMedia("(prefers-reduced-motion: reduce)");
    const controller = new AbortController();
    let map: ReturnType<typeof declarationMap> | undefined;
    let start = 0, travel = 0, viewport = 0, overview = 1;
    let loading = false, visible = false, running = false, dirty = true, frame = 0, last = 0;
    function ease(fraction: number) {
      const t = Math.max(0, Math.min(1, fraction));
      return t * t * (3 - 2 * t);
    }
    function paint(now: number) {
      frame = 0;
      if (!map || !visible || document.hidden) return;
      if (dirty) {
        const lens = map.project(overview);
        graph.style.setProperty("--lens", lens + "px");
        dirty = false;
      }
      if (!running) return;
      map.tick(Math.min(50, Math.max(0, now - last)), overview);
      last = now;
      frame = requestAnimationFrame(paint);
    }
    function schedule() {
      if (frame || !visible || !map || document.hidden) return;
      last = performance.now();
      frame = requestAnimationFrame(paint);
    }
    function draw() {
      const distance = pageScroll.y - start;
      const offset = Math.max(0, Math.min(travel, distance));
      song.setGraphSpace(ease((distance + viewport) / (viewport + travel)));
      // Use the same distance as the projection for both scroll owners.
      // A direct anchor can arrive before observers see the transformed page.
      if (!loading && distance > -3 * viewport && distance < travel + 2 * viewport) void load();
      // The top of the canvas scrolls into view well before its centre.
      const startPulse = !reduced.matches && distance >= -viewport * 0.42;
      const entering = !visible || (startPulse && !running);
      if (running && !startPulse) map?.reset();
      running = startPulse;
      visible = distance > -viewport && distance < travel + viewport;
      const next = travel ? ease(offset / travel) : 1;
      if (next === overview && !dirty) {
        if (entering && visible) schedule();
        return;
      }
      overview = next;
      graph.style.setProperty("--focus-offset", offset + "px");
      dirty = true;
      schedule();
    }
    function measure() {
      const box = graph.getBoundingClientRect();
      viewport = canvas.getBoundingClientRect().height;
      start = box.top + pageScroll.y;
      travel = reduced.matches ? 0 : Math.max(0, box.height - viewport);
      dirty = true;
      draw();
    }
    const sizes = new ResizeObserver(measure);
    sizes.observe(graph.closest("range-essay-page") ?? graph);
    sizes.observe(canvas);
    const unsubscribe = pageScroll.subscribe(draw);
    async function load() {
      loading = true;
      try {
        const [module, data] = await Promise.all([
          import("./declaration-map"),
          fetch(snapshot, { signal: controller.signal }).then(response => {
            if (!response.ok) throw Error("Range graph " + response.status);
            return response.json();
          }),
        ]);
        if (controller.signal.aborted) return;
        map = module.declarationMap(data, canvas, lights);
        measure();
        map.prepare(reduced.matches, controller.signal);
      } catch (error) {
        if (!controller.signal.aborted) console.error("Could not load the Range graph", error);
      }
    }
    reduced.addEventListener("change", measure);
    document.addEventListener("visibilitychange", schedule);
    measure();
    return () => {
      controller.abort();
      cancelAnimationFrame(frame);
      unsubscribe();
      sizes.disconnect();
      reduced.removeEventListener("change", measure);
      document.removeEventListener("visibilitychange", schedule);
      song.setGraphSpace(0);
    };
  });
</script>

<div id="integer-map" class="graph" bind:this={graph} {@attach places.at("viewGraph")}>
  <div class="stage" role="img"
      aria-label="The @main macro connects to Block at the center of a map of Range’s language, compiler, and standard library. Lines show containment and references. Lights split at connected declarations.">
    <canvas bind:this={canvas} aria-hidden="true"></canvas>
    <canvas class="lights" bind:this={lights} aria-hidden="true"></canvas>
  </div>
</div>

<style>
  .graph {
    width: 100vw;
    margin-left: calc(50% - 50vw);
    height: calc(var(--intro-height, 100dvh) + 100svh);
  }
  .stage {
    height: var(--intro-height, 100dvh);
    position: relative;
    translate: 0 var(--focus-offset, 0px);
    pointer-events: none;
    mask-image: radial-gradient(circle var(--lens, 0px) at center,
      black 60%, rgb(0 0 0 / .99) 71%, rgb(0 0 0 / .93) 80%,
      rgb(0 0 0 / .79) 87%, rgb(0 0 0 / .55) 92%,
      rgb(0 0 0 / .21) 96%, rgb(0 0 0 / .04) 98.5%, transparent 100%);
    /* Undo the colour transform applied over the page by SpaceBall. */
    filter: brightness(.76923) hue-rotate(180deg) invert(1);
  }
  :global(.nativeIntro) .stage {
    position: sticky;
    top: 0;
    translate: none;
  }
  canvas {
    position: absolute;
    inset: 0;
    width: 100%;
    height: 100%;
  }
  @media (prefers-reduced-motion: reduce) {
    .graph { height: var(--intro-height, 100dvh); }
    .lights { visibility: hidden; }
  }
</style>
