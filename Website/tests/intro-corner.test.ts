import { expect, test } from "bun:test";
import { cornerLight } from "../src/lib/intro/corner-light";

for (const corners of [3, 4, 5]) {
  test(`each of ${corners} corners is lit on its own beat, and only then`, () => {
    for (let beat = 0; beat < 3 * corners; beat += 1) {
      for (let corner = 0; corner < corners; corner += 1) {
        expect(cornerLight(beat, corner, corners)).toBe(corner === beat % corners ? 1 : 0);
      }
    }
  });

  test(`the light of ${corners} corners comes and goes evenly, one name at a time`, () => {
    for (let position = 0; position < corners; position += 0.01) {
      const lit = Array.from({ length: corners }, (_, corner) => cornerLight(position, corner, corners));
      expect(lit.filter((light) => light > 0).length).toBeLessThanOrEqual(1);
    }
    expect(cornerLight(0.2, 0, corners)).toBeCloseTo(cornerLight(corners - 0.2, 0, corners), 10);
  });
}
