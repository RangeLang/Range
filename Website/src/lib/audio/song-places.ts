// Where on the page the song changes scale. From the top it is in its home
// key; each place below changes it once the reader gets there, and scrolling
// back up changes it back. The rhythm asks on every downbeat, so a change
// always lands on one.
//
// A place with a `cue` needs both: the reader is there, and the piece itself
// starts to play. So the first ionian notes are Color's own strum.
//
// From Color to the whirlpool the scale does not change, it slides: every
// note glides from ionian into mixolydian with the scroll, and back again
// (slideHere, asked on every scroll).
import { homeKey, keyBetween, keyOf, type SongKey, type SongMode } from "$lib/audio/song-key";

export type SongCue = "color";

// `at`: how far down the window (0 top, 1 bottom) the place's top has to
// have come up to.
const places: readonly { selector: string; mode: SongMode; at: number; cue?: SongCue }[] = [
  { selector: '[data-now="construct"]', mode: "ionian", at: 0.7, cue: "color" },
];

// The whirlpool, and on from there: the slide runs while its top comes up
// from `from` to `to` of the window.
const whirlpool = { selector: ".blackHole", from: 1.1, to: 0.35 };

// How far along the slide the reader is, 0 to 1.
function slideAlong() {
  const top = document.querySelector(whirlpool.selector)?.getBoundingClientRect().top;
  if (top === undefined) return 0;
  const along = (whirlpool.from - top / window.innerHeight) / (whirlpool.from - whirlpool.to);
  const bounded = Math.max(0, Math.min(1, along));
  return bounded * bounded * (3 - 2 * bounded);
}

// The key on the slide, for a song that is already on it (`now`); undefined
// for any other, which joins on a downbeat first.
export function slideHere(now: SongKey): SongKey | undefined {
  if (now.mode !== "ionian" && now.mode !== "mixolydian") return undefined;
  return keyBetween(keyOf("ionian"), keyOf("mixolydian"), slideAlong());
}

// The key for where the reader is, or undefined while its cue is still to
// come (the song then stays as it is). `playing`: what starts on this beat.
export function songKeyHere(playing?: SongCue): SongKey | undefined {
  const along = slideAlong();
  if (along > 0) return keyBetween(keyOf("ionian"), keyOf("mixolydian"), along);
  const here = places.findLast(({ selector, at }) => {
    const top = document.querySelector(selector)?.getBoundingClientRect().top;
    return top !== undefined && top <= window.innerHeight * at;
  });
  if (!here) return homeKey;
  return here.cue && here.cue !== playing ? undefined : keyOf(here.mode);
}
