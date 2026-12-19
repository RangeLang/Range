<script lang="ts">
  import { onMount } from "svelte";
  import { pageScroll } from "$lib/layout/page-scroll";
  import { getIntroduction } from "$lib/intro/introduction";

  const { places, song } = getIntroduction()!;
  let figure: HTMLElement;
  let drawing: SVGSVGElement;
  let phase = $state(0);
  type Stop = { y: number; opacity: number };
  let fades = $state.raw<Stop[][]>([[], [], []]);
  let lineEnd = $state(0);
  // At the apex the stage fills one viewport. Further scrolling moves
  // the completed figure, its trails and the paragraphs together.
  const riseEnd = 0.9;
  const travel = 1.2 * riseEnd;
  let stage: HTMLDivElement;
  let offset = $state(0);
  let progress = $state(0);
  let trailLength = $state(0);

  let animate = $state(false);
  $effect(() => {
    if (!animate || !song.playing) return;
    let frame = requestAnimationFrame(sweep);
    function sweep(now: number) {
      phase = song.trianglePhase(now);
      frame = requestAnimationFrame(sweep);
    }
    return () => cancelAnimationFrame(frame);
  });

  onMount(() => {
    const reduced = matchMedia("(prefers-reduced-motion: reduce)");
    const sections = [
      "metaprogramming", "macros", "requirement", "requirementText",
      "graphQuestion",
    ] as const;
    // Measure the ink in each column on layout changes only. Merge nearby
    // rows so that consecutive lines of prose share one quiet stretch.
    let scale = 0;
    let figureTop = 0;
    let statementCenter = 0;
    let viewport = 0;
    function measure() {
      const bounds = figure.getBoundingClientRect();
      viewport = stage.getBoundingClientRect().height;
      figureTop = bounds.top + pageScroll.y;
      const statement = places.get("understand")?.getBoundingClientRect();
      statementCenter = statement ? statement.top + pageScroll.y + statement.height / 2 : figureTop;
      const box = drawing.getBoundingClientRect();
      scale = box.width / 320;
      const graph = places.get("viewGraph");
      if (!scale || !graph) return;
      // At release the SVG is centered in the final viewport of the figure.
      const center = bounds.bottom - viewport / 2;
      const y = (screen: number) => (screen - center) / scale;
      lineEnd = y(graph.getBoundingClientRect().top);
      const ranges = document.createRange();
      const ink = sections.flatMap(name => {
        const element = places.get(name);
        if (!element) return [];
        const nodes = document.createTreeWalker(element, NodeFilter.SHOW_TEXT);
        const rects: DOMRect[] = [];
        for (let node = nodes.nextNode(); node; node = nodes.nextNode()) {
          if (!node.textContent?.trim()) continue;
          ranges.selectNodeContents(node);
          rects.push(...ranges.getClientRects());
        }
        return rects;
      });
      fades = [-110, 110, 0].map(column => {
        const x = box.left + box.width / 2 + column * scale;
        const rows = ink.filter(rect => rect.left < x + 8 && rect.right > x - 8)
          .sort((a, b) => a.top - b.top);
        const spans: { top: number; bottom: number }[] = [];
        for (const rect of rows) {
          const previous = spans[spans.length - 1];
          if (previous && rect.top - previous.bottom < 80) previous.bottom = Math.max(previous.bottom, rect.bottom);
          else spans.push({ top: rect.top, bottom: rect.bottom });
        }
        const stops: Stop[] = [];
        let last = labelBottom;
        for (const span of spans) {
          const start = y(span.top - 7);
          const end = y(span.bottom + 7);
          if (start > last) {
            // Keep short gaps as quiet as the code. Only long stretches
            // of empty space bring the trails back into view.
            const lift = ease(start - last, 60, 250);
            stops.push({ y: (last + start) / 2, opacity: 0.055 + 0.085 * lift });
          }
          stops.push({ y: start, opacity: 0.055 }, { y: end, opacity: 0.055 });
          last = end;
        }
        return stops;
      });
      follow();
    }
    function follow() {
      // The scroll view has just moved the page. Don't force layout to
      // read back a translation it already supplied.
      const top = figureTop - pageScroll.y;
      if (!viewport) return;
      const distance = Math.max(0, -top);
      offset = reduced.matches ? 0 : Math.min(distance, travel * viewport);
      progress = reduced.matches ? 1 : riseEnd * Math.min(1, distance / (travel * viewport));
      // Each pixel scrolled moves the base up one pixel and the tips down one.
      trailLength = reduced.matches ? lineEnd : scale ? Math.min(lineEnd, 2 * (distance - offset) / scale) : 0;
      // With a static tetrahedron, restore the mix as it enters the centre.
      const entry = ease(0.5 - top / viewport, 0, 0.5);
      // Bend after the statement crosses centre, then release as Macro rises.
      const start = statementCenter - viewport / 2;
      const peak = figureTop - (reduced.matches ? viewport / 2 : 0);
      const bend = ease(pageScroll.y, start, Math.max(start + 1, peak));
      const release = reduced.matches ? entry : projectedLift;
      song.setMacroRise(reduced.matches ? entry : rise, bend * (1 - release));
      animate = !reduced.matches && top + offset < viewport && top + offset + viewport > 0;
    }
    const resize = new ResizeObserver(measure);
    const page = figure.closest("range-essay-page");
    if (page) resize.observe(page);
    resize.observe(figure);
    resize.observe(drawing);
    for (const name of [...sections, "understand", "viewGraph"] as const) {
      const element = places.get(name);
      if (element) resize.observe(element);
    }
    const unsubscribe = pageScroll.subscribe(follow);
    reduced.addEventListener("change", follow);
    measure();
    return () => {
      unsubscribe();
      resize.disconnect();
      reduced.removeEventListener("change", follow);
      song.setMacroRise(0, 0);
    };
  });

  function ease(t: number, start: number, end: number) {
    const x = Math.min(1, Math.max(0, (t - start) / (end - start)));
    return x * x * (3 - 2 * x);
  }

  // The triangle's original edge is 220. Its circumradius and the height
  // of a regular tetrahedron with that same edge follow from it.
  const stroke = 2.6;
  // Open up the gaps near Macro, then keep the original rhythm to the base.
  const macroDashes = "5 23 5 20 5 17 5 14 5 11 5 9 5 7" + " 5 6".repeat(20);
  const radius = 220 / Math.sqrt(3);
  const macro = $derived(ease(progress, 0.02, 0.19));
  const edges = $derived(ease(progress, 0.14, 0.48));
  const turn = $derived(ease(progress, 0.12, 0.88));
  const rise = $derived(ease(progress, 0.19, riseEnd));
  // A sixth-turn brings Enum forward. All three original corners
  // remain visible below Macro, with Construct and Function at equal depth.
  const finalPitch = 70 * Math.PI / 180;
  const pitch = $derived(turn * finalPitch);
  const labelBottom = 63 + radius * Math.cos(finalPitch) + 23;

  function project(x: number, y: number, z: number) {
    return { x, y: 26 + 37 * rise + y * Math.cos(pitch) - z * Math.sin(pitch) };
  }

  const base = $derived(["Construct", "Function", "Enum"].map((name, i) => {
    const angle = i * Math.PI * 2 / 3 - Math.PI / 3 * turn;
    return { name, ...project(radius * Math.sin(angle), -radius * Math.cos(angle), 0) };
  }));
  const tip = $derived(project(0, 0, radius * Math.SQRT2 * rise));
  // Match cents to the visible tip-to-base distance, excluding the whole
  // figure's translation. Both the rise and the rotation shape its speed.
  const projectedLift = $derived(rise * Math.sin(pitch) / Math.sin(finalPitch));
  const labelShift = $derived(ease(turn, 0.12, 0.83));
  // Travel one edge per beat, easing into each corner like the first triangle.
  const head = $derived(Math.floor(phase) + ease(phase % 1, 0, 1));
  const reach = $derived(40 + 39 * ease(Math.abs(head % 1 - 0.5), 0.08, 0.5));
  // Unroll each edge around the nearest copy of the beat on the closed
  // perimeter. A gradient can continue around a corner without crossing space.
  const segments = $derived(base.map((a, i) => {
    const b = base[(i + 1) % base.length];
    const dx = b.x - a.x, dy = b.y - a.y;
    const t = head - i - base.length * Math.round((head - i - 0.5) / base.length);
    const radius = reach / Math.hypot(dx, dy);
    return {
      a, b,
      x1: a.x + dx * (t - radius), y1: a.y + dy * (t - radius),
      x2: a.x + dx * (t + radius), y2: a.y + dy * (t + radius),
    };
  }));
</script>

<figure bind:this={figure} style:--travel={travel} aria-label="Macro rises above Construct, Function and Enum to form a tetrahedron">
  <div class="stage" bind:this={stage} style:--offset={`${offset}px`}>
    <svg bind:this={drawing} {@attach places.at("returningTriangle")} viewBox="-160 -164 320 328" aria-hidden="true">
      <defs>
        <!-- SpaceBall inverts the page here, so black becomes white. -->
        {#each segments as edge, i}
          <linearGradient id={`macro-sweep-${i}`} gradientUnits="userSpaceOnUse"
            x1={edge.x1} y1={edge.y1} x2={edge.x2} y2={edge.y2}>
            <stop stop-color="currentColor" />
            <stop offset=".5" stop-color="black" />
            <stop offset="1" stop-color="currentColor" />
          </linearGradient>
        {/each}
        {#each base as p, i}
          <linearGradient id={`macro-edge-${i}`} gradientUnits="userSpaceOnUse"
            x1={p.x} y1={p.y} x2={tip.x} y2={tip.y}>
            <stop stop-color="currentColor" />
            <stop offset="1" stop-color="currentColor" stop-opacity=".75" />
          </linearGradient>
          <linearGradient id={`macro-fade-${i}`} gradientUnits="userSpaceOnUse"
            x1="0" x2="0" y1={p.y} y2={lineEnd}>
            <stop stop-color="currentColor" stop-opacity=".24" />
            {#each fades[i] as stop}
              <stop offset={(stop.y - p.y) / (lineEnd - p.y)}
                stop-color="currentColor" stop-opacity={stop.opacity} />
            {/each}
            <stop offset="1" stop-color="currentColor" stop-opacity="0" />
          </linearGradient>
        {/each}
      </defs>
      <g stroke="currentColor" stroke-width={stroke} stroke-linecap="round">
        {#each base as p, i}
          {@const dx = p.x - tip.x}
          {@const dy = p.y - tip.y}
          {@const inset = 10 / Math.hypot(dx, dy)}
          {#if edges > inset}
            <line x1={tip.x + dx * inset} y1={tip.y + dy * inset}
              x2={tip.x + dx * edges} y2={tip.y + dy * edges}
              stroke={`url(#macro-edge-${i})`} stroke-dasharray={macroDashes} opacity={edges * 0.5} />
          {/if}
        {/each}
        {#if trailLength > 0}
          {#each base as p, i}
            {@const end = Math.min(lineEnd, p.y + trailLength)}
            {@const start = i === 2 ? p.y + 30 : p.y}
            <g stroke={`url(#macro-fade-${i})`}>
              {#if i === 2}
                <line x1={p.x} y1={p.y} x2={p.x} y2={Math.min(end, p.y + 9)} />
              {/if}
              {#if end > start}
                <line x1={p.x} y1={start} x2={p.x} y2={end} />
              {/if}
            </g>
          {/each}
        {/if}
        {#each segments as edge, i}
          <line x1={edge.a.x} y1={edge.a.y} x2={edge.b.x} y2={edge.b.y}
            stroke={animate && song.playing ? `url(#macro-sweep-${i})` : "currentColor"} />
        {/each}
      </g>
      {#each base as p, i}
        <text x={p.x + [-21 * labelShift, 21 * labelShift + 11 * Math.sin(Math.PI * labelShift), 0][i]}
          y={p.y + [-17 - 5 * labelShift, 23 - 45 * labelShift, 23][i]}
          text-anchor="middle">{p.name}</text>
      {/each}
      <g opacity={macro} transform={`translate(${tip.x} ${tip.y})`}>
        <circle r={stroke / 2} fill="currentColor" />
        <text class="macro" y="-17" text-anchor="middle">Macro</text>
      </g>
    </svg>
  </div>
</figure>

<style>
  figure {
    height: calc((1 + var(--travel)) * var(--intro-height, 100dvh));
    margin: 0;
    color: var(--range);
  }

  .stage {
    height: var(--intro-height, 100dvh);
    transform: translateY(var(--offset));
    pointer-events: none;
    display: grid;
    place-items: center;
  }

  :global(.nativeIntro) .stage {
    position: sticky;
    top: 0;
    transform: none;
  }

  svg {
    width: min(94%, 420px, 78vh);
    overflow: visible;
  }

  text {
    font-family: var(--font-geist-mono), monospace;
    font-size: 10px;
    letter-spacing: 0.06em;
    text-transform: uppercase;
    fill: color-mix(in oklch, var(--ink), white 35%);
    paint-order: stroke;
    stroke: white;
    stroke-width: 3;
    stroke-linejoin: round;
  }

  .macro { fill: currentColor; }

  @media (prefers-reduced-motion: reduce) {
    figure { height: var(--intro-height, 100dvh); }
  }
</style>
