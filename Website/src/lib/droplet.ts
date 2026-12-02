// A droplet of clear glass on WebGPU (droplet.wgsl): shows a canvas, the page
// under it drawn large, magnified, and can be pulled out of shape. Without
// WebGPU there is simply no droplet.
import wgsl from "$lib/droplet.wgsl?raw";

// The canvas reaches this many radii from the middle, so a pulled droplet
// and its shadow fit.
export const DROPLET_REACH = 2.2;
// How far it can be pulled, however far the hand goes (radii).
const LONGEST_PULL = 0.6;

type Vector = { x: number; y: number };
// Its shape, in radii from where it rests, and the square of the page that
// shows through it.
export type DropletShape = {
  pull: Vector;
  grip: Vector; // where it is held
  page: { x: number; y: number; half: number };
};

// How it gives: firm, like glass that is just soft enough. It resists more
// the further it is pulled, and eases back without a wobble when let go.
export function createDropletBody() {
  const pull = { x: 0, y: 0 };
  const speed = { x: 0, y: 0 };
  const target = { x: 0, y: 0 };
  const grip = { x: 0, y: 0 };
  let held = false;
  return {
    // Taken hold of at a place (radii from its middle).
    hold(x: number, y: number) {
      held = true;
      grip.x = x * 0.8;
      grip.y = y * 0.8;
    },
    // The hand is this far from where it took hold (radii).
    pullTo(x: number, y: number) {
      const far = Math.hypot(x, y) || 1e-6;
      const give = (LONGEST_PULL * (1 - Math.exp(-far / LONGEST_PULL))) / far;
      target.x = x * give;
      target.y = y * give;
    },
    release() {
      held = false;
      target.x = target.y = 0;
    },
    // Straight to where it is going, for reduced motion.
    settle() {
      pull.x = target.x;
      pull.y = target.y;
      speed.x = speed.y = 0;
    },
    step(seconds: number) {
      const stiffness = held ? 500 : 240;
      const damping = 2 * Math.sqrt(stiffness); // never past where it is going
      const steps = Math.max(1, Math.ceil(seconds / 0.004));
      const dt = seconds / steps;
      for (let index = 0; index < steps; index += 1) {
        for (const axis of ["x", "y"] as const) {
          speed[axis] += (stiffness * (target[axis] - pull[axis]) - damping * speed[axis]) * dt;
          pull[axis] += speed[axis] * dt;
        }
      }
    },
    shape(): DropletShape {
      return {
        pull: { ...pull },
        grip: { ...grip },
        page: { x: pull.x / 2, y: pull.y / 2, half: 1.04 + Math.max(Math.abs(pull.x), Math.abs(pull.y)) / 2 },
      };
    },
  };
}

export type Droplet = {
  // radius in canvas pixels; page is a square canvas of shape.page.
  draw: (page: HTMLCanvasElement, radius: number, zoom: number, shape: DropletShape) => void;
  dispose: () => void;
};

export async function createDroplet(canvas: HTMLCanvasElement): Promise<Droplet | undefined> {
  const gpu = (navigator as unknown as { gpu?: GPU }).gpu;
  const adapter = await gpu?.requestAdapter();
  if (!gpu || !adapter) return undefined;
  const device = await adapter.requestDevice();
  const context = canvas.getContext("webgpu") as GPUCanvasContext | null;
  const module = device.createShaderModule({ code: wgsl });
  const problems = (await module.getCompilationInfo()).messages.filter((message) => message.type === "error");
  for (const message of problems) console.error(`droplet.wgsl:${message.lineNum}:${message.linePos} ${message.message}`);
  if (!context || problems.length > 0) {
    device.destroy();
    return undefined;
  }
  const format = gpu.getPreferredCanvasFormat();
  context.configure({ device, format, alphaMode: "premultiplied" });
  const pipeline = device.createRenderPipeline({
    layout: "auto",
    vertex: { module, entryPoint: "dropletVertex" },
    fragment: { module, entryPoint: "dropletFragment", targets: [{ format }] },
    primitive: { topology: "triangle-list" },
  });
  const uniforms = device.createBuffer({ size: 48, usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST });
  const sampler = device.createSampler({ magFilter: "linear", minFilter: "linear" });
  let texture: GPUTexture | undefined;
  let bindings: GPUBindGroup | undefined;
  return {
    draw(page, radius, zoom, shape) {
      if (!texture || texture.width !== page.width) {
        texture?.destroy();
        texture = device.createTexture({
          size: [page.width, page.height],
          format: "rgba8unorm",
          usage: GPUTextureUsage.TEXTURE_BINDING | GPUTextureUsage.COPY_DST | GPUTextureUsage.RENDER_ATTACHMENT,
        });
        bindings = device.createBindGroup({
          layout: pipeline.getBindGroupLayout(0),
          entries: [
            { binding: 0, resource: { buffer: uniforms } },
            { binding: 1, resource: texture.createView() },
            { binding: 2, resource: sampler },
          ],
        });
      }
      device.queue.copyExternalImageToTexture({ source: page }, { texture, premultipliedAlpha: true }, [page.width, page.height]);
      device.queue.writeBuffer(uniforms, 0, new Float32Array([
        canvas.width / 2, canvas.height / 2, radius, zoom,
        shape.pull.x, shape.pull.y, shape.grip.x, shape.grip.y,
        shape.page.x, shape.page.y, shape.page.half,
      ]));
      const encoder = device.createCommandEncoder();
      const pass = encoder.beginRenderPass({
        colorAttachments: [{ view: context.getCurrentTexture().createView(), loadOp: "clear", storeOp: "store", clearValue: { r: 0, g: 0, b: 0, a: 0 } }],
      });
      pass.setPipeline(pipeline);
      pass.setBindGroup(0, bindings!);
      pass.draw(3);
      pass.end();
      device.queue.submit([encoder.finish()]);
    },
    dispose: () => device.destroy(),
  };
}
