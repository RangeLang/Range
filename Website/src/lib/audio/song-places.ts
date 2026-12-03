// Where on the page the song changes scale: it is in its home key, A aeolian,
// from the top and through the whirlpool, and in G mixolydian from the
// statement after it ("This is how you understand.") on.
//
// No note bends. The song changes one running part at a time: each moves once
// the scroll has passed its mark, on a bar of its own, with the first note it
// strikes there. What is still ringing rings out as it was. The two scales
// share their notes, so the parts agree while they are mixed. Scrolling back
// up changes the parts back the same way.
import { homeKey, keyOf, placeSongKey, placedSongKey, songParts, type SongPart } from "$lib/audio/song-key";

// The parts' marks are spread evenly while the statement's top comes up from
// `from` to `to` of the window (0 its top, 1 its bottom): all have changed
// as it reaches the middle.
const statement = { selector: ".statement.understand", from: 1.0, to: 0.55 };

// How far along that the reader is, 0 to 1.
function changeAlong() {
  const top = document.querySelector(statement.selector)?.getBoundingClientRect().top;
  if (top === undefined) return 0;
  const along = (statement.from - top / window.innerHeight) / (statement.from - statement.to);
  return Math.max(0, Math.min(1, along));
}

// Asked on every downbeat, before anything on it is struck, to put the song
// in the keys for where the reader is.
// `first`: the song's first beat, which starts in the right keys at once.
// `humRests`: the hum is silent, between two of its breaths.
export function moveSongKeys({ first, humRests }: { first: boolean; humRests: boolean }) {
  const along = changeAlong();
  const there = keyOf("mixolydian");
  const wanted = (part: SongPart) =>
    along >= (songParts.indexOf(part) + 1) / songParts.length ? there : homeKey;
  const due = songParts.filter((part) => placedSongKey(part) !== wanted(part));
  if (first) {
    for (const part of due) placeSongKey(wanted(part), part);
    return;
  }
  // One part a bar, in order; on the way back the last to change is the
  // first to return. The hum only moves where it is silent.
  const ready = due.filter((part) => part !== "hum" || humRests);
  const next = ready.find((part) => wanted(part) === there) ?? ready.at(-1);
  if (next) placeSongKey(wanted(next), next);
}
