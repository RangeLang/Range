// Draws a picture of a text bent over a mesh: every point of the picture can
// go anywhere, so letters bend too, not only whole lines. One WebGL canvas
// bends them all and hands each result to the text's own canvas in the page.

const COLUMNS = 48;
const ROW = 6; // px of text per row of the mesh

/** `left`: where the picture starts, from the text's left edge: a little before
    it, on a whole pixel of the window, where the browser puts a canvas anyway.
    There is an even number of rows. */
export type Picture = { texture: WebGLTexture; left: number; width: number; height: number; rows: number };

/** Where a point of the text goes: `x` px from its middle, `row` of its rows. */
export type Place = (x: number, row: number, out: { x: number; y: number }) => void;

const vertexSource = `#version 300 es
in vec2 place; in vec2 from;
uniform vec2 size;
out vec2 at;
void main() {
  at = from;
  gl_Position = vec4(place / size * 2.0 - 1.0, 0.0, 1.0);
  gl_Position.y = -gl_Position.y;
}`;

const fragmentSource = `#version 300 es
precision highp float;
in vec2 at;
uniform sampler2D picture;
out vec4 color;
void main() { color = texture(picture, at, -0.6); }`;

/** A picture of the text as the page lays it out, word by word. */
function paint(element: HTMLElement, scale: number): { canvas: HTMLCanvasElement; left: number } | undefined {
  const box = element.getBoundingClientRect();
  const left = Math.floor(box.left);
  const canvas = document.createElement("canvas");
  canvas.width = Math.ceil(box.right - left) * scale;
  canvas.height = Math.ceil(box.height * scale);
  const pen = canvas.getContext("2d");
  if (!pen || !canvas.width || !canvas.height) return undefined;
  pen.scale(scale, scale);
  pen.textBaseline = "alphabetic";
  const range = document.createRange();
  const walker = document.createTreeWalker(element, NodeFilter.SHOW_TEXT);
  while (walker.nextNode()) {
    const node = walker.currentNode as Text;
    const style = getComputedStyle(node.parentElement!);
    pen.font = `${style.fontStyle} ${style.fontWeight} ${style.fontSize} ${style.fontFamily}`;
    if ("letterSpacing" in pen) pen.letterSpacing = style.letterSpacing === "normal" ? "0px" : style.letterSpacing;
    pen.fillStyle = style.color;
    const { fontBoundingBoxAscent: above, fontBoundingBoxDescent: below } = pen.measureText("x");
    for (const word of node.data.matchAll(/\S+/g)) {
      range.setStart(node, word.index);
      range.setEnd(node, word.index + word[0].length);
      const bounds = range.getBoundingClientRect();
      pen.fillText(word[0], bounds.left - left, bounds.top - box.top + (bounds.height + above - below) / 2);
    }
  }
  return { canvas, left: left - box.left };
}

export function createTextTube() {
  const canvas = document.createElement("canvas");
  const gl = canvas.getContext("webgl2", { alpha: true, premultipliedAlpha: true, antialias: true });
  if (!gl) return undefined;
  const program = gl.createProgram();
  for (const [type, source] of [[gl.VERTEX_SHADER, vertexSource], [gl.FRAGMENT_SHADER, fragmentSource]] as const) {
    const shader = gl.createShader(type);
    if (!shader) return undefined;
    gl.shaderSource(shader, source);
    gl.compileShader(shader);
    gl.attachShader(program, shader);
  }
  gl.linkProgram(program);
  if (!gl.getProgramParameter(program, gl.LINK_STATUS)) return undefined;
  gl.useProgram(program);
  const size = gl.getUniformLocation(program, "size");
  gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
  gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, gl.createBuffer());
  [["place", 0], ["from", 8]].forEach(([name, offset]) => {
    const at = gl.getAttribLocation(program, name as string);
    gl.enableVertexAttribArray(at);
    gl.vertexAttribPointer(at, 2, gl.FLOAT, false, 16, offset as number);
  });
  gl.enable(gl.BLEND);
  gl.blendFunc(gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
  const sharper = gl.getExtension("EXT_texture_filter_anisotropic");

  return {
    /** Pictures the text as it lies in the page now. */
    picture(element: HTMLElement, scale: number, old?: Picture): Picture | undefined {
      if (old) gl.deleteTexture(old.texture);
      const made = paint(element, scale);
      if (!made) return undefined;
      const { canvas: painted, left } = made;
      const texture = gl.createTexture();
      gl.bindTexture(gl.TEXTURE_2D, texture);
      gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, true);
      gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, painted);
      gl.generateMipmap(gl.TEXTURE_2D);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR_MIPMAP_LINEAR);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
      if (sharper) gl.texParameterf(gl.TEXTURE_2D, sharper.TEXTURE_MAX_ANISOTROPY_EXT, 8);
      const width = painted.width / scale;
      const height = painted.height / scale;
      return { texture, left, width, height, rows: 2 * Math.max(1, Math.ceil(height / ROW / 2)) };
    },

    /** Bends the picture onto `target`, which lies over the text. */
    draw({ texture, width, height, rows }: Picture, place: Place, target: HTMLCanvasElement, scale: number) {
      const vertices = new Float32Array((COLUMNS + 1) * (rows + 1) * 4);
      const out = { x: 0, y: 0 };
      let at = 0;
      for (let row = 0; row <= rows; row += 1) {
        for (let column = 0; column <= COLUMNS; column += 1) {
          place((column / COLUMNS - 0.5) * width, row, out);
          vertices.set([out.x + width / 2, out.y, column / COLUMNS, row / rows], at);
          at += 4;
        }
      }
      const corners = new Uint16Array(COLUMNS * rows * 6);
      at = 0;
      for (let row = 0; row < rows; row += 1) {
        for (let column = 0; column < COLUMNS; column += 1) {
          const first = row * (COLUMNS + 1) + column;
          const under = first + COLUMNS + 1;
          corners.set([first, first + 1, under, first + 1, under + 1, under], at);
          at += 6;
        }
      }
      const wide = Math.ceil(width * scale);
      const tall = Math.ceil(height * scale);
      if (canvas.width < wide || canvas.height < tall) {
        canvas.width = Math.max(canvas.width, wide);
        canvas.height = Math.max(canvas.height, tall);
      }
      if (target.width !== wide || target.height !== tall) {
        target.width = wide;
        target.height = tall;
      }
      gl.viewport(0, canvas.height - tall, wide, tall);
      gl.clearColor(0, 0, 0, 0);
      gl.clear(gl.COLOR_BUFFER_BIT);
      gl.uniform2f(size, wide / scale, tall / scale);
      gl.bindTexture(gl.TEXTURE_2D, texture);
      gl.bufferData(gl.ARRAY_BUFFER, vertices, gl.STREAM_DRAW);
      gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, corners, gl.STREAM_DRAW);
      gl.drawElements(gl.TRIANGLES, corners.length, gl.UNSIGNED_SHORT, 0);
      const pen = target.getContext("2d");
      pen?.clearRect(0, 0, wide, tall);
      pen?.drawImage(canvas, 0, 0, wide, tall, 0, 0, wide, tall);
    },

    /** Whether the browser has taken the canvas away (phones do, when busy). */
    lost: () => gl.isContextLost(),

    close() {
      gl.getExtension("WEBGL_lose_context")?.loseContext();
    },
  };
}
