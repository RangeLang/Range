// The intro song's key: one root and one scale for every pitched voice.
//
// The song is written in A minor (A aeolian in just ratios over A = 220 Hz),
// and every voice keeps writing its notes that way. `keyed(hz)` moves such a
// note into the current key by scale degree: the A minor degree nearest it
// becomes the same degree of the current key, in the same octave relative to the
// root, exactly in just tuning. Tuned filters move with the root
// (`rootRatio`).
//
// The song can be in five modes on the same white notes; only the root and
// the mode change. Each root sits in the octave nearest A = 220 Hz, so the
// registers stay put. Home is A aeolian; the page moves the song to C ionian
// at Color and to G mixolydian at the whirlpool (song-places.ts). The others
// are for listening, from the local panel. Dorian and lydian are not used.

export type SongMode = "mixolydian" | "aeolian" | "ionian" | "phrygian" | "locrian";

export type SongKey = {
  note: string; // "G"
  mode: SongMode;
  root: number; // Hz
  ratios: readonly number[]; // seven just ratios from the root, degree 0 to 6
  // Held notes (drones, the hum) that would grind in this mode move to
  // another degree: written degree -> degree held instead.
  drones?: Readonly<Record<number, number>>;
};

const A = 220;

const ratios = {
  aeolian: [1, 9 / 8, 6 / 5, 4 / 3, 3 / 2, 8 / 5, 9 / 5],
  phrygian: [1, 16 / 15, 6 / 5, 4 / 3, 3 / 2, 8 / 5, 9 / 5],
  mixolydian: [1, 9 / 8, 5 / 4, 4 / 3, 3 / 2, 5 / 3, 9 / 5],
  ionian: [1, 9 / 8, 5 / 4, 4 / 3, 3 / 2, 5 / 3, 15 / 8],
  locrian: [1, 16 / 15, 6 / 5, 4 / 3, 64 / 45, 8 / 5, 9 / 5],
} as const;

// The table: edit a row to change a mode's key. Roots are just ratios over A.
export const songKeys: readonly SongKey[] = [
  { note: "A", mode: "aeolian", root: A, ratios: ratios.aeolian },
  // The held A minor 7 becomes a plain C major: its B holds G, and Color's
  // own chords (ThreeFourRhythm) add the sevenths and ninths.
  { note: "C", mode: "ionian", root: A * 6 / 5, ratios: ratios.ionian, drones: { 6: 4 } },
  // The held A minor 7 becomes G7 here; its F (a tritone over B) holds D.
  { note: "G", mode: "mixolydian", root: A * 9 / 10, ratios: ratios.mixolydian, drones: { 6: 4 } },
  { note: "E", mode: "phrygian", root: A * 3 / 4, ratios: ratios.phrygian },
  // Locrian has no perfect fifth: a held fifth holds the root.
  { note: "B", mode: "locrian", root: A * 9 / 8, ratios: ratios.locrian, drones: { 4: 0 } },
];

// The key the song is written in (A minor), which is also its home.
const written = songKeys[0];
export const homeKey = written;

export function keyOf(mode: SongMode): SongKey {
  return songKeys.find((key) => key.mode === mode) ?? homeKey;
}

// The parts that run side by side, each in a key of its own, so the song can
// change scale one part at a time (song-places.ts), in this order: the
// whirlpool's music box, the function's calls, the pieces in today's syntax,
// the two woods, the low line, and last the hum, with the enum's held notes.
export const songParts = ["pins", "calls", "pieces", "woods", "line", "hum"] as const;
export type SongPart = (typeof songParts)[number];

// The key of each part's place on the page.
const placed = Object.fromEntries(songParts.map((part) => [part, homeKey])) as Record<SongPart, SongKey>;
let held: SongKey | undefined; // chosen by hand in the local panel, for every part
let heard: SongKey = homeKey; // the hum's key, as the listeners last had it
const listeners = new Set<(key: SongKey) => void>();

// The key a part is in. The hum holds the song's chord, so its key is the
// song's.
export function songKey(part: SongPart = "hum"): SongKey {
  return held ?? placed[part];
}

function settle() {
  const key = songKey();
  if (key === heard) return;
  heard = key;
  for (const listener of listeners) listener(key);
}

// The key the page puts a part in, or every part together.
export function placeSongKey(key: SongKey, part?: SongPart) {
  for (const each of part ? [part] : songParts) placed[each] = key;
  settle();
}

// Where the page has put a part, whatever the local panel holds.
export function placedSongKey(part: SongPart): SongKey {
  return placed[part];
}

// Holds one key wherever the reader is; undefined follows the page again.
export function holdSongKey(key: SongKey | undefined) {
  held = key;
  settle();
}

// Called with the hum's new key whenever it changes; returns an unsubscribe.
export function onSongKeyChange(listener: (key: SongKey) => void) {
  listeners.add(listener);
  return () => {
    listeners.delete(listener);
  };
}

// The frequency of a degree (0 to 6, wrapping into further octaves) of a
// key, `octave` octaves from the root.
export function degree(n: number, octave = 0, key = songKey()) {
  const wrapped = ((n % 7) + 7) % 7;
  const octaves = octave + Math.floor(n / 7);
  return key.root * key.ratios[wrapped] * 2 ** octaves;
}

// How far the current root sits from A: for tuned filters and resonators.
export function rootRatio(key = songKey()) {
  return key.root / A;
}

// The A minor degree and octave nearest a frequency.
function writtenDegree(hz: number) {
  const octaves = Math.floor(Math.log2(hz / A));
  const within = hz / A / 2 ** octaves;
  let best = 0;
  let bestCents = Infinity;
  written.ratios.forEach((ratio, index) => {
    for (const candidate of [ratio, ratio * 2]) {
      const cents = Math.abs(1_200 * Math.log2(within / candidate));
      if (cents < bestCents) {
        bestCents = cents;
        best = candidate === ratio ? index : index + 7;
      }
    }
  });
  return { degree: best % 7, octave: octaves + Math.floor(best / 7) };
}

// A note written in A minor, in the key its part is in (the hum's if none is
// named): it lands exactly on the
// key's just degree nearest to it, so every voice shares one scale and one
// tuning (a tempered or slightly off note is pulled onto the scale).
// `steps` moves it further along the scale (-1 is the degree below).
// `drone` marks a held note: it follows the key's `drones` table, so the
// notes held together stay pure (no tritone or wolf) in every mode.
export function keyed(
  hz: number,
  options: { drone?: boolean; steps?: number; part?: SongPart } = {},
) {
  const key = songKey(options.part);
  const place = writtenDegree(hz);
  const n = place.degree + (options.steps ?? 0);
  const wrapped = ((n % 7) + 7) % 7;
  const held = options.drone ? key.drones?.[wrapped] : undefined;
  return degree(held === undefined ? n : n - wrapped + held, place.octave, key);
}
