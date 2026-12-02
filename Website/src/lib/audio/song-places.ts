// Where on the page the song changes scale. From the top it is in its home
// key; each place below changes it once the reader gets there, and scrolling
// back up changes it back. The rhythm asks on every downbeat, so a change
// always lands on one.
//
// A place with a `cue` needs both: the reader is there, and the piece itself
// starts to play. So the first ionian notes are Color's own strum.
import { homeKey, keyOf, type SongKey, type SongMode } from "$lib/audio/song-key";

export type SongCue = "color";

// `at`: how far down the window (0 top, 1 bottom) the place's top has to
// have come up to.
const places: readonly { selector: string; mode: SongMode; at: number; cue?: SongCue }[] = [
  { selector: '[data-now="construct"]', mode: "ionian", at: 0.7, cue: "color" },
  { selector: ".blackHole", mode: "mixolydian", at: 0.5 }, // the whirlpool, and on from there
];

// The key for where the reader is, or undefined while its cue is still to
// come (the song then stays as it is). `playing`: what starts on this beat.
export function songKeyHere(playing?: SongCue): SongKey | undefined {
  const here = places.findLast(({ selector, at }) => {
    const top = document.querySelector(selector)?.getBoundingClientRect().top;
    return top !== undefined && top <= window.innerHeight * at;
  });
  if (!here) return homeKey;
  return here.cue && here.cue !== playing ? undefined : keyOf(here.mode);
}
