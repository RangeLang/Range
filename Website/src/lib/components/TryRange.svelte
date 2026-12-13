<script lang="ts">
  // How to get Range and run a first program: the commands as they are run,
  // and what the program prints. Every one of them works from a fresh clone;
  // try them again before changing any. The program is try/Mandelbrot.range,
  // and try/Mandelbrot.txt is what the compiler's program printed for it.
  import { githubUrl } from "$lib/benchmarks";
  import program from "$lib/try/Mandelbrot.range?raw";
  import printed from "$lib/try/Mandelbrot.txt?raw";
  import { float, mandelbrot } from "$lib/try/mandelbrot";

  // The numbers the buttons under the picture change. They are kept as short
  // as they are written in the program, so the program above, run, prints
  // exactly the picture shown.
  const START = { centerX: -0.6, centerY: 0, zoom: 1.3 };
  const ZOOM_STEP = 1.5;
  const ZOOM_MIN = 0.5;
  // As far in as a Float still tells one letter of the picture from the
  // next: past about this, neighbouring letters are the same number.
  const ZOOM_MAX = 1e12;
  let centerX = $state(START.centerX);
  let centerY = $state(START.centerY);
  let zoom = $state(START.zoom);
  const moved = $derived(centerX !== START.centerX || centerY !== START.centerY || zoom !== START.zoom);

  const round = (value: number, digits: number) => Number(value.toFixed(digits)) + 0;
  // Enough digits that one letter of the picture is still told apart.
  const digits = (atZoom: number) => Math.max(2, Math.ceil(Math.log10(atZoom)) + 3);

  function zoomBy(factor: number) {
    const next = Math.min(ZOOM_MAX, Math.max(ZOOM_MIN, zoom * factor));
    zoom = Number(next.toPrecision(3));
  }
  function pan(right: number, down: number) {
    centerX = round(centerX + (right * 3.2) / zoom, digits(zoom));
    centerY = round(centerY + (down * 2.4) / zoom, digits(zoom));
  }
  function reset() {
    ({ centerX, centerY, zoom } = START);
  }

  // Dragging the picture with a mouse moves it by whole letters.
  let picture: HTMLElement | undefined = $state();
  let drag: { x: number; y: number; centerX: number; centerY: number } | undefined;
  function dragStart(event: PointerEvent) {
    if (event.pointerType !== "mouse" || event.button !== 0) return;
    drag = { x: event.clientX, y: event.clientY, centerX, centerY };
    picture?.setPointerCapture(event.pointerId);
  }
  function dragMove(event: PointerEvent) {
    if (!drag || !picture) return;
    const box = picture.querySelector("code")!.getBoundingClientRect();
    centerX = round(drag.centerX - (((event.clientX - drag.x) / box.width) * 3.2) / zoom, digits(zoom));
    centerY = round(drag.centerY - (((event.clientY - drag.y) / box.height) * 2.4) / zoom, digits(zoom));
  }
  function dragEnd() {
    drag = undefined;
  }

  // On a trackpad, pinching zooms about the letter under the pointer. Chrome and
  // Firefox report a pinch as a wheel turn with ctrl held; Safari as a gesture.
  let pinched = zoom;
  function zoomAbout(next: number, clientX: number, clientY: number) {
    if (!picture) return;
    const box = picture.querySelector("code")!.getBoundingClientRect();
    const across = (clientX - box.left) / box.width - 0.5;
    const down = (clientY - box.top) / box.height - 0.5;
    const before = zoom;
    pinched = Math.min(ZOOM_MAX, Math.max(ZOOM_MIN, next));
    zoom = Number(pinched.toPrecision(3));
    centerX = round(centerX + across * 3.2 * (1 / before - 1 / zoom), digits(zoom));
    centerY = round(centerY + down * 2.4 * (1 / before - 1 / zoom), digits(zoom));
  }
  // The pinch so far, unrounded, so that slow pinches still add up.
  const pinchedFrom = () => (Number(pinched.toPrecision(3)) === zoom ? pinched : zoom);
  $effect(() => {
    const element = picture;
    if (!element) return;
    // Two fingers sliding move the picture, but only a slide begun over it: one
    // that was already scrolling the page goes on scrolling the page.
    let last = -Infinity;
    let ours = false;
    const heard = (event: WheelEvent) => {
      const over = event.target instanceof Node && element.contains(event.target);
      if (event.timeStamp - last > 200) ours = over;
      last = event.timeStamp;
    };
    window.addEventListener("wheel", heard, { passive: true, capture: true });
    const wheel = (event: WheelEvent) => {
      if (!event.ctrlKey && !ours) return;
      event.preventDefault();
      event.stopPropagation();
      if (event.ctrlKey) {
        zoomAbout(pinchedFrom() * Math.exp(-event.deltaY * 0.01), event.clientX, event.clientY);
        return;
      }
      const box = element.querySelector("code")!.getBoundingClientRect();
      const lines = event.deltaMode === 1 ? 16 : 1;
      centerX = round(centerX + ((event.deltaX * lines) / box.width) * (3.2 / zoom), digits(zoom));
      centerY = round(centerY + ((event.deltaY * lines) / box.height) * (2.4 / zoom), digits(zoom));
    };
    let from = 1;
    const gestureStart = (event: Event) => {
      event.preventDefault();
      from = zoom;
    };
    const gestureChange = (event: Event) => {
      event.preventDefault();
      const gesture = event as Event & { scale: number; clientX: number; clientY: number };
      zoomAbout(from * gesture.scale, gesture.clientX, gesture.clientY);
    };
    element.addEventListener("wheel", wheel, { passive: false });
    element.addEventListener("gesturestart", gestureStart);
    element.addEventListener("gesturechange", gestureChange);
    return () => {
      element.removeEventListener("wheel", wheel);
      window.removeEventListener("wheel", heard, { capture: true });
      element.removeEventListener("gesturestart", gestureStart);
      element.removeEventListener("gesturechange", gestureChange);
    };
  });

  const shownProgram = $derived(
    program
      .trim()
      .replace(/(let centerX: )\S+/, `$1${float(centerX)}`)
      .replace(/(let centerY: )\S+/, `$1${float(centerY)}`)
      .replace(/(let zoom: )\S+/, `$1${float(zoom)}`),
  );
  const shownPicture = $derived(
    moved ? mandelbrot({ width: 72, height: 28, centerX, centerY, zoom, detail: 60, limit: 20000 }) : printed.trimEnd(),
  );

  const steps = $derived([
    { does: "Get Range", command: `git clone --depth 1 -b development ${githubUrl}\ncd Range` },
    { does: "Build it, about ten seconds", command: "./Language/Compiler/Tools/build-range ./range" },
    { does: "Write a program", command: `cat > Mandelbrot.range <<'END'\n${shownProgram}\nEND` },
    { does: "Run it", command: "./range run Mandelbrot.range" },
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
        <div class="does">
          <span>{step.does}</span>
          <button onclick={() => copy(index)} aria-label={`Copy: ${step.does}`}>{copied === index ? "Copied" : "Copy"}</button>
        </div>
        <pre><code>{step.command}</code></pre>
      </li>
    {/each}
    <li>
      <div class="does"><span>It prints</span></div>
      <pre
        class="printed"
        bind:this={picture}
        onpointerdown={dragStart}
        onpointermove={dragMove}
        onpointerup={dragEnd}
        onpointercancel={dragEnd}><code>{shownPicture}</code></pre>
      <div class="controls" role="group" aria-label="Move around the picture">
        <button onclick={() => zoomBy(1 / ZOOM_STEP)} disabled={zoom <= ZOOM_MIN} aria-label="Zoom out">−</button>
        <button onclick={() => zoomBy(ZOOM_STEP)} disabled={zoom >= ZOOM_MAX} aria-label="Zoom in">+</button>
        <span class="gap"></span>
        <button onclick={() => pan(-0.15, 0)} aria-label="Move left">←</button>
        <button onclick={() => pan(0, -0.15)} aria-label="Move up">↑</button>
        <button onclick={() => pan(0, 0.15)} aria-label="Move down">↓</button>
        <button onclick={() => pan(0.15, 0)} aria-label="Move right">→</button>
        <span class="gap"></span>
        <button class="word" onclick={reset} disabled={!moved}>Reset</button>
      </div>
    </li>
    <li>
      <div class="does"><span>Change it</span></div>
      <p class="change">
        The buttons only change three numbers in the program above: <code>zoom: {float(zoom)}</code>,
        <code>centerX: {float(centerX)}</code> and <code>centerY: {float(centerY)}</code>. Copy it again and it prints this
        picture.
      </p>
    </li>
  </ol>
</section>

<style>
  /* Its two paragraphs break into even lines. */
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

  /* What it printed: all of it in view, however narrow the window. */
  pre.printed {
    padding: 14px 12px;
    overflow: hidden;
    font-size: min(13px, calc((100vw - 80px) / 44));
    line-height: 1.25;
    text-align: center;
  }

  pre.printed {
    cursor: grab;
    user-select: none;
    -webkit-user-select: none;
  }

  pre.printed:active {
    cursor: grabbing;
  }

  .controls {
    display: flex;
    align-items: center;
    justify-content: center;
    gap: 6px;
    margin-top: 10px;
  }

  .controls .gap {
    width: 10px;
  }

  .controls button {
    min-width: 36px;
    height: 36px;
    padding: 0 10px;
    border-radius: 9px;
    background: oklch(0.972 0.003 255);
    color: var(--ink);
    font-size: 15px;
    line-height: 1;
    touch-action: manipulation;
  }

  .controls button.word {
    font-size: 12px;
  }

  .controls button:hover:not(:disabled),
  .controls button:focus-visible {
    background: oklch(0.94 0.004 255);
  }

  .controls button:disabled {
    color: var(--muted);
    opacity: 0.5;
    cursor: default;
  }

  .tryRange .change.change {
    margin: 6px 0 0;
    color: var(--muted);
    font-family: var(--font-range-sans);
    font-size: 14px;
    line-height: 1.6;
    text-align: left;
  }

  .change code {
    color: var(--ink);
    font-size: 13px;
    white-space: nowrap;
  }
</style>
