// The object under the objective: a patch of a culture of neurons on glass,
// in µm. Where the cell bodies are, where each neurite runs and how high
// above the glass, the boutons on the axons, and which boutons let
// vesicles go. Grown when the source's Neurons change, the same each time
// for the same numbers.
// This is not Range: it is the thing's shape, as a mesh is, and Thing.range
// images it. (It needs loops and a map to write into, which Range's GPU code
// has not.)
//
// The neurites grow as a slime mould finds its way (the Physarum model).
// Each grows from its cell body, or forks off an axon of its cell, a step
// at a time. At each step it smells the trail that others have left: ahead,
// and `sensorAngle` to each side, `sensorDistance` µm away. Strongest ahead:
// it goes on. Stronger to a side: it turns that way by `turn`. So neurites
// find each other and run together in bundles; left to itself one curves
// gently, and kinks now and then. When it is grown it leaves its own trail.

export const MOST_NEURONS = 40;
export const MOST_SPARKS = 4000;

// Tunables. Lengths in µm.
const PATCH = 80; // how far from the middle cell bodies lie: more than the field shows
const EDGE = 92; // a neurite that gets this far has left, and is followed no more
const FLASHING = 62; // boutons this near the middle may be ones that flash
const APART = 15; // the least between two cell bodies' middles
const STEP = 1.25; // a neurite's piece
const SQUARE = 0.5; // the trail map's square
const MAP = Math.ceil((EDGE * 2) / SQUARE);
const DENDRITES = 5; // of one neuron
const COLLATERALS = 64; // an axon's branches, and theirs, of one neuron
const LAYER = 3;
const FRAGMENTS = 80; // short fine twigs, of one neuron
const CLOUDS = 320; // places where sheets of membrane lie high in the culture
const BANDS = 8; // a cell body's skin, cut level into so many rings // how high above the glass most neurites run
const MEMBRANE = 0.044; // light from a µm² of membrane: a neurite 1 µm thick gives 0.14 a µm
const BODY = 0.2; // a cell body's skin has less sensor than a neurite's, by this

export type Growing = { sensorAngle: number; sensorDistance: number; turn: number };

function chances(seed: number) {
  return () => {
    seed = (seed + 0x6d2b79f5) | 0;
    let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

type Point = [x: number, y: number, z: number, way: number];
type Body = { x: number; y: number; across: number; tall: number; bright: number };

export function grow({ sensorAngle, sensorDistance, turn }: Growing) {
  const chance = chances(23);
  const about = () => chance() * 2 - 1;

  // The cell bodies: 10 to 15 µm across, flattened on the glass, each
  // neuron with as much sensor as it happens to make.
  const bodies: Body[] = [];
  for (let tries = 0; bodies.length < MOST_NEURONS && tries < 20000; tries++) {
    const [x, y] = [about() * PATCH, about() * PATCH];
    if (Math.hypot(x, y) > PATCH) continue;
    if (bodies.some((body) => Math.hypot(body.x - x, body.y - y) < APART)) continue;
    const across = 10 + 5 * chance();
    bodies.push({ x, y, across, tall: across * 0.6, bright: 0.5 + 1.5 * chance() ** 3 });
  }

  // The trail: how much has been left in each square of the patch.
  const trail = new Float32Array(MAP * MAP);
  const square = (x: number, y: number) => {
    const column = Math.floor((x + EDGE) / SQUARE);
    const row = Math.floor((y + EDGE) / SQUARE);
    return column < 0 || row < 0 || column >= MAP || row >= MAP ? -1 : row * MAP + column;
  };
  const smell = (x: number, y: number) => trail[square(x, y)] ?? 0;

  // Each neuron's beads, blobs and axons, kept apart so that the first so
  // many neurons are the first so many numbers.
  const beads: number[][] = bodies.map(() => []);
  const blobs: number[][] = bodies.map(() => []);
  const axons: Point[][][] = bodies.map(() => []);
  const boutons: [x: number, y: number, z: number, cell: number][] = [];
  const places: [x: number, y: number, z: number, cell: number][] = []; // every step of every neurite

  // A cell body: a hollow shell. Its light is its skin's, cut level into
  // rings of as much skin each, every ring at its own height: the one the
  // focus is at is a fine outline, the others haze. A ring is as wide as its
  // band of skin is, seen from above.
  bodies.forEach((body, cell) => {
    for (let band = 0; band < BANDS; band++) {
      const edge = (at: number) => Math.sqrt(1 - ((at / BANDS) * 2 - 1) ** 2);
      const [inner, outer] = [edge(band), edge(band + 1)].sort();
      blobs[cell]!.push(body.x, body.y, (body.tall * (band + 0.5)) / BANDS, (body.across * (inner! + outer!)) / 2, (MEMBRANE * BODY * Math.PI * body.across ** 2 * body.bright) / BANDS, cell, 1, 0.15 + body.across * (outer! - inner!) * 0.15);
    }
  });

  /** One neurite of a cell, from a place, a way, for a length; as thick at
      its start and its end as said. An axon has boutons. */
  const neurite = (cell: number, from: Point, length: number, thick: number, thin: number, axon: boolean) => {
    const body = bodies[cell]!;
    let [x, y, z, way] = from;
    // The height it keeps to: most near the glass, some up in the culture's
    // thickness.
    const level = chance() < 0.3 ? LAYER + 1.5 + 4 * chance() : Math.max(0.3, LAYER + about() * 0.7 + (axon ? 0 : -0.5));
    const climbs = chance() < 0.5; // over the cell bodies in its way, or round under them
    const heeds = chance() * 6.3; // when it minds the trail, and when not
    const own = 0.75 + 0.5 * chance(); // no two are quite as bright
    let curve = about() * 0.04; // how much it turns each step: slow to change
    // How much sensor its membrane has is rough along its length: bright
    // stretches, dim ones, and gaps.
    let rough = about();
    let gap = 0;
    const sensor: number[] = [];
    const points: Point[] = [];
    const steps = Math.max(3, Math.round(length / STEP));
    for (let index = 0; index <= steps; index++) {
      points.push([x, y, z, way]);
      rough = rough * 0.75 + about() * 0.75;
      gap = gap > 0 ? gap - 1 : chance() < 0.04 ? 1 + Math.floor(chance() * 4) : 0;
      sensor.push(gap > 0 ? 0.1 : Math.exp(rough * 0.9) / 1.2);
      if (Math.hypot(x, y) > EDGE) break;
      curve = curve * 0.9 + about() * 0.011;
      let wiggle = 0.22; // it is never straight for long; less so while it follows another
      if (index > 3 && Math.sin(index * 0.25 + heeds) > -0.45) {
        const ahead = smell(x + Math.cos(way) * sensorDistance, y + Math.sin(way) * sensorDistance);
        const left = smell(x + Math.cos(way + sensorAngle) * sensorDistance, y + Math.sin(way + sensorAngle) * sensorDistance);
        const right = smell(x + Math.cos(way - sensorAngle) * sensorDistance, y + Math.sin(way - sensorAngle) * sensorDistance);
        if (ahead > 0 && ahead >= left && ahead >= right) wiggle = 0.06;
        if (ahead < left && ahead < right) way += chance() < 0.5 ? turn : -turn;
        else if (left > ahead && left > right) way += turn;
        else if (right > ahead && right > left) way -= turn;
      }
      way += curve + about() * wiggle + (chance() < 0.05 ? about() * 0.6 : 0);
      x += Math.cos(way) * STEP;
      y += Math.sin(way) * STEP;
      // It keeps to its height, give or take a µm, up and down within a
      // few µm of its length, and goes up over a cell body that is in its
      // way.
      let over = 0;
      if (climbs) {
        for (const other of bodies) {
          const out = Math.hypot(other.x - x, other.y - y) / (other.across * 0.5);
          if (out < 1) over = Math.max(over, other.tall * Math.sqrt(1 - out * out) + 0.4);
        }
      }
      z = Math.max(0.2, over, z + (level - z) * 0.12 + about() * 0.6);
    }
    // Its beads, with one before its start and one beyond its end that
    // only say which way it goes there.
    const last = points.length - 1;
    const into = beads[cell]!;
    const bead = (point: Point, along: number, girth: number, light: number) => into.push(point[0], point[1], point[2], along, cell, girth, light, 0);
    const first = points[0]!;
    const end = points[last]!;
    bead([first[0] - Math.cos(first[3]) * STEP, first[1] - Math.sin(first[3]) * STEP, first[2], first[3]], -1, 0, 0);
    points.forEach((point, index) => {
      const along = index / last;
      const girth = thick + (thin - thick) * Math.min(1, along * 2.5);
      // The light of a µm of it is its membrane's: its girth round, with
      // as much sensor as it has there. It is fine where it starts and at
      // its tip.
      const light = MEMBRANE * Math.PI * girth * body.bright * own * sensor[index]! * Math.min(1, index / 2, (last - index) / 3);
      bead(point, along, girth, light);
    });
    bead([end[0] + Math.cos(end[3]) * STEP, end[1] + Math.sin(end[3]) * STEP, end[2], end[3]], -1, 0, 0);
    // Grown, it leaves its trail.
    for (const point of points) {
      const middle = square(point[0], point[1]);
      if (middle >= 0) trail[middle]! += 1;
      places.push([point[0], point[1], point[2], cell]);
    }
    if (!axon) {
      // A dendrite has spines: a head, 0.4 to 0.7 µm, half a µm to a µm
      // and a half out to a side, on a neck too fine to see.
      for (const point of points) {
        for (let spine = 0; spine < 2; spine++) {
          const out = (chance() < 0.5 ? 1 : -1) * (thick * 0.4 + 0.5 + chance());
          const head = 0.4 + 0.3 * chance();
          blobs[cell]!.push(point[0] + about() * 0.6 - Math.sin(point[3]) * out, point[1] + about() * 0.6 + Math.cos(point[3]) * out, Math.max(0.1, point[2] + about() * 0.8), head, MEMBRANE * Math.PI * head ** 2 * body.bright * (0.15 + 0.4 * chance()), cell, 0, 0);
        }
      }
      return;
    }
    if (thick < 0.2) return; // a twig has none of its own
    axons[cell]!.push(points);
    // Boutons: 0.5 to 1 µm, one every few µm of an axon. Most are faint, a
    // few bright, one in very many very bright.
    for (let at = 1 + 4 * chance(); at < last * STEP; at += 0.8 + 3 * chance()) {
      const index = Math.min(last - 1, Math.floor(at / STEP));
      const part = at / STEP - index;
      const [a, b] = [points[index]!, points[index + 1]!];
      const place: [number, number, number] = [a[0] + (b[0] - a[0]) * part, a[1] + (b[1] - a[1]) * part, a[2] + (b[2] - a[2]) * part];
      const across = 0.5 + 0.5 * chance();
      const much = chance();
      blobs[cell]!.push(...place, across, MEMBRANE * Math.PI * across ** 2 * body.bright * (0.12 + 0.5 * much ** 3) + 0.15 * much ** 16, cell, 0, 0);
      if (Math.hypot(place[0], place[1]) < FLASHING) boutons.push([...place, cell]);
    }
  };

  // Round by round, so that every neuron's neurites find the others'.
  for (let round = 0; round < DENDRITES + 1 + COLLATERALS; round++) {
    bodies.forEach((body, cell) => {
      if (round <= DENDRITES) {
        // From the cell body's rim: dendrites, 1 to 2 µm thick and
        // tapering, some tens of µm long; then the one axon, 0.3 to 0.5 µm,
        // which goes on out of the patch.
        const way = ((round + chance() * 0.7) / (DENDRITES + 1)) * Math.PI * 2 + cell;
        const from: Point = [body.x + Math.cos(way) * body.across * 0.45, body.y + Math.sin(way) * body.across * 0.45, 0.6 + body.tall * 0.3 * chance(), way];
        if (round < DENDRITES) neurite(cell, from, 22 + 40 * chance(), 1 + chance(), 0.35, false);
        else neurite(cell, from, 220 + 120 * chance(), 0.35 + 0.15 * chance(), 0.3, true);
        return;
      }
      // A branch: off an axon of this neuron, to one side of it. 0.2 to
      // 0.4 µm thick; a few are long.
      const own = axons[cell]!;
      const parent = own[Math.floor(chance() * own.length)]!;
      const from = parent[Math.floor(chance() * (parent.length - 1))]!;
      const side = (chance() < 0.5 ? 1 : -1) * (0.4 + 0.8 * chance());
      const thick = 0.2 + 0.2 * chance();
      neurite(cell, [from[0], from[1], from[2], from[3] + side], chance() < 0.2 ? 90 + 80 * chance() : 16 + 60 * chance() * chance(), thick, thick * 0.8, true);
    });
  }

  // Twigs: short fine ends of axon, 3 to 12 µm, off the axons everywhere.
  for (let twig = 0; twig < FRAGMENTS; twig++) {
    bodies.forEach((_, cell) => {
      const own = axons[cell]!;
      const parent = own[Math.floor(chance() * own.length)]!;
      const from = parent[Math.floor(chance() * (parent.length - 1))]!;
      neurite(cell, [from[0], from[1], from[2], from[3] + about() * 1.4], 3 + 9 * chance(), 0.19, 0.15, true);
    });
  }

  // The fine stuff between the fibres: small boutons, broken-off bits of
  // membrane, 0.25 to 0.6 µm, near a neurite and a little above or below
  // it; the more of it the more neurites pass the place, so that where
  // they meet or run together they are joined by a dusting of points.
  for (const [x, y, z, cell] of places) {
    if (Math.hypot(x, y) > EDGE - 6) continue;
    const passing = Math.min(5, trail[square(x, y)] ?? 1);
    for (let bits = Math.floor(0.25 + 0.4 * (passing - 1) + chance()); bits > 0; bits--) {
      const out = 0.3 + 2.4 * chance() ** 2;
      const way = chance() * Math.PI * 2;
      const across = 0.25 + 0.35 * chance();
      blobs[cell]!.push(x + Math.cos(way) * out, y + Math.sin(way) * out, Math.max(0.1, z + about() * 1.6), across, MEMBRANE * Math.PI * across ** 2 * bodies[cell]!.bright * (0.1 + 0.35 * chance() ** 2), cell, 0, 0);
    }
  }

  // Sheets of membrane high in the culture (glia lie over neurons, and
  // more neurites over those): patches 3 to 7 µm across, 6 to 14 µm above
  // the glass, in clouds where there is most below them. Far out of focus,
  // they are the uneven haze.
  for (let cloud = 0; cloud < CLOUDS && places.length; cloud++) {
    const [x, y, , cell] = places[Math.floor(chance() * places.length)]!;
    for (let sheet = 0; sheet < 8; sheet++) {
      const across = 3 + 4 * chance();
      blobs[cell]!.push(x + about() * 7, y + about() * 7, 6 + 8 * chance(), across, MEMBRANE * across ** 2 * 0.4 * (0.5 + chance()), cell, 0, 0);
    }
  }

  // Which boutons let vesicles go: so many of those near the middle, each
  // with its two seeds.
  const sparks = new Float32Array(MOST_SPARKS * 8);
  for (let index = 0; index < MOST_SPARKS && boutons.length; index++) {
    const bouton = boutons[Math.floor(chance() * boutons.length)]!;
    sparks.set([bouton[0], bouton[1], bouton[2], chance(), chance(), bouton[3], 0, 0], index * 8);
  }
  // How many beads and blobs the first so many neurons have.
  const upTo = (lists: number[][]) => lists.reduce((sums, list) => [...sums, sums[sums.length - 1]! + list.length / 8], [0]);
  return { beads: new Float32Array(beads.flat()), blobs: new Float32Array(blobs.flat()), sparks, beadsUpTo: upTo(beads), blobsUpTo: upTo(blobs) };
}
