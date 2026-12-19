<script lang="ts">
  // The page's end: a thing, and its source beside it to type in. What the
  // source says is what the thing is, as it is typed; it eases from one to
  // the other. A part taken out of the source is gone from the thing. It is
  // neurons under a microscope: a patch of culture grown in µm
  // (thing/neurons.ts), and the objective and camera that image it, GPU code
  // written in Range (thing/Thing.range).
  import { onMount } from "svelte";
  import { frame as perfFrame } from "$lib/local-perf";
  import { roleVariables } from "$lib/range-render";
  import { grow, MOST_NEURONS, MOST_SPARKS } from "$lib/thing/neurons";
  import { cameraStages, dotStages, flashStages, sceneMembers, threadStages } from "$lib/thing/shader";
  import { dragged, nudge, readThing, thingNumbers, thingSource, thingTokens, thingValues, type ThingNumber, type ThingValues } from "$lib/thing/source";

  let { line, source = $bindable(thingSource) }: { line: string; source?: string } = $props();

  // Tunables.
  const PHONE = 760; // px: below it the thing is above its source
  const SIZE = { wide: 0.235, tall: 0.36, phone: 0.4 }; // the radius at 1.0, of the width, of the height
  const LARGEST = 1.4; // the largest size drawn
  const EASE = 5; // per second: how quickly it becomes what was typed
  const TRAVEL = 280; // px of dragging from a number's least to its most

  let said: ThingValues = readThing(thingSource, {} as ThingValues).values;
  let unread = $state(new Set<number>());
  const lines = $derived(source.split("\n").map(thingTokens));
  const numbers = $derived(thingNumbers(source));
  let sliding = $state("");
  let clicked = 0;

  let scene: HTMLElement;
  let canvas: HTMLCanvasElement;
  let editor: HTMLTextAreaElement;
  let changed: (() => void) | undefined;

  $effect(() => {
    const read = readThing(source, said);
    said = read.values;
    unread = read.unread;
    changed?.();
  });

  function onKey(event: KeyboardEvent) {
    event.stopPropagation(); // the page's own keys are not for someone typing
    if (event.key === "Escape") editor.blur();
    if ((event.key !== "ArrowUp" && event.key !== "ArrowDown") || event.metaKey || event.ctrlKey) return;
    if (editor.selectionEnd - editor.selectionStart > 12) return;
    const moved = nudge(source, editor.selectionStart, event.key === "ArrowUp", event.shiftKey);
    if (!moved) return;
    event.preventDefault();
    editor.setSelectionRange(moved.start, moved.end);
    // As if typed, so it can be undone.
    document.execCommand("insertText", false, moved.text);
    editor.setSelectionRange(moved.start, moved.start + moved.text.length);
  }

  // A number is text to type in, and dragged sideways it slides. Only
  // clicked, the caret goes where it was; clicked twice, it is selected.
  function slide(event: PointerEvent, name: ThingNumber) {
    if (event.button !== 0) return;
    const find = () => numbers.find((each) => each.name === name);
    const number = find();
    if (!number) return;
    event.preventDefault();
    const bounds = (event.currentTarget as HTMLElement).getBoundingClientRect();
    const letter = bounds.width / (number.length + 1); // it reaches half a letter out on each side
    const column = Math.round((event.clientX - bounds.left) / letter - 0.5);
    const from = event.clientX;
    const part = number.part;
    const id = event.pointerId;
    const move = (next: PointerEvent) => {
      if (next.pointerId !== id) return;
      if (!sliding && Math.abs(next.clientX - from) < 3) return;
      sliding = name;
      const now = find();
      if (!now) return;
      const text = dragged(name, part + (next.clientX - from) / TRAVEL);
      source = source.slice(0, now.start) + text + source.slice(now.start + now.length);
    };
    const end = (next: PointerEvent) => {
      if (next.pointerId !== id) return;
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", end);
      window.removeEventListener("pointercancel", end);
      if (!sliding && next.type === "pointerup") {
        const now = find();
        const caret = number.start + Math.max(0, Math.min(number.length, column));
        const again = document.activeElement === editor && editor.selectionStart === caret && next.timeStamp - clicked < 400;
        clicked = next.timeStamp;
        editor.focus({ preventScroll: true });
        if (now) editor.setSelectionRange(again ? now.start : caret, again ? now.start + now.length : caret);
      }
      sliding = "";
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", end);
    window.addEventListener("pointercancel", end);
  }

  onMount(() => {
    const gl = canvas.getContext("webgl2", { alpha: true, premultipliedAlpha: true, antialias: false });
    // The object's light is added up in a texture of real numbers, which
    // the browser must be able to draw into.
    if (!gl || !gl.getExtension("EXT_color_buffer_float")) return;
    type Pass = { program: WebGLProgram; at: Map<string, WebGLUniformLocation | null>; corner: WebGLUniformLocation | null };
    const pass = (stages: { vertex: string; fragment: string }): Pass => {
      const program = gl.createProgram()!;
      for (const [type, text] of [[gl.VERTEX_SHADER, stages.vertex], [gl.FRAGMENT_SHADER, stages.fragment]] as const) {
        const shader = gl.createShader(type)!;
        gl.shaderSource(shader, text);
        gl.compileShader(shader);
        if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS) && !gl.isContextLost()) console.error(gl.getShaderInfoLog(shader));
        gl.attachShader(program, shader);
      }
      gl.linkProgram(program);
      if (!gl.getProgramParameter(program, gl.LINK_STATUS) && !gl.isContextLost()) console.error(gl.getProgramInfoLog(program));
      return { program, at: new Map(sceneMembers.map((name) => [name, gl.getUniformLocation(program, `u_scene.${name}`)])), corner: gl.getUniformLocation(program, "u_corner") };
    };
    // Numbers of eight, one or more of them to an instance, each a step on.
    const instances = (each: number) => {
      const array = gl.createVertexArray()!;
      const buffer = gl.createBuffer()!;
      gl.bindVertexArray(array);
      gl.bindBuffer(gl.ARRAY_BUFFER, buffer);
      for (let index = 0; index < each * 2; index++) {
        gl.enableVertexAttribArray(index);
        gl.vertexAttribPointer(index, 4, gl.FLOAT, false, 32, index * 16);
        gl.vertexAttribDivisor(index, 1);
      }
      return { array, buffer, count: 0 };
    };
    const build = () => ({
      threads: pass(threadStages),
      dots: pass(dotStages),
      flashes: pass(flashStages),
      camera: pass(cameraStages),
      none: gl.createVertexArray(),
      beads: { ...instances(4), upTo: [0] },
      blobs: { ...instances(1), upTo: [0] },
      sparks: instances(1),
      // Where the object's light is added up, for the camera to count: as
      // large as the window, made anew when the window outgrows it.
      light: { texture: null as WebGLTexture | null, target: gl.createFramebuffer()!, size: 0 },
    });
    // Nothing is made, grown or drawn until the thing is on the screen, and
    // nothing while it is off it: the rest of the page has the machine.
    let made: ReturnType<typeof build> | undefined;

    // The object, grown from the source's Neurons, again when they change.
    let grown = "";
    const regrow = (made: ReturnType<typeof build>) => {
      const growing = { sensorAngle: said.sensorAngle, sensorDistance: said.sensorDistance, turn: said.turn };
      const key = JSON.stringify(growing);
      if (key === grown) return;
      grown = key;
      const object = grow(growing);
      for (const [into, data] of [[made.beads, object.beads], [made.blobs, object.blobs], [made.sparks, object.sparks]] as const) {
        gl.bindBuffer(gl.ARRAY_BUFFER, into.buffer);
        gl.bufferData(gl.ARRAY_BUFFER, data, gl.DYNAMIC_DRAW);
        into.count = data.length / 8;
      }
      made.beads.upTo = object.beadsUpTo;
      made.blobs.upTo = object.blobsUpTo;
    };

    const reduced = window.matchMedia("(prefers-reduced-motion: reduce)");
    const now = { ...said };
    let lived = 0; // s of the neurons' own time: the page's, slowed as the source says
    let width = 1;
    let height = 1;
    let ratio = 1;
    let near = false;
    let frame = 0;
    let last = 0;

    const within = (value: number, least: number, most: number) => Math.max(least, Math.min(most, value));
    const draw = () => {
      if (!near || document.hidden) return;
      made ??= build();
      const all = made;
      const phone = width < PHONE;
      const radius = (phone ? width * SIZE.phone : Math.min(width * SIZE.wide, height * SIZE.tall)) * within(now.size, 0, LARGEST) * ratio;
      gl.bindFramebuffer(gl.FRAMEBUFFER, null);
      gl.viewport(0, 0, canvas.width, canvas.height);
      gl.clearColor(0, 0, 0, 0);
      gl.clear(gl.COLOR_BUFFER_BIT);
      if (radius < 1) return;
      regrow(all);
      const centreX = Math.round(width * (phone ? 0.5 : 0.68) * ratio);
      const centreY = Math.round(canvas.height - (phone ? width * 0.5 + 40 : height * 0.46) * ratio);
      const side = Math.ceil(radius) * 2 + 4; // the window, and a little round it
      const scene: Record<string, number> = {
        viewportWidth: side,
        viewportHeight: side,
        centreX: side / 2,
        centreY: side / 2,
        radius,
        // The camera takes 100 pictures a second of the neurons' time.
        seconds: Math.floor(lived * 100) / 100,
        neurons: within(now.neurons, 0, MOST_NEURONS),
        sparks: within(now.sparks, 0, MOST_SPARKS),
        rate: within(now.rate, 0, 20),
        field: within(now.field, 10, 150),
        focus: within(now.focus, 0, 20),
        depthOfField: within(now.depthOfField, 0.05, 10),
        exposure: within(now.exposure, 0, 6),
        grain: within(now.grain, 0, 1),
      };
      const use = ({ program, at }: Pass, array: WebGLVertexArrayObject | null) => {
        gl.useProgram(program);
        gl.bindVertexArray(array);
        for (const name of sceneMembers) gl.uniform1f(at.get(name)!, scene[name]!);
      };
      // The object: every thing in it adds its light, one over another.
      const light = all.light;
      if (light.size < side || light.size > side + 512) {
        gl.deleteTexture(light.texture);
        light.size = side + 128;
        light.texture = gl.createTexture();
        gl.bindTexture(gl.TEXTURE_2D, light.texture);
        gl.texStorage2D(gl.TEXTURE_2D, 1, gl.RGBA16F, light.size, light.size);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
        gl.bindFramebuffer(gl.FRAMEBUFFER, light.target);
        gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, light.texture, 0);
      }
      gl.bindFramebuffer(gl.FRAMEBUFFER, light.target);
      gl.viewport(0, 0, side, side);
      gl.clear(gl.COLOR_BUFFER_BIT);
      gl.enable(gl.BLEND);
      gl.blendFunc(gl.ONE, gl.ONE);
      // The first so many neurons' beads and blobs are the first so many.
      const neurons = Math.ceil(scene.neurons!);
      use(all.threads, all.beads.array);
      if (neurons > 0) gl.drawArraysInstanced(gl.TRIANGLE_STRIP, 0, 4, (all.beads.upTo[neurons] ?? all.beads.count) - 3);
      use(all.dots, all.blobs.array);
      if (neurons > 0) gl.drawArraysInstanced(gl.TRIANGLE_STRIP, 0, 4, all.blobs.upTo[neurons] ?? all.blobs.count);
      use(all.flashes, all.sparks.array);
      if (scene.sparks! > 0) gl.drawArraysInstanced(gl.TRIANGLE_STRIP, 0, 4, Math.ceil(scene.sparks!));
      // The camera: it counts the light at each pixel of the window, and
      // paints it on the page.
      gl.bindFramebuffer(gl.FRAMEBUFFER, null);
      gl.viewport(0, 0, canvas.width, canvas.height);
      gl.blendFunc(gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
      Object.assign(scene, { viewportWidth: canvas.width, viewportHeight: canvas.height, centreX, centreY });
      use(all.camera, all.none);
      gl.uniform2f(all.camera.corner, centreX - side / 2, centreY - side / 2);
      gl.activeTexture(gl.TEXTURE0);
      gl.bindTexture(gl.TEXTURE_2D, light.texture);
      gl.enable(gl.SCISSOR_TEST);
      gl.scissor(centreX - side / 2, centreY - side / 2, side, side);
      gl.drawArrays(gl.TRIANGLES, 0, 3);
      gl.disable(gl.SCISSOR_TEST);
    };
    const loop = (time: number) => {
      frame = 0;
      const seconds = Math.max(0, Math.min(0.1, (time - last) / 1000));
      last = time;
      const towards = 1 - Math.exp(-EASE * seconds);
      for (const name of thingValues) now[name] += (said[name] - now[name]) * towards;
      const moving = thingValues.some((name) => Math.abs(said[name] - now[name]) > 0.0001);
      const before = Math.floor(lived * 100);
      lived = (lived + seconds / Math.max(0.2, now.slowed)) % 3600;
      // It is drawn when the camera has a new picture, or the source a new
      // number: not more often.
      if (moving || Math.floor(lived * 100) !== before) draw();
      run();
    };
    const run = () => {
      if (frame || !near || document.hidden || reduced.matches) return;
      frame = perfFrame("thing/frame", loop);
    };
    const start = () => {
      last = performance.now();
      run();
    };
    // Reduced motion: it is still, and what is typed shows at once.
    const still = () => {
      Object.assign(now, said);
      draw();
    };
    changed = () => {
      if (reduced.matches) still();
    };
    const resize = () => {
      width = scene.clientWidth;
      height = scene.clientHeight;
      ratio = Math.min(2, window.devicePixelRatio || 1);
      canvas.width = Math.round(width * ratio);
      canvas.height = Math.round(height * ratio);
      draw();
    };
    const onMotion = () => (reduced.matches ? still() : start());
    const onLost = (event: Event) => event.preventDefault();
    const onRestored = () => {
      made = undefined;
      grown = "";
      draw();
    };
    const sizes = new ResizeObserver(resize);
    sizes.observe(scene);
    const seen = new IntersectionObserver(([entry]) => {
      near = entry?.isIntersecting ?? false;
      if (near) onMotion();
    });
    seen.observe(scene);
    document.addEventListener("visibilitychange", onMotion);
    reduced.addEventListener("change", onMotion);
    canvas.addEventListener("webglcontextlost", onLost);
    canvas.addEventListener("webglcontextrestored", onRestored);
    return () => {
      changed = undefined;
      if (frame) cancelAnimationFrame(frame);
      sizes.disconnect();
      seen.disconnect();
      document.removeEventListener("visibilitychange", onMotion);
      reduced.removeEventListener("change", onMotion);
      canvas.removeEventListener("webglcontextlost", onLost);
      canvas.removeEventListener("webglcontextrestored", onRestored);
      gl.getExtension("WEBGL_lose_context")?.loseContext();
    };
  });
</script>

<section class="thing" bind:this={scene} aria-label="Living neurons flashing under a microscope, in a round window, and the source to change">
  <canvas bind:this={canvas} aria-hidden="true"></canvas>
  <div class="source">
    <div class="page">
      <pre aria-hidden="true">{#each lines as tokens, index}<span class="line" class:unread={unread.has(index)}>{#each tokens as token}{#if token.role}<span class="token" style={roleVariables(token.role, token.declaration, token.depth)}>{token.text}</span>{:else}{token.text}{/if}{/each}{"\n"}</span>{/each}</pre>
      <textarea
        bind:this={editor}
        bind:value={source}
        onkeydown={onKey}
        aria-label="The thing's source, in Range. Change a number and the thing changes; the up and down arrows step it, and dragging it sideways slides it."
        spellcheck="false"
        autocapitalize="off"
        autocomplete="off"
        wrap="off"
      ></textarea>
      {#each numbers as number (number.name)}
        <span
          class="number"
          class:sliding={sliding === number.name}
          style={`--row: ${number.row}; --column: ${number.column}; --length: ${number.length}`}
          aria-hidden="true"
          onpointerdown={(event) => slide(event, number.name)}
        ></span>
      {/each}
    </div>
    <button class="again" class:shown={source !== thingSource} disabled={source === thingSource} onclick={() => (source = thingSource)}>Start again</button>
  </div>
  <p class="statement last">{line}</p>
</section>

<style>
  .thing {
    position: relative;
    z-index: 2;
    display: grid;
    grid-template-rows: 1fr auto;
    box-sizing: border-box;
    width: 100vw;
    min-height: max(100svh, 620px);
    margin-left: calc(50% - 50vw);
    padding: 0 clamp(28px, 10vw, 176px) 7vh;
    text-align: left;
  }

  canvas {
    position: absolute;
    inset: 0;
    width: 100%;
    height: 100%;
    pointer-events: none;
  }

  .source {
    position: relative;
    align-self: center;
    justify-self: start;
    max-width: 100%;
  }

  .page {
    --code-size: clamp(13px, min(1.75vw, 2.4vh), 24px);
    --leading: round(calc(var(--code-size) * 1.7), 1px);
    position: relative;
    padding-left: 8px;
    margin-left: -8px;
    overflow: auto hidden;
    max-width: 100%;
    scrollbar-width: none;
  }

  /* The text to type in lies exactly over the coloured one, unseen but for
     its caret and selection. */
  pre,
  textarea {
    box-sizing: border-box;
    margin: 0;
    padding: 4px 1ch 10px 0;
    border: 0;
    font-family: var(--font-geist-mono), monospace;
    font-size: var(--code-size);
    font-weight: 400;
    font-variant-ligatures: none;
    line-height: var(--leading);
    letter-spacing: 0;
    white-space: pre;
    tab-size: 4;
  }

  pre {
    width: max-content;
    min-width: 28ch;
    background: none;
    color: var(--role-plain);
  }

  textarea {
    position: absolute;
    inset: 0 0 0 8px;
    width: calc(100% - 8px);
    height: 100%;
    overflow: hidden;
    border-radius: 0;
    outline: none;
    background: transparent;
    color: transparent;
    caret-color: var(--ink);
    resize: none;
  }

  textarea::selection {
    background: rgb(90 150 255 / 0.26);
  }

  .token {
    color: var(--token-color);
  }

  /* What to take hold of to drag a number: the number, and a little round it. */
  .number {
    position: absolute;
    top: calc(4px + var(--row) * var(--leading));
    left: calc(8px + (var(--column) - 0.5) * 1ch);
    width: calc((var(--length) + 1) * 1ch);
    height: var(--leading);
    font-family: var(--font-geist-mono), monospace;
    font-size: var(--code-size);
    cursor: ew-resize;
    touch-action: pan-y;
    user-select: none;
    -webkit-user-select: none;
  }

  /* The numbers are what to change: underlined, as in the text. */
  .number::before {
    content: "";
    position: absolute;
    inset: auto 0.5ch 0.12em;
    border-bottom: 1.5px dotted color-mix(in oklch, var(--role-number), transparent 45%);
  }

  .page:hover .number::before,
  .page:focus-within .number::before {
    border-bottom-style: solid;
  }

  .number:hover::before,
  .number.sliding::before {
    border-bottom-color: var(--role-number);
  }

  .unread {
    opacity: 0.45;
  }

  .again {
    margin: 14px 0 0;
    padding: 4px 0;
    border: 0;
    background: none;
    color: var(--muted);
    font-family: var(--font-geist-mono), monospace;
    font-size: 12px;
    cursor: pointer;
    opacity: 0;
    transition: opacity 200ms ease;
  }

  .again.shown {
    opacity: 1;
  }

  .again:hover,
  .again:focus-visible {
    color: var(--ink);
  }

  .last {
    position: relative;
  }

  @media (max-width: 759px) {
    /* The ball is above, the source below it: the room at the top is the
       ball's (see `phone` in draw()). */
    .thing {
      min-height: max(100svh, calc(100vw + 580px));
      padding: calc(100vw + 24px) 28px 7vh;
    }

    .source {
      align-self: end;
      justify-self: center;
      margin-bottom: 4vh;
    }
  }
</style>
