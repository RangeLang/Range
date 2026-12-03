<script lang="ts">
  import { frame as perfFrame, timed } from "$lib/local-perf";
  // The end of the intro: today's Range, three long closed strips of code
  // (Math, ML, View), spiralling forever into a centre they never reach.
  // The page itself is the plane: the spiral is drawn on one layer lying in
  // the page (page-layer.ts), larger than the section, so its arms run on over
  // the rest of the page as far as they reach (lighter far from the centre),
  // never cut by the section's box.
  //
  // Each strip comes in from beyond the window's edges and winds in
  // gradually: the gaps and the text shrink together, so it never becomes a
  // tight coil. The three sway in depth like strands of DNA, one near while
  // the next is further off, and fade into the white well before the
  // centre: an asymptote, not a hole. The song's music box plays from
  // a score of its own, made of the same code (black-hole-strip.ts,
  // song-walk.ts): what is drawn flows slowly and evenly on its own clock.
  //
  // The glyphs and their path are written in Range
  // (src/lib/black-hole/BlackHole.range). WebGPU runs them from
  // black-hole.wgsl, its translation by hand: one instanced draw, every glyph
  // placed on the GPU, the script only writes one small uniform a frame.
  // Where each glyph slot sits along the path (one advance after the last)
  // is summed here once per resize, from the same functions. Without
  // WebGPU, WebGL2 draws the same glyphs placed by the script (the same
  // functions, in TypeScript below).
  import { getContext, onMount } from "svelte";
  import { createPageLayer } from "$lib/layout/page-layer";
  import { roleVariables } from "$lib/range-render";
  import { strips, type StripName } from "$lib/black-hole-strip";
  import { setWalkActive } from "$lib/audio/song-walk";
  import { RANGE_SOUND_MANAGER_CONTEXT, type RangeSoundManager } from "$lib/audio/sound-manager";
  import wgsl from "$lib/black-hole/black-hole.wgsl?raw";

  // Tunables.
  const ORDER: StripName[] = ["math", "ml", "view"];
  // The path (BlackHole.range): each arm is r = e^(-PITCH * angle), in plane
  // units (PLANE_RADIUS window widths), turning inward SPIN-wise.
  const PITCH = 0.38; // how fast it winds in: higher is looser, with fewer turns
  const DEPTH = 0.25; // how far the strips sway toward the viewer and away (keep DEPTH * SWAY under PITCH)
  const SWAY = 1; // how many times a turn they do
  const HAZE = 0.65; // how much lighter a strip is at its furthest
  const SPIN = -1; // inward anticlockwise, so the upper half reads upright
  const START_DEG = 200; // where the first arm's spiral starts (plane angle)
  const KNEE = 0.12; // the radius (plane units) where glyphs are half size
  const TILT_X_DEG = 12; // the plane's tilt away from the viewer: almost head-on
  const TILT_Z_DEG = 0; // and its turn in the page
  const PERSPECTIVE = 3; // camera distance, in plane radii
  const PLANE_RADIUS = 0.5; // the plane's unit, in window widths (capped by height)
  const PLANE_RADIUS_HEIGHT = 0.8;
  const GLYPH_MAX = 22; // the largest glyph (on the sweeps), px (desktop)
  const GLYPH_SCALE_WIDTH = 1100; // below this width glyphs shrink (to half at most)
  const GLYPH_CUTOFF = 2; // glyphs smaller than this (px) are not drawn
  const FADE_SIZE = 16; // below this size (px) glyphs fade into the white
  const FAR_START = 0.75; // past this distance from the centre (window heights) arms fade
  const FAR_LENGTH = 0.9; // over this much more
  const GLYPHS_PER_SECOND = 5; // how fast the strips flow
  const ATLAS_FONT = 96; // px the glyph atlas is drawn at (sharp at 2x for the largest glyphs)
  const SLOTS = 2048; // glyph slots per arm on the GPU (BlackHole.range: instance / 2048)
  const MAX_INSTANCES = SLOTS * 3;

  let section: HTMLElement;
  let plane: HTMLElement;
  let canvas: HTMLCanvasElement;
  let gpuCanvas: HTMLCanvasElement;
  let usingGpu = $state(false);

  const soundManager = getContext<RangeSoundManager | undefined>(RANGE_SOUND_MANAGER_CONTEXT);

  type Arm = { name: StripName; theta0: number };

  onMount(() => {
    const reduced = window.matchMedia("(prefers-reduced-motion: reduce)").matches;
    // The width; a window height (the section's, which a phone's address bar
    // does not change as it comes and goes); the layer it is drawn on; the
    // plane's size; and where its centre is, in the page and on the layer.
    let width = 0;
    let height = 0;
    const layer = createPageLayer(section, plane);
    let ratio = 1;
    let radius = 0;
    let glyph = GLYPH_MAX;
    // The angle and radius of each glyph slot along an arm, in pairs
    // (BlackHole.range's `steps`).
    const steps = new Float32Array(SLOTS * 2);
    let slots = 0;
    let centrePageY = 0;
    let scroll = window.scrollY;
    const centre = { x: 0, y: 0 };
    let arms: Arm[] = [];

    // Colours and weights per glyph, read once from the palette.
    const probe = document.createElement("span");
    section.append(probe);
    const plain = getComputedStyle(section).getPropertyValue("--role-plain").trim() || "#333";
    const swatch = document.createElement("canvas").getContext("2d", { willReadFrequently: true })!;
    const rgbCache = new Map<string, [number, number, number]>();
    const rgb = (css: string) => {
      let value = rgbCache.get(css);
      if (!value) {
        swatch.clearRect(0, 0, 1, 1);
        swatch.fillStyle = "#000";
        swatch.fillStyle = css;
        swatch.fillRect(0, 0, 1, 1);
        const d = swatch.getImageData(0, 0, 1, 1).data;
        value = [d[0] / 255, d[1] / 255, d[2] / 255];
        rgbCache.set(css, value);
      }
      return value;
    };
    const family = getComputedStyle(section).getPropertyValue("--font-geist-mono").trim() || "ui-monospace, monospace";
    const looks = Object.fromEntries(ORDER.map((name) => [name, strips[name].map((g) => {
      if (!g.role) return { colour: rgb(plain), weight: 400 };
      probe.setAttribute("style", `${roleVariables(g.role, g.declaration, g.depth)}; color: var(--token-color)`);
      const style = getComputedStyle(probe);
      return { colour: rgb(style.color), weight: Number(style.fontWeight) >= 650 ? 700 : 400 };
    })])) as Record<StripName, { colour: [number, number, number]; weight: number }[]>;
    probe.remove();

    // The glyph atlas: every character in two weights, white on clear,
    // drawn large so the biggest glyphs stay sharp at 2x.
    const characters = new Set<string>();
    for (const name of ORDER) for (const g of strips[name]) if (g.ch !== " ") characters.add(g.ch);
    const cellW = Math.ceil(ATLAS_FONT * 0.7);
    const cellH = Math.ceil(ATLAS_FONT * 1.3);
    const keys = [...characters].flatMap((ch) => [`400${ch}`, `700${ch}`]);
    const columns = 32;
    const rows = Math.ceil(keys.length / columns);
    const atlas = document.createElement("canvas");
    atlas.width = columns * cellW;
    atlas.height = rows * cellH;
    const atlasContext = atlas.getContext("2d")!;
    atlasContext.fillStyle = "#fff";
    atlasContext.textBaseline = "alphabetic";
    const cells = new Map<string, number>();
    keys.forEach((key, index) => {
      atlasContext.font = `${key.slice(0, 3)} ${ATLAS_FONT}px ${family}`;
      atlasContext.fillText(key.slice(3), (index % columns) * cellW + cellW * 0.12, Math.floor(index / columns) * cellH + cellH * 0.72);
      cells.set(key, index);
    });
    const cellOf = Object.fromEntries(ORDER.map((name) => [name, strips[name].map((g, index) =>
      g.ch === " " ? -1 : cells.get(`${looks[name][index].weight}${g.ch}`) ?? -1)])) as Record<StripName, number[]>;

    const tiltX = (TILT_X_DEG * Math.PI) / 180;
    const tiltZ = (TILT_Z_DEG * Math.PI) / 180;
    const cosZ = Math.cos(tiltZ);
    const sinZ = Math.sin(tiltZ);
    const cosX = Math.cos(tiltX);
    const sinX = Math.sin(tiltX);

    // The same functions as BlackHole.range (depthAt, liftAt, sizeAt, pathPoint, project),
    // for the slot table and the script-placed fallback.
    const out = { x: 0, y: 0, scale: 1 };
    function project(x: number, y: number) {
      const zx = x * cosZ - y * sinZ;
      const zy = x * sinZ + y * cosZ;
      const scale = PERSPECTIVE / (PERSPECTIVE + zy * sinX);
      out.x = centre.x + zx * scale * radius;
      out.y = centre.y + zy * cosX * scale * radius;
      out.scale = scale;
      return out;
    }
    const depthAt = (angle: number) => Math.cos(angle * SWAY);
    const liftAt = (angle: number) => 1 / (1 + DEPTH * depthAt(angle));
    const radiusAt = (angle: number) => Math.exp(-PITCH * angle);
    function sizeAt(angle: number) {
      const r = radiusAt(angle);
      return ((glyph * r) / (r + KNEE)) * liftAt(angle);
    }
    const point = { x: 0, y: 0 };
    function pathPoint(angle: number, start: number) {
      const turn = start + SPIN * angle;
      const r = radiusAt(angle) * liftAt(angle);
      point.x = r * Math.cos(turn);
      point.y = r * Math.sin(turn);
      return point;
    }
    // The slot table: slot 0 beyond the window's corners, then each slot
    // one monospace advance (0.6 of the font size) further in, until the
    // glyphs are too small to see or the slots run out.
    function fillSteps() {
      // From where the arms have quite faded.
      const far = ((FAR_START + FAR_LENGTH) * height) / radius;
      // Far enough out that even a strip swayed inward starts off screen.
      let angle = -Math.log(far * (1 + DEPTH)) / PITCH;
      let age = 0;
      const put = () => {
        steps[slots * 2] = angle;
        steps[slots * 2 + 1] = radiusAt(angle);
        slots += 1;
      };
      slots = 0;
      put();
      // A twentieth of a glyph at a time, landing exactly on each slot.
      while (slots < SLOTS && sizeAt(angle) > GLYPH_CUTOFF) {
        const r = radiusAt(angle) * liftAt(angle);
        // How fast the radius changes: the spiral's own pitch and the sway.
        const inward = -PITCH + DEPTH * SWAY * Math.sin(angle * SWAY) * liftAt(angle);
        const arc = radius * r * Math.hypot(1, inward); // px per radian
        const perRadian = arc / (0.6 * sizeAt(angle));
        const delta = Math.min(0.05, slots - age);
        age += delta;
        angle += delta / perRadian;
        if (age >= slots - 1e-9) put();
      }
    }

    // The script-placed fallback's instances: x, y, axis, up, cell, r, g, b, alpha.
    const FLOATS = 11;
    const instances = new Float32Array(MAX_INSTANCES * FLOATS);
    let count = 0;
    function fill(position: number) {
      count = 0;
      const farStart = FAR_START * height;
      const farLength = FAR_LENGTH * height;
      for (const arm of arms) {
        const glyphs = strips[arm.name];
        const look = looks[arm.name];
        const cell = cellOf[arm.name];
        const total = glyphs.length;
        const head = Math.floor(position) + SLOTS;
        const fraction = position - Math.floor(position);
        for (let slot = 0; slot + 1 < slots && count < MAX_INSTANCES; slot += 1) {
          const angle = steps[slot * 2] + (steps[slot * 2 + 2] - steps[slot * 2]) * fraction;
          const j = head - slot;
          const index = ((j % total) + total) % total;
          const c = cell[index];
          if (c < 0) continue;
          const size = sizeAt(angle);
          const p = pathPoint(angle, arm.theta0);
          const px = p.x;
          const py = p.y;
          const q = pathPoint(angle + 0.001, arm.theta0);
          const tx = q.x - px;
          const ty = q.y - py;
          const tl = Math.hypot(tx, ty) || 1e-6;
          const rx = -tx / tl;
          const ry = -ty / tl;
          const here = project(px, py);
          const hx = here.x;
          const hy = here.y;
          const seen = size * here.scale;
          if (seen < GLYPH_CUTOFF) continue;
          if (hx < -120 || hx > width + 120 || hy < -120 || hy > layer.height + 120) continue;
          const along = project(px + rx * 0.001, py + ry * 0.001);
          const ax = along.x - hx;
          const ay = along.y - hy;
          const across = project(px - ry * 0.001, py + rx * 0.001);
          let bx = across.x - hx;
          let by = across.y - hy;
          const perAtlas = (size * 1.3) / radius / cellH / 0.001;
          if (ax * by - ay * bx < 0) {
            bx = -bx;
            by = -by;
          }
          const away = Math.hypot(hx - centre.x, hy - centre.y);
          const far = Math.max(0, Math.min(1, 1 - (away - farStart) / farLength));
          const haze = 1 - HAZE * (0.5 + 0.5 * depthAt(angle));
          const alpha = far * haze * Math.min(1, seen / FADE_SIZE);
          if (alpha <= 0.003) continue;
          const o = count * FLOATS;
          instances[o] = hx;
          instances[o + 1] = hy;
          instances[o + 2] = ax * perAtlas;
          instances[o + 3] = ay * perAtlas;
          instances[o + 4] = bx * perAtlas;
          instances[o + 5] = by * perAtlas;
          instances[o + 6] = c;
          const colour = look[index].colour;
          instances[o + 7] = colour[0];
          instances[o + 8] = colour[1];
          instances[o + 9] = colour[2];
          instances[o + 10] = alpha;
          count += 1;
        }
      }
    }

    // WebGL2 fallback: one instanced draw of the script-placed glyphs.
    let glDraw: (() => void) | undefined;
    const gl = canvas.getContext("webgl2", { premultipliedAlpha: true, antialias: false });
    if (gl) {
      const vertex = `#version 300 es
        layout(location = 0) in vec2 corner;
        layout(location = 1) in vec2 origin;
        layout(location = 2) in vec2 axis;
        layout(location = 3) in vec2 up;
        layout(location = 4) in float cell;
        layout(location = 5) in vec4 colour;
        uniform vec2 viewport;
        uniform vec2 cellSize;
        uniform vec2 atlasGrid;
        out vec2 uv;
        out vec4 tint;
        void main() {
          vec2 local = vec2((corner.x - 0.12) * cellSize.x, (corner.y - 0.72) * cellSize.y);
          vec2 at = origin + axis * local.x + up * local.y;
          gl_Position = vec4(at.x / viewport.x * 2.0 - 1.0, 1.0 - at.y / viewport.y * 2.0, 0.0, 1.0);
          uv = vec2((mod(cell, atlasGrid.x) + corner.x) / atlasGrid.x, (floor(cell / atlasGrid.x) + corner.y) / atlasGrid.y);
          tint = vec4(colour.rgb * colour.a, colour.a);
        }`;
      const fragment = `#version 300 es
        precision mediump float;
        in vec2 uv;
        in vec4 tint;
        uniform sampler2D atlas;
        out vec4 colour;
        void main() { colour = tint * texture(atlas, uv).a; }`;
      const compile = (type: number, source: string) => {
        const shader = gl.createShader(type)!;
        gl.shaderSource(shader, source);
        gl.compileShader(shader);
        return shader;
      };
      const program = gl.createProgram()!;
      gl.attachShader(program, compile(gl.VERTEX_SHADER, vertex));
      gl.attachShader(program, compile(gl.FRAGMENT_SHADER, fragment));
      gl.linkProgram(program);
      if (gl.getProgramParameter(program, gl.LINK_STATUS)) {
        gl.bindVertexArray(gl.createVertexArray());
        gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
        gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([0, 0, 1, 0, 0, 1, 1, 1]), gl.STATIC_DRAW);
        gl.enableVertexAttribArray(0);
        gl.vertexAttribPointer(0, 2, gl.FLOAT, false, 0, 0);
        const buffer = gl.createBuffer();
        gl.bindBuffer(gl.ARRAY_BUFFER, buffer);
        gl.bufferData(gl.ARRAY_BUFFER, instances.byteLength, gl.DYNAMIC_DRAW);
        const attribute = (location: number, size: number, offset: number) => {
          gl.enableVertexAttribArray(location);
          gl.vertexAttribPointer(location, size, gl.FLOAT, false, FLOATS * 4, offset * 4);
          gl.vertexAttribDivisor(location, 1);
        };
        attribute(1, 2, 0);
        attribute(2, 2, 2);
        attribute(3, 2, 4);
        attribute(4, 1, 6);
        attribute(5, 4, 7);
        gl.bindTexture(gl.TEXTURE_2D, gl.createTexture());
        gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, atlas);
        gl.generateMipmap(gl.TEXTURE_2D);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR_MIPMAP_LINEAR);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
        gl.useProgram(program);
        const viewport = gl.getUniformLocation(program, "viewport");
        gl.uniform2f(gl.getUniformLocation(program, "cellSize"), cellW, cellH);
        gl.uniform2f(gl.getUniformLocation(program, "atlasGrid"), columns, rows);
        gl.enable(gl.BLEND);
        gl.blendFunc(gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
        glDraw = () => {
          gl.viewport(0, 0, canvas.width, canvas.height);
          gl.clearColor(0, 0, 0, 0);
          gl.clear(gl.COLOR_BUFFER_BIT);
          gl.uniform2f(viewport, width, layer.height);
          gl.bindBuffer(gl.ARRAY_BUFFER, buffer);
          gl.bufferSubData(gl.ARRAY_BUFFER, 0, instances, 0, count * FLOATS);
          gl.drawArraysInstanced(gl.TRIANGLE_STRIP, 0, 4, count);
        };
      }
    }

    // WebGPU: BlackHole.range on the GPU (black-hole.wgsl).
    let gpuDraw: (() => void) | undefined;
    let gpuResize: (() => void) | undefined;
    const startGpu = async () => {
      const gpu = (navigator as unknown as { gpu?: GPU }).gpu;
      if (!gpu) return;
      const adapter = await gpu.requestAdapter();
      if (!adapter) return;
      const device = await adapter.requestDevice();
      const context = gpuCanvas.getContext("webgpu") as GPUCanvasContext | null;
      if (!context) return;
      const format = gpu.getPreferredCanvasFormat();
      context.configure({ device, format, alphaMode: "premultiplied" });
      const glyphData = new Float32Array(ORDER.flatMap((name) => strips[name].flatMap((g, index) => {
        const c = cellOf[name][index];
        const colour = looks[name][index].colour;
        return [c < 0 ? -1 : c % columns, c < 0 ? 0 : Math.floor(c / columns), colour[0], colour[1], colour[2], g.side];
      })));
      const glyphBuffer = device.createBuffer({ size: glyphData.byteLength, usage: GPUBufferUsage.STORAGE | GPUBufferUsage.COPY_DST });
      device.queue.writeBuffer(glyphBuffer, 0, glyphData);
      const armBuffer = device.createBuffer({ size: 12 * ORDER.length, usage: GPUBufferUsage.STORAGE | GPUBufferUsage.COPY_DST });
      const stepBuffer = device.createBuffer({ size: steps.byteLength, usage: GPUBufferUsage.STORAGE | GPUBufferUsage.COPY_DST });
      const SPACE_BYTES = 116;
      const spaceBuffer = device.createBuffer({ size: SPACE_BYTES, usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST });
      const spaceData = new ArrayBuffer(SPACE_BYTES);
      const spaceFloats = new Float32Array(spaceData);
      const spaceInts = new Int32Array(spaceData);
      // The atlas with its smaller sizes (mipmaps), so small glyphs do not shimmer.
      const levels = Math.floor(Math.log2(Math.max(atlas.width, atlas.height))) + 1;
      const texture = device.createTexture({
        size: [atlas.width, atlas.height],
        format: "rgba8unorm",
        mipLevelCount: levels,
        usage: GPUTextureUsage.TEXTURE_BINDING | GPUTextureUsage.COPY_DST | GPUTextureUsage.RENDER_ATTACHMENT,
      });
      for (let level = 0; level < levels; level += 1) {
        const w = Math.max(1, atlas.width >> level);
        const h = Math.max(1, atlas.height >> level);
        const scaled = document.createElement("canvas");
        scaled.width = w;
        scaled.height = h;
        const c = scaled.getContext("2d")!;
        c.imageSmoothingQuality = "high";
        c.drawImage(atlas, 0, 0, w, h);
        device.queue.copyExternalImageToTexture({ source: scaled }, { texture, mipLevel: level, premultipliedAlpha: true }, [w, h]);
      }
      device.addEventListener("uncapturederror", (event) => console.error("black hole WebGPU:", (event as GPUUncapturedErrorEvent).error.message));
      const module = device.createShaderModule({ code: wgsl });
      // A shader that does not compile leaves the WebGL fallback drawing.
      const problems = (await module.getCompilationInfo()).messages.filter((message) => message.type === "error");
      for (const message of problems) console.error(`black-hole.wgsl:${message.lineNum}:${message.linePos} ${message.message}`);
      if (problems.length > 0) return;
      const blend = { srcFactor: "one", dstFactor: "one-minus-src-alpha" } as const;
      const pipeline = device.createRenderPipeline({
        layout: "auto",
        vertex: { module, entryPoint: "glyphVertex" },
        fragment: { module, entryPoint: "glyphFragment", targets: [{ format, blend: { color: blend, alpha: blend } }] },
        primitive: { topology: "triangle-strip" },
      });
      const bindings = device.createBindGroup({
        layout: pipeline.getBindGroupLayout(0),
        entries: [
          { binding: 0, resource: { buffer: glyphBuffer } },
          { binding: 1, resource: { buffer: armBuffer } },
          { binding: 2, resource: { buffer: spaceBuffer } },
          { binding: 3, resource: { buffer: stepBuffer } },
          { binding: 4, resource: texture.createView() },
          { binding: 5, resource: device.createSampler({ magFilter: "linear", minFilter: "linear", mipmapFilter: "linear" }) },
        ],
      });
      // What changes only on a resize: the arms and most of the space.
      gpuResize = () => {
        gpuCanvas.width = Math.round(width * ratio);
        gpuCanvas.height = Math.round(layer.height * ratio);
        const armData = new ArrayBuffer(12 * ORDER.length);
        let first = 0;
        arms.forEach((arm, index) => {
          new Int32Array(armData, index * 12, 2).set([first, strips[arm.name].length]);
          new Float32Array(armData, index * 12 + 8, 1)[0] = arm.theta0;
          first += strips[arm.name].length;
        });
        device.queue.writeBuffer(armBuffer, 0, armData);
        device.queue.writeBuffer(stepBuffer, 0, steps);
        // Space, in BlackHole.range's order: head, fraction (per frame),
        // slots, then the rest.
        spaceInts[2] = slots;
        spaceFloats.set([
          width, layer.height, centre.x, centre.y, radius, PITCH, glyph, KNEE, SPIN,
          cosX, sinX, cosZ, sinZ, PERSPECTIVE,
          FADE_SIZE, FAR_START * height, FAR_LENGTH * height, -1, 1, // no side of the score is picked out
          cellW, cellH, columns, rows,
          DEPTH, SWAY, HAZE,
        ], 3);
      };
      gpuDraw = () => {
        // Per frame: where the strip is, where the centre is on the layer.
        // Nothing else.
        spaceInts[0] = Math.floor(drift) + SLOTS;
        spaceFloats[1] = drift - Math.floor(drift);
        spaceFloats[6] = centre.y;
        device.queue.writeBuffer(spaceBuffer, 0, spaceData);
        const encoder = device.createCommandEncoder();
        const pass = encoder.beginRenderPass({
          colorAttachments: [{ view: context.getCurrentTexture().createView(), loadOp: "clear", storeOp: "store", clearValue: { r: 0, g: 0, b: 0, a: 0 } }],
        });
        pass.setPipeline(pipeline);
        pass.setBindGroup(0, bindings);
        pass.draw(4, SLOTS * ORDER.length);
        pass.end();
        device.queue.submit([encoder.finish()]);
      };
      gpuResize();
      usingGpu = true;
      canvas.width = canvas.height = 1;
    };

    const measure = () => {
      const bounds = section.getBoundingClientRect();
      centrePageY = bounds.top + window.scrollY + bounds.height * 0.5;
    };
    const resize = () => {
      // The layer covers the window, at up to 2x so the glyphs stay sharp.
      ratio = Math.min(2, window.devicePixelRatio || 1);
      width = plane.offsetWidth;
      height = section.offsetHeight;
      const reach = (FAR_START + FAR_LENGTH) * height;
      layer.size({ top: height / 2 - reach, bottom: height / 2 + reach }, width, ratio);
      // Only the canvas in use takes memory.
      canvas.width = usingGpu ? 1 : Math.round(width * ratio);
      canvas.height = usingGpu ? 1 : Math.round(layer.height * ratio);
      measure();
      radius = Math.min(width * PLANE_RADIUS, height * PLANE_RADIUS_HEIGHT);
      glyph = GLYPH_MAX * Math.max(0.5, Math.min(1, width / GLYPH_SCALE_WIDTH));
      fillSteps();
      centre.x = width * 0.5;
      centre.y = height / 2 - layer.top;
      const first = (START_DEG * Math.PI) / 180;
      arms = ORDER.map((name, index) => ({ name, theta0: first + (index * 2 * Math.PI) / 3 }));
      gpuResize?.();
    };

    let drift = 0;
    let lastFrame = performance.now();
    const scriptTimes: number[] = [];
    const draw = (now: number) => {
      const started = performance.now();
      drift += GLYPHS_PER_SECOND * Math.max(0, Math.min(0.1, (now - lastFrame) / 1000));
      lastFrame = now;
      layer.follow();
      centre.y = height / 2 - layer.top;
      if (gpuDraw) gpuDraw();
      else {
        fill(drift);
        glDraw?.();
      }
      if (scriptTimes.length >= 240) scriptTimes.shift();
      scriptTimes.push(performance.now() - started);
    };
    if (document.documentElement.hasAttribute("data-range-local-preview")) {
      (window as unknown as { __blackHole?: unknown }).__blackHole = {
        renderer: () => (gpuDraw ? "webgpu" : glDraw ? "webgl2" : "none"),
        count: () => count,
        scriptTimes: () => scriptTimes.slice(),
        // On the plane: (distance between consecutive glyph centres) /
        // (glyph height), for glyphs across the whole strip.
        spacingRatios: () => {
          const ratios: number[] = [];
          for (let slot = 0; slot + 1 < slots; slot += 7) {
            const a = pathPoint(steps[slot * 2], 0);
            const ax = a.x;
            const ay = a.y;
            const b = pathPoint(steps[slot * 2 + 2], 0);
            const h = sizeAt(steps[slot * 2]) / radius;
            if (h * radius < 0.5) break;
            ratios.push(Math.hypot(b.x - ax, b.y - ay) / h);
          }
          return ratios;
        },
        handedness: () => {
          const values: number[] = [];
          for (let i = 0; i < count; i += Math.max(1, Math.floor(count / 64))) {
            const o = i * FLOATS;
            values.push(instances[o + 2] * instances[o + 5] - instances[o + 3] * instances[o + 4]);
          }
          return values;
        },
      };
    }

    // How centred the section is: it thins the rest of the song.
    const presence = () => {
      const middle = centrePageY - scroll - height / 2;
      return Math.max(0, Math.min(1, 1 - Math.abs(middle) / (height * 0.9)));
    };

    // How far the reader has come to its centre: 1 there and all the way
    // below. It silences the members for good.
    const reached = () => Math.max(0, Math.min(1, 1 - (centrePageY - scroll - height / 2) / (height * 0.9)));

    let frame = 0;
    let near = false;
    let onScreen = false;
    const loop = (now: number) => {
      frame = 0;
      draw(now);
      if (near && !document.hidden && !reduced) frame = perfFrame("whirlpool+layer/frame", loop);
    };
    const run = () => {
      if (!frame && near && !document.hidden) frame = perfFrame("whirlpool+layer/frame", loop);
    };
    const onScroll = () => {
      scroll = window.scrollY;
      if (onScreen) soundManager?.setLayerPresence?.("hole", presence());
      soundManager?.setLayerPresence?.("pastMembers", reached());
      if (near && layer.follow()) draw(performance.now());
    };
    // The arms reach far beyond the section: draw while it is within a
    // window and a half of the screen.
    const nearObserver = new IntersectionObserver(([entry]) => {
      near = entry?.isIntersecting ?? false;
      if (near) {
        measure();
        lastFrame = performance.now();
        run();
      }
    }, { rootMargin: "150% 0px" });
    // The song walks its scales while the section itself is on screen.
    const observer = new IntersectionObserver(([entry]) => {
      onScreen = entry?.isIntersecting ?? false;
      setWalkActive(onScreen);
      soundManager?.setLayerPresence?.("hole", onScreen ? presence() : 0);
    });
    const onVisibility = () => {
      lastFrame = performance.now();
      run();
    };
    const onResize = () => {
      // A phone's address bar coming or going changes nothing here.
      if (width === plane.offsetWidth && height === section.offsetHeight && ratio === Math.min(2, window.devicePixelRatio || 1)) {
        if (layer.follow()) draw(performance.now());
        return;
      }
      resize();
      draw(performance.now());
    };
    resize();
    draw(performance.now());
    if (new URLSearchParams(location.search).get("renderer") !== "webgl") {
      void startGpu().then(() => draw(performance.now())).catch(() => {});
    }
    nearObserver.observe(section);
    observer.observe(section);
    const sizes = new ResizeObserver(() => {
      measure();
      scroll = window.scrollY;
      soundManager?.setLayerPresence?.("pastMembers", reached());
      onResize(); // the layer's own width, which is settled only after the page is
    });
    sizes.observe(document.body);
    sizes.observe(section);
    sizes.observe(plane);
    window.addEventListener("scroll", timed("whirlpool/scroll", onScroll), { passive: true });
    document.addEventListener("visibilitychange", onVisibility);
    window.addEventListener("resize", onResize);
    void document.fonts?.ready.then(() => draw(performance.now()));
    return () => {
      nearObserver.disconnect();
      observer.disconnect();
      sizes.disconnect();
      window.removeEventListener("scroll", onScroll);
      document.removeEventListener("visibilitychange", onVisibility);
      window.removeEventListener("resize", onResize);
      if (frame) cancelAnimationFrame(frame);
      setWalkActive(false);
      soundManager?.setLayerPresence?.("hole", 0);
      soundManager?.setLayerPresence?.("pastMembers", 0);
    };
  });
</script>

<!-- The centre's place in the page, and the layer the spiral is on. -->
<section class="blackHole" data-perf-section="whirlpool" bind:this={section} aria-label="Today's Range: Math, ML and View, three loops of code spiralling into the page">
<div class="plane" aria-hidden="true" data-perf="whirlpool layer" bind:this={plane}>
  <canvas class:hidden={usingGpu} bind:this={canvas}></canvas>
  <canvas class:hidden={!usingGpu} bind:this={gpuCanvas}></canvas>
</div>
</section>

<style>
  .blackHole {
    width: 100%;
    height: max(560px, 100vh);
    position: relative;
  }

  /* Plain alpha (no blend mode: blending a window-sized layer made the
     browser recomposite the whole page every frame). Its height and place
     are page-layer.ts's. */
  .plane {
    position: absolute;
    top: 0;
    left: 50%;
    width: 100vw;
    will-change: transform;
    z-index: 1;
    pointer-events: none;
    overflow: hidden;
  }

  canvas {
    position: absolute;
    inset: 0;
    display: block;
    width: 100%;
    height: 100%;
  }

  canvas.hidden {
    visibility: hidden;
  }
</style>
