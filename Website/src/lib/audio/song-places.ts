// Where on the page the song changes scale. From the top it is in its home
// key; each place below changes it once the reader gets there, and scrolling
// back up changes it back. The rhythm asks on every downbeat, so a change
// always lands on one.
import { homeKey, keyOf, type SongKey, type SongMode } from "$lib/audio/song-key";

// `at`: how far down the window (0 top, 1 bottom) the place's top has to
// have come up to.
const places: readonly { selector: string; mode: SongMode; at: number }[] = [
  { selector: '[data-now="construct"]', mode: "ionian", at: 0.7 }, // Color
  { selector: ".blackHole", mode: "mixolydian", at: 0.5 }, // the whirlpool, and on from there
];

export function songKeyHere(): SongKey {
  let key = homeKey;
  for (const { selector, mode, at } of places) {
    const top = document.querySelector(selector)?.getBoundingClientRect().top;
    if (top !== undefined && top <= window.innerHeight * at) key = keyOf(mode);
  }
  return key;
}
