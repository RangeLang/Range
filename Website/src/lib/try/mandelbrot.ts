// try/Mandelbrot.range again, line for line, so the page can print what the
// program would print for other numbers. Change one only together with the
// other, and check both against the compiler's program.
export type Picture = { width: number; height: number; centerX: number; centerY: number; zoom: number; detail: number; limit: number };

function flight(x: number, y: number, most: number) {
  let a = 0;
  let b = 0;
  for (let step = 0; step < most; step++) {
    if (a * a + b * b >= 4) return step;
    const next = a * a - b * b + x;
    b = 2 * a * b + y;
    a = next;
  }
  return most;
}

function shade(steps: number, of: number) {
  if (steps === of) return " ";
  if (steps > 20) return "@";
  if (steps > 10) return "#";
  if (steps > 6) return "*";
  if (steps > 3) return ":";
  return ".";
}

export function mandelbrot(picture: Picture) {
  const wide = 3.2 / picture.zoom;
  const tall = 2.4 / picture.zoom;
  let fewest = picture.limit;
  for (let row = 0; row < picture.height; row++) {
    for (let column = 0; column < picture.width; column++) {
      const x = picture.centerX + (column / picture.width - 0.5) * wide;
      const y = picture.centerY + (row / picture.height - 0.5) * tall;
      const steps = flight(x, y, fewest);
      if (steps < fewest) fewest = steps;
    }
  }
  const lines: string[] = [];
  for (let row = 0; row < picture.height; row++) {
    let line = "";
    for (let column = 0; column < picture.width; column++) {
      const x = picture.centerX + (column / picture.width - 0.5) * wide;
      const y = picture.centerY + (row / picture.height - 0.5) * tall;
      const steps = flight(x, y, fewest + picture.detail);
      line += shade(steps - fewest, picture.detail);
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
