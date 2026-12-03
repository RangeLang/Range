// Where on the page the song changes scale. From the top it is in its home
// key; each place below changes it once the reader gets there, and scrolling
// back up changes it back. The rhythm asks on every downbeat, so a change
// always lands on one.
//
// A place with a `cue` needs both: the reader is there, and the piece itself
// starts to play. So the first ionian notes are Color's own strum.
//
// From Color to the whirlpool no note bends. The song changes one running
// part at a time: each moves from ionian to mixolydian once the scroll has
// passed its mark, on a bar of its own, with the first note it strikes there.
// What is still ringing rings out as it was. The two scales share their
// notes (C major and G mixolydian), so the parts agree while they are mixed.
import { homeKey, keyOf, placeSongKey, placedSongKey, songParts, type SongKey, type SongMode, type SongPart } from "$lib/audio/song-key";

export type SongCue = "color";

// `at`: how far down the window (0 top, 1 bottom) the place's top has to
// have come up to.
const places: readonly { selector: string; mode: SongMode; at: number; cue?: SongCue }[] = [
  { selector: '[data-now="construct"]', mode: "ionian", at: 0.7, cue: "color" },
];

// The whirlpool, and on from there: the parts' marks are spread evenly while
// its top comes up from `from` to `to` of the window.
const whirlpool = { selector: ".blackHole", from: 1.1, to: 0.35 };

// How far along that the reader is, 0 to 1.
function changeAlong() {
  const top = document.querySelector(whirlpool.selector)?.getBoundingClientRect().top;
  if (top === undefined) return 0;
  const along = (whirlpool.from - top / window.innerHeight) / (whirlpool.from - whirlpool.to);
  return Math.max(0, Math.min(1, along));
}

// Asked on every downbeat, before anything on it is struck, to put the song
// in the key for where the reader is. `playing`: what starts on this beat.
// `first`: the song's first beat, which starts in the right keys at once.
// `humRests`: the hum is silent, between two of its breaths.
export function moveSongKeys({ playing, first, humRests }: { playing?: SongCue; first: boolean; humRests: boolean }) {
  const along = changeAlong();
  const here = places.findLast(({ selector, at }) => {
    const top = document.querySelector(selector)?.getBoundingClientRect().top;
    return top !== undefined && top <= window.innerHeight * at;
  });
  const changing = along > 0 || (here?.mode === "ionian" && songParts.some((part) => placedSongKey(part).mode === "mixolydian"));
  if (!changing) {
    // While its cue is still to come the song stays as it is.
    if (!here) placeSongKey(homeKey);
    else if (!here.cue || here.cue === playing) placeSongKey(keyOf(here.mode));
    return;
  }

  const wanted = (part: SongPart): SongKey =>
    keyOf(along > 0 && along >= (songParts.indexOf(part) + 1) / songParts.length ? "mixolydian" : "ionian");
  const due = songParts.filter((part) => placedSongKey(part) !== wanted(part));
  if (first) {
    for (const part of due) placeSongKey(wanted(part), part);
    return;
  }
  // One part a bar, in order; on the way back the last to change is the
  // first to return. The hum only moves where it is silent.
  const ready = due.filter((part) => part !== "hum" || humRests);
  const next = ready.find((part) => wanted(part).mode === "mixolydian") ?? ready.at(-1);
  if (next) placeSongKey(wanted(next), next);
}
