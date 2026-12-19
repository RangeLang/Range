// Equal-length axes at ±30°. Both the vector paths and the runners
// use this projection, including the vertical connections between decks.
export const drop = 7.5;
export function project(x: number, y: number, depth: number) {
  return [0.49 * (x - y), 0.49 * (x + y) / Math.sqrt(3) + depth - drop / 2];
}

export function createGraphLights(canvas: HTMLCanvasElement, span: number) {
  const gl = canvas.getContext("webgl", { alpha: true, antialias: false });
  if (!gl) return;
  const program = gl.createProgram();
  if (!program) return;
  const attach = (type: number, source: string) => {
    const shader = gl.createShader(type);
    if (!shader) return;
    gl.shaderSource(shader, source);
    gl.compileShader(shader);
    gl.attachShader(program, shader);
    gl.deleteShader(shader);
  };
  // Shade only a narrow strip around each segment, never the whole map.
  attach(gl.VERTEX_SHADER, `
    attribute vec2 corner;
    uniform vec4 ends;
    uniform vec2 scale;
    varying highp vec2 local;
    varying highp float span;
    void main() {
      vec2 axis = ends.zw - ends.xy;
      span = length(axis);
      axis /= max(span, 0.00001);
      local = vec2(corner.x * (span + 4.) - 2., corner.y * 2.);
      vec2 p = ends.xy + axis * local.x + vec2(-axis.y, axis.x) * local.y;
      gl_Position = vec4(p * scale, 0., 1.);
    }
  `);
  attach(gl.FRAGMENT_SHADER, `
    precision highp float;
    varying vec2 local;
    varying float span;
    uniform vec2 age;
    uniform float pixel;
    void main() {
      float t = clamp(local.x / span, 0., 1.);
      float brightness = max(0., 1. - mix(age.x, age.y, t));
      float distance = length(vec2(local.x - t * span, local.y));
      float core = 1. - smoothstep(.095 - pixel, .095 + pixel, distance);
      float glow = .46 * exp(-5. * distance * distance);
      // Fade into the blue of the route rather than flashing pure white.
      // The space layer inverts these colours.
      float alpha = .85 * min(1., core + glow) * smoothstep(0., 1., brightness);
      vec3 tint = mix(vec3(.05, .24, .51), vec3(.04, .09, .16), core * brightness);
      gl_FragColor = vec4(tint * alpha, alpha);
    }
  `);
  gl.linkProgram(program);
  if (!gl.getProgramParameter(program, gl.LINK_STATUS)) {
    console.warn("Graph light shader:", gl.getProgramInfoLog(program));
    gl.deleteProgram(program);
    return;
  }
  gl.useProgram(program);
  gl.enable(gl.BLEND);
  gl.blendFunc(gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
  const ends = gl.getUniformLocation(program, "ends");
  const age = gl.getUniformLocation(program, "age");
  const pixel = gl.getUniformLocation(program, "pixel");
  const scale = gl.getUniformLocation(program, "scale");
  const corner = gl.getAttribLocation(program, "corner");
  const quad = gl.createBuffer();
  gl.bindBuffer(gl.ARRAY_BUFFER, quad);
  gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([0,-1, 1,-1, 0,1, 1,1]), gl.STATIC_DRAW);
  gl.vertexAttribPointer(corner, 2, gl.FLOAT, false, 0, 0);
  gl.enableVertexAttribArray(corner);
  let units = 1;
  let originX = 0;
  let originY = 0;
  const resize = () => {
    const width = canvas.clientWidth, height = canvas.clientHeight;
    if (!width || !height) return;
    const density = Math.min(devicePixelRatio, 4096 / Math.max(width, height));
    canvas.width = Math.round(width * density);
    canvas.height = Math.round(height * density);
    gl.viewport(0, 0, canvas.width, canvas.height);
    // Match the unzoomed --diameter of the isometric paths.
    units = Math.min(width * .98, height, 1080) * density / span;
  };
  const observer = new ResizeObserver(resize);
  observer.observe(canvas);
  resize();
  return {
    clear(zoom: number, centerX: number, centerY: number) {
      originX = centerX;
      originY = centerY;
      const pixels = units * zoom;
      gl.uniform2f(scale, 2 * pixels / canvas.width, -2 * pixels / canvas.height);
      gl.uniform1f(pixel, .75 / pixels);
      gl.clear(gl.COLOR_BUFFER_BIT);
    },
    draw(ax: number, ay: number, bx: number, by: number, startAge: number, endAge: number) {
      if (ax === bx && ay === by) return;
      gl.uniform2f(age, startAge, endAge);
      gl.uniform4f(ends, ax - originX, ay - originY, bx - originX, by - originY);
      gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
    },
    destroy() {
      observer.disconnect();
      gl.deleteBuffer(quad);
      gl.deleteProgram(program);
    },
  };
}
