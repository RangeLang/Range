// try/Mandelbrot.range again, line for line, so the page can print what the
// program would print for other numbers. Change one only together with the
// other, and check both against the compiler's program.
export type Picture = { width: number; height: number; centerX: number; centerY: number; zoom: number; detail: number };

function shade(steps: number, of: number) {
  if (steps === of) return " ";
  if (steps > 20) return "@";
  if (steps > 10) return "#";
  if (steps > 6) return "*";
  if (steps > 3) return ":";
  return ".";
}

export function mandelbrot(picture: Picture) {
  const lines: string[] = [];
  for (let row = 0; row < picture.height; row++) {
    let line = "";
    for (let column = 0; column < picture.width; column++) {
      const x = picture.centerX + ((column / picture.width - 0.5) * 3.2) / picture.zoom;
      const y = picture.centerY + ((row / picture.height - 0.5) * 2.4) / picture.zoom;
      let a = 0;
      let b = 0;
      let steps = 0;
      for (let step = 0; step < picture.detail; step++) {
        if (a * a + b * b < 4) {
          const next = a * a - b * b + x;
          b = 2 * a * b + y;
          a = next;
          steps = steps + 1;
        }
      }
      line += shade(steps, picture.detail);
    }
    lines.push(line);
  }
  return lines.join("\n");
}

/** A number as Range reads a Float: always with a decimal point. */
export function float(value: number) {
  const text = String(value);
  return text.includes(".") ? text : `${text}.0`;
}
