<script lang="ts">
  // How to get Range and run a first program: the commands as they are run,
  // and what the program prints. Every one of them works from a fresh clone;
  // try them again before changing any. The program is try/Mandelbrot.range,
  // and try/Mandelbrot.txt is what the compiler's program printed for it.
  import { getContext, onMount } from "svelte";
  import { RANGE_SOUND_MANAGER_CONTEXT, type RangeSoundManager } from "$lib/audio/sound-manager";
  import { pageScroll } from "$lib/layout/page-scroll";
  import { getIntroduction } from "$lib/intro/introduction";
  import { githubUrl } from "$lib/benchmarks";
  import program from "$lib/try/Mandelbrot.range?raw";
  import printed from "$lib/try/Mandelbrot.txt?raw";
  import {
    createDeepView,
    float,
    formatDeepCoord,
    formatDeepZoom,
    renderDeep,
    stepLocalSolver,
    type SolverMomentum,
  } from "$lib/try/mandelbrot";

  // Procedural infinite Mandelbrot zoom: a constant-cost local information
  // solver inspects the current 72x28 frame and steers smoothly along the
  // fractal boundary while BigInt perturbation + rebasing keeps full detail
  // far past Float precision.
  const START = { width: 72, height: 28, centerX: -0.6, centerY: 0, zoom: 1.3, detail: 60, limit: 20000 };

  let shownCenterX = $state(float(START.centerX));
  let shownCenterY = $state(float(START.centerY));
  let shownZoom = $state(float(START.zoom));
  let shownPicture = $state(printed.trimEnd());
  let playing = $state(true);
  let picture: HTMLElement | undefined = $state();
  let source: HTMLElement | undefined = $state();
  let visible = $state(false);
  const sound = getContext<RangeSoundManager | undefined>(RANGE_SOUND_MANAGER_CONTEXT);
  const song = getIntroduction()?.song;

  const view = createDeepView(START);
  const momentum: SolverMomentum = { nx: 0, ny: 0, biasX: -0.6, biasY: 0.8 };

  onMount(() => {
    const angle = Math.random() * Math.PI * 2;
    momentum.biasX = Math.cos(angle);
    momentum.biasY = Math.sin(angle);
    if (window.matchMedia("(prefers-reduced-motion: reduce)").matches) {
      playing = false;
    }
  });
  $effect(() => {
    const element = picture;
    if (!element) return;
    const observer = new IntersectionObserver(([entry]) => {
      visible = entry.isIntersecting;
    });
    observer.observe(element);
    return () => observer.disconnect();
  });
  $effect(() => {
    const code = source;
    const graph = picture;
    if (!code || !graph || !sound) return;
    // A long code block can fill the screen without its visible fraction
    // changing. Follow the distance read, independently of the animation.
    const update = () => {
      const start = code.getBoundingClientRect().top;
      const end = graph.getBoundingClientRect();
      const span = end.top - start + window.innerHeight / 2;
      const enter = (window.innerHeight - start) / Math.max(1, span);
      const leave = end.bottom / Math.max(1, end.height);
      // Crossfade through the code, finishing at the picture's peak.
      // Use entry alone so scrolling past the peak doesn't reopen the room.
      song?.setGraphRelease(enter);
      sound.setLayerPresence("mandelbrot", Math.min(enter, leave));
    };
    const unsubscribe = pageScroll.subscribe(update);
    const resize = new ResizeObserver(update);
    resize.observe(code);
    resize.observe(graph);
    window.addEventListener("resize", update);
    update();
    return () => {
      unsubscribe();
      resize.disconnect();
      window.removeEventListener("resize", update);
      song?.setGraphRelease(0);
      sound.setLayerPresence("mandelbrot", 0);
    };
  });
  $effect(() => {
    if (!playing || !visible) return;
    let raf = 0;
    let last = performance.now();
    let sinceFrame = 0;
    const FRAME_MS = 1000 / 30;

    const tick = (now: number) => {
      const dt = Math.min(0.1, (now - last) / 1000);
      last = now;
      if (document.visibilityState === "visible") {
        sinceFrame += dt * 1000;
        if (sinceFrame >= FRAME_MS) {
          const stepDt = sinceFrame / 1000;
          sinceFrame = 0;
          const frame = renderDeep(view);
          shownPicture = frame.text;
          shownCenterX = formatDeepCoord(view.cx, view.shift, view.log2Zoom);
          shownCenterY = formatDeepCoord(view.cy, view.shift, view.log2Zoom);
          shownZoom = formatDeepZoom(view.log2Zoom);
          const saliency = stepLocalSolver(view, frame, stepDt, momentum);
          song?.followMandelbrot(saliency, stepDt);
        }
      }
      raf = requestAnimationFrame(tick);
    };
    raf = requestAnimationFrame(tick);
    return () => cancelAnimationFrame(raf);
  });

  const shownProgram = $derived(
    program
      .trim()
      .replace(/(let centerX: )\S+/, `$1${shownCenterX}`)
      .replace(/(let centerY: )\S+/, `$1${shownCenterY}`)
      .replace(/(let zoom: )\S+/, `$1${shownZoom}`),
  );

  const steps = $derived([
    { does: "Get Range", command: `git clone --depth 1 -b development ${githubUrl}\ncd Range` },
    { does: "Build it, about ten seconds", command: "./Language/Compiler/Tools/build-range ./range" },
    { does: "Write a program", program: true, command: `cat > Mandelbrot.range <<'END'\n${shownProgram}\nEND` },
    { command: "./range run Mandelbrot.range" },
  ]);

  let copied = $state(-1);
  let timer: ReturnType<typeof setTimeout> | undefined;
  async function copy(index: number) {
    try {
      await navigator.clipboard.writeText(`${steps[index]!.command}\n`);
    } catch {
      return;
    }
    copied = index;
    clearTimeout(timer);
    timer = setTimeout(() => (copied = -1), 1600);
  }
</script>

<section class="tryRange" aria-label="Run a Range program yourself">
  <p class="needs">On a Mac with Apple silicon, for now, with Apple's command line tools (<code>xcode-select --install</code>).</p>
  <ol>
    {#each steps as step, index}
      <li>
        <div class="does" class:run={!step.does}>
          {#if step.does}<span>{step.does}</span>{:else}<code>{step.command}</code>{/if}
          <button onclick={() => copy(index)} aria-label={`Copy: ${step.does ?? step.command}`}>{copied === index ? "Copied" : "Copy"}</button>
        </div>
        {#if step.program}
          <pre bind:this={source}><code>{step.command}</code></pre>
        {:else if step.does}
          <pre><code>{step.command}</code></pre>
        {:else}
          <div class="pictureStage">
            <pre id="mandelbrot" class="printed" bind:this={picture}><code>{shownPicture}</code></pre>
          </div>
        {/if}
      </li>
    {/each}
  </ol>
</section>

<style>
  p {
    text-wrap: balance;
  }

  .tryRange {
    width: 100%;
    max-width: 660px;
    margin-inline: auto;
    text-align: left;
  }

  .tryRange .needs.needs {
    margin: 10px 0 0;
    color: var(--muted);
    font-family: var(--font-range-sans);
    font-size: 13px;
    line-height: 1.6;
    text-align: center;
  }

  .needs code {
    font-size: 12px;
    white-space: nowrap;
  }

  ol {
    display: grid;
    gap: 26px;
    margin: 44px 0 0;
    padding: 0;
    list-style: none;
  }

  li {
    min-width: 0;
  }

  .does {
    display: flex;
    align-items: baseline;
    justify-content: space-between;
    color: var(--ink);
    font-family: var(--font-range-sans);
    font-size: 14px;
    font-weight: 550;
  }

  button {
    padding: 6px 0 6px 12px;
    border: 0;
    background: none;
    color: var(--muted);
    font-family: var(--font-geist-mono), monospace;
    font-size: 12px;
    cursor: pointer;
  }

  button:hover,
  button:focus-visible {
    color: var(--ink);
  }

  .run,
  pre {
    margin: 6px 0 0;
    padding: 14px 16px;
    overflow-x: auto;
    border: 0;
    border-radius: 10px;
    background: oklch(0.972 0.003 255);
    color: var(--ink);
    font-family: var(--font-geist-mono), monospace;
    font-size: 13px;
    line-height: 1.65;
    white-space: pre;
  }

  .run {
    margin-top: 0;
    padding-block: 8px;
    font-weight: 400;
    flex-wrap: wrap;
  }

  .run button {
    margin-left: auto;
  }

  /* On a touch device a code block does not scroll sideways: its long lines
     wrap. A sideways scroller inside the page's own scroll could take the
     finger's gesture from it, and the page stopped dead under the finger. */
  @media (hover: none) and (pointer: coarse) {
    pre:not(.printed) {
      overflow-x: hidden;
      white-space: pre-wrap;
      overflow-wrap: anywhere;
    }
  }

  /* Keep the command and footer outside the frame at the picture's centre. */
  .pictureStage {
    display: grid;
    grid-template-columns: minmax(0, 1fr);
    place-items: center;
    min-height: var(--intro-height, 100dvh);
    padding-block: 26px;
  }

  /* What it printed: all of it in view, however narrow the window. */
  pre.printed {
    width: fit-content;
    max-width: 100%;
    margin: 0;
    padding: 6px 8px;
    overflow: hidden;
    border: 1px solid var(--line);
    border-radius: 4px;
    background: none;
    font-size: min(13px, calc((100vw - 80px) / 44));
    line-height: 1.25;
    text-align: left;
  }

  pre.printed code {
    display: block;
  }
</style>
