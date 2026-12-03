<script lang="ts">
  // The page's end: a sun, and its source beside it to type in. What the
  // source says is what the sun is, as it is typed; it eases from one to the
  // other. A member taken out of the source is gone from the sun.
  import { onMount } from "svelte";
  import { frame as perfFrame } from "$lib/local-perf";
  import { roleVariables } from "$lib/range-render";
  import { nudge, readSun, sunMembers, sunSource, sunTokens, type SunValues } from "$lib/sun-source";
  import { sunFragment, sunVertex } from "$lib/sun-shader";

  let { line }: { line: string } = $props();

  // Tunables.
  const PHONE = 760; // px: below it the sun is above its source
  const SIZE = { wide: 0.2, tall: 0.28, phone: 0.26 }; // the radius at 1.0, of the width, of the height
  const LARGEST = 1.6; // the largest radius drawn
  const EASE = 5; // per second: how quickly it becomes what was typed

  let source = $state(sunSource);
  let said: SunValues = readSun(sunSource, {} as SunValues).values;
  let unread = $state(new Set<number>());
  const lines = $derived(source.split("\n").map(sunTokens));

  let scene: HTMLElement;
  let canvas: HTMLCanvasElement;
  let editor: HTMLTextAreaElement;
  let changed: (() => void) | undefined;

  $effect(() => {
    const read = readSun(source, said);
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

  // A black body's colour at a temperature (Tanner Helland's fit), deepened.
  function glow(kelvin: number): [number, number, number] {
    const t = Math.max(10, Math.min(400, kelvin / 100));
    const red = t <= 66 ? 255 : 329.7 * (t - 60) ** -0.1332;
    const green = t <= 66 ? 99.47 * Math.log(t) - 161.12 : 288.12 * (t - 60) ** -0.0755;
    const blue = t >= 66 ? 255 : t <= 19 ? 0 : 138.52 * Math.log(t - 10) - 305.04;
    return [red, green, blue].map((part) => (Math.max(0, Math.min(255, part)) / 255) ** 1.7) as [number, number, number];
  }

  onMount(() => {
    const gl = canvas.getContext("webgl", { alpha: true, premultipliedAlpha: true, antialias: false });
    if (!gl) return;
    const compile = (type: number, text: string) => {
      const shader = gl.createShader(type)!;
      gl.shaderSource(shader, text);
      gl.compileShader(shader);
      if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS) && !gl.isContextLost()) console.error(gl.getShaderInfoLog(shader));
      return shader;
    };
    let at: (name: string) => WebGLUniformLocation | null;
    const build = () => {
      const program = gl.createProgram()!;
      gl.attachShader(program, compile(gl.VERTEX_SHADER, sunVertex));
      gl.attachShader(program, compile(gl.FRAGMENT_SHADER, sunFragment));
      gl.linkProgram(program);
      gl.useProgram(program);
      gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
      gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 3, -1, -1, 3]), gl.STATIC_DRAW);
      const corner = gl.getAttribLocation(program, "a_position");
      gl.enableVertexAttribArray(corner);
      gl.vertexAttribPointer(corner, 2, gl.FLOAT, false, 0, 0);
      const places = new Map<string, WebGLUniformLocation | null>();
      at = (name) => {
        if (!places.has(name)) places.set(name, gl.getUniformLocation(program, name));
        return places.get(name)!;
      };
    };
    build();

    const reduced = window.matchMedia("(prefers-reduced-motion: reduce)");
    const now = { ...said };
    // How far it has turned, boiled and flared: what is typed changes how
    // fast these go on, never where they are.
    let turned = 0;
    let boiled = 0;
    let flared = 0;
    let width = 1;
    let height = 1;
    let ratio = 1;
    let near = false;
    let frame = 0;
    let last = 0;

    const draw = () => {
      const phone = width < PHONE;
      const unit = phone ? width * SIZE.phone : Math.min(width * SIZE.wide, height * SIZE.tall);
      const radius = unit * Math.max(0, Math.min(LARGEST, now.radius));
      gl.viewport(0, 0, canvas.width, canvas.height);
      gl.clearColor(0, 0, 0, 0);
      gl.clear(gl.COLOR_BUFFER_BIT);
      if (radius < 0.5) return;
      const heat = Math.max(0, now.heat);
      gl.uniform2f(at("u_resolution"), canvas.width, canvas.height);
      gl.uniform2f(at("u_centre"), width * (phone ? 0.5 : 0.66) * ratio, canvas.height - height * (phone ? 0.27 : 0.45) * ratio);
      gl.uniform1f(at("u_radius"), radius * ratio);
      gl.uniform1f(at("u_turned"), turned);
      gl.uniform1f(at("u_boiled"), boiled);
      gl.uniform1f(at("u_flared"), flared);
      gl.uniform1f(at("u_boil"), Math.max(0, Math.min(3, now.boil)));
      gl.uniform1f(at("u_spots"), Math.max(0, Math.min(1, now.spots)));
      gl.uniform1f(at("u_flare"), Math.max(0, Math.min(3, now.flare)));
      gl.uniform1f(at("u_lit"), Math.min(1, heat / 1800));
      gl.uniform3fv(at("u_low"), glow(heat * 0.3));
      gl.uniform3fv(at("u_middle"), glow(heat * 0.48));
      gl.uniform3fv(at("u_high"), glow(heat * 0.74));
      gl.drawArrays(gl.TRIANGLES, 0, 3);
    };
    const loop = (time: number) => {
      frame = 0;
      const seconds = Math.max(0, Math.min(0.1, (time - last) / 1000));
      last = time;
      const towards = 1 - Math.exp(-EASE * seconds);
      for (const name of sunMembers) now[name] += (said[name] - now[name]) * towards;
      turned += Math.max(-8, Math.min(8, now.spin)) * seconds * 0.5;
      boiled += Math.max(0, Math.min(6, now.boil)) * seconds;
      flared += seconds;
      draw();
      run();
    };
    const run = () => {
      if (frame || !near || document.hidden || reduced.matches) return;
      frame = perfFrame("sun/frame", loop);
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
      ratio = Math.min(width < PHONE ? 2 : 1.5, window.devicePixelRatio || 1);
      canvas.width = Math.round(width * ratio);
      canvas.height = Math.round(height * ratio);
      draw();
    };
    const onMotion = () => (reduced.matches ? still() : start());
    const onLost = (event: Event) => event.preventDefault();
    const onRestored = () => {
      build();
      draw();
    };
    const sizes = new ResizeObserver(resize);
    sizes.observe(scene);
    const seen = new IntersectionObserver(([entry]) => {
      near = entry?.isIntersecting ?? false;
      if (near) start();
    }, { rootMargin: "10% 0px" });
    seen.observe(scene);
    document.addEventListener("visibilitychange", start);
    reduced.addEventListener("change", onMotion);
    canvas.addEventListener("webglcontextlost", onLost);
    canvas.addEventListener("webglcontextrestored", onRestored);
    return () => {
      changed = undefined;
      if (frame) cancelAnimationFrame(frame);
      sizes.disconnect();
      seen.disconnect();
      document.removeEventListener("visibilitychange", start);
      reduced.removeEventListener("change", onMotion);
      canvas.removeEventListener("webglcontextlost", onLost);
      canvas.removeEventListener("webglcontextrestored", onRestored);
      gl.getExtension("WEBGL_lose_context")?.loseContext();
    };
  });
</script>

<section class="sun" bind:this={scene} aria-label="A sun, and its source to change">
  <canvas bind:this={canvas} aria-hidden="true"></canvas>
  <div class="source">
    <div class="page">
      <pre aria-hidden="true">{#each lines as tokens, index}<span class="line" class:unread={unread.has(index)}>{#each tokens as token}{#if token.role}<span class={token.role === "number" ? "token number" : "token"} style={roleVariables(token.role, token.declaration, token.depth)}>{token.text}</span>{:else}{token.text}{/if}{/each}{"\n"}</span>{/each}</pre>
      <textarea
        bind:this={editor}
        bind:value={source}
        onkeydown={onKey}
        aria-label="The sun's source, in Range. Change a number and the sun changes; the up and down arrows step it."
        spellcheck="false"
        autocapitalize="off"
        autocomplete="off"
        wrap="off"
      ></textarea>
    </div>
    <button class="again" class:shown={source !== sunSource} disabled={source === sunSource} onclick={() => (source = sunSource)}>Start again</button>
  </div>
  <p class="statement last">{line}</p>
</section>

<style>
  .sun {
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
    position: relative;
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
    padding: 4px 1ch 4px 0;
    border: 0;
    font-family: var(--font-geist-mono), monospace;
    font-size: clamp(16px, 1.75vw, 24px);
    font-weight: 400;
    font-variant-ligatures: none;
    line-height: 1.75;
    letter-spacing: 0;
    white-space: pre;
    tab-size: 4;
  }

  pre {
    width: max-content;
    min-width: 22ch;
    background: none;
    color: var(--role-plain);
  }

  textarea {
    position: absolute;
    inset: 0;
    width: 100%;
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
    background: rgb(255 150 40 / 0.28);
  }

  .token {
    color: var(--token-color);
  }

  /* The numbers are what to change. */
  .number {
    text-decoration: underline dotted color-mix(in oklch, var(--token-color), transparent 45%);
    text-decoration-thickness: 1.5px;
    text-underline-offset: 0.3em;
  }

  .page:hover .number,
  .page:focus-within .number {
    text-decoration-style: solid;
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
    .sun {
      min-height: max(100svh, 700px);
      padding-inline: 28px;
    }

    .source {
      align-self: end;
      justify-self: center;
      margin-bottom: 4vh;
    }
  }
</style>
