const FAR = 1e20;

/** Squared distances along one row or column (Felzenszwalb and Huttenlocher). */
function transformLine(
  grid: Float64Array,
  offset: number,
  stride: number,
  length: number,
  values: Float64Array,
  corners: Int32Array,
  borders: Float64Array,
) {
  corners[0] = 0;
  borders[0] = -FAR;
  borders[1] = FAR;
  values[0] = grid[offset]!;
  for (let q = 1, k = 0; q < length; q += 1) {
    values[q] = grid[offset + q * stride]!;
    let border: number;
    do {
      const r = corners[k]!;
      border = (values[q]! - values[r]! + q * q - r * r) / (q - r) / 2;
    } while (border <= borders[k]! && --k > -1);
    k += 1;
    corners[k] = q;
    borders[k] = border;
    borders[k + 1] = FAR;
  }
  for (let q = 0, k = 0; q < length; q += 1) {
    while (borders[k + 1]! < q) k += 1;
    const r = corners[k]!;
    grid[offset + q * stride] = values[r]! + (q - r) * (q - r);
  }
}

function transform(grid: Float64Array, width: number, height: number) {
  const longest = Math.max(width, height);
  const values = new Float64Array(longest);
  const corners = new Int32Array(longest);
  const borders = new Float64Array(longest + 1);
  for (let x = 0; x < width; x += 1) {
    transformLine(grid, x, width, height, values, corners, borders);
  }
  for (let y = 0; y < height; y += 1) {
    transformLine(grid, y * width, 1, width, values, corners, borders);
  }
}

/** Evens out the small steps the pixel grid leaves along slanted edges. */
function soften(field: Float32Array, width: number, height: number) {
  const copy = new Float32Array(field.length);
  const pass = (
    from: Float32Array,
    to: Float32Array,
    stride: number,
    count: number,
    position: (index: number) => number,
  ) => {
    for (let index = 0; index < from.length; index += 1) {
      const at = position(index);
      const back = Math.min(at, 3);
      const ahead = Math.min(count - 1 - at, 3);
      let sum = 0;
      for (let step = -back; step <= ahead; step += 1) {
        sum += from[index + step * stride]!;
      }
      to[index] = sum / (back + ahead + 1);
    }
  };
  for (let round = 0; round < 2; round += 1) {
    pass(field, copy, 1, width, (index) => index % width);
    pass(copy, field, width, height, (index) => Math.floor(index / width));
  }
  return field;
}

/**
 * How far every pixel is from the edge of the drawn shape, in pixels:
 * negative inside the shape, positive outside.
 */
export function distanceField({ data, width, height }: ImageData) {
  const outside = new Float64Array(width * height);
  const inside = new Float64Array(width * height);
  for (let index = 0; index < outside.length; index += 1) {
    const alpha = data[index * 4 + 3]! / 255;
    // A partly covered pixel lies on the edge, by as much as it is covered.
    outside[index] = alpha === 0 ? FAR : Math.max(0, 0.5 - alpha) ** 2;
    inside[index] = alpha === 1 ? FAR : Math.max(0, alpha - 0.5) ** 2;
  }
  transform(outside, width, height);
  transform(inside, width, height);
  const field = Float32Array.from(
    outside,
    (value, index) => Math.sqrt(value) - Math.sqrt(inside[index]!),
  );
  return soften(field, width, height);
}
