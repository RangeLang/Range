// The thing at the end of the intro, as Range source: what it starts as, what
// its numbers say, and the colours of its tokens. It is a program the
// compiler accepts; here only its numbers are read, as they are typed.

export const thingSource = `Neurons {
    let count: 24
    let sensorAngle: 0.5
    let sensorDistance: 2.0
    let turn: 0.25
}

Sparks {
    let count: 1600
    let rate: 1.6
}

Microscope {
    let field: 90.0
    let focus: 3.0
    let depthOfField: 1.0
    let exposure: 1.0
}

Thing {
    let size: 1.0
    let grain: 0.22
    let slowed: 5.0
    let neurons: Neurons()
    let sparks: Sparks()
    let microscope: Microscope()
}`;

// What each number is to the thing, and how far it can be dragged.
// Lengths are µm, the rate is a second's, of the neurons' own time.
const numbers = {
  "Neurons.count": { name: "neurons", from: 0, to: 40, step: 1, decimals: 0 },
  "Neurons.sensorAngle": { name: "sensorAngle", from: 0, to: 1.6, step: 0.01, decimals: 2 },
  "Neurons.sensorDistance": { name: "sensorDistance", from: 0, to: 8, step: 0.1, decimals: 1 },
  "Neurons.turn": { name: "turn", from: 0, to: 1.2, step: 0.01, decimals: 2 },
  "Sparks.count": { name: "sparks", from: 0, to: 4000, step: 10, decimals: 0 },
  "Sparks.rate": { name: "rate", from: 0, to: 10, step: 0.1, decimals: 1 },
  "Microscope.field": { name: "field", from: 20, to: 120, step: 1, decimals: 1 },
  "Microscope.focus": { name: "focus", from: 0, to: 12, step: 0.05, decimals: 2 },
  "Microscope.depthOfField": { name: "depthOfField", from: 0.1, to: 6, step: 0.05, decimals: 2 },
  "Microscope.exposure": { name: "exposure", from: 0, to: 3, step: 0.02, decimals: 2 },
  "Thing.size": { name: "size", from: 0, to: 1.3, step: 0.01, decimals: 2 },
  "Thing.grain": { name: "grain", from: 0, to: 0.6, step: 0.01, decimals: 2 },
  "Thing.slowed": { name: "slowed", from: 1, to: 40, step: 0.5, decimals: 1 },
} as const;
export type ThingNumber = keyof typeof numbers;
export type ThingValues = Record<(typeof numbers)[ThingNumber]["name"], number>;
export const thingValues = Object.values(numbers).map((number) => number.name);

const NUMBER = /^(?:Float(?:<bits:\s*\d+>)?\(\s*(?:value:\s*)?)?(-?\d+(?:\.\d+)?)\)?$/;

type Member = { construct: string; name: string; value: string; row: number; start: number; column: number };

/** The source's members, each with the construct it is in and where its value is. */
function members(source: string): Member[] {
  let construct = "";
  let start = 0;
  return source.split("\n").flatMap((whole, row) => {
    const at = start;
    start += whole.length + 1;
    const line = whole.replace(/\/\/.*$/, "");
    const opened = /^\s*([A-Z]\w*)\s*\{/.exec(line);
    if (opened) construct = opened[1]!;
    const [, before, name, value] = /^(\s*(?:let|state)\s+([A-Za-z_]\w*)\s*(?::\s*)?)(.*?)\s*$/.exec(line) ?? [];
    const member = name && construct ? [{ construct, name, value: value!, row, start: at + before!.length, column: before!.length }] : [];
    if (/^\s*\}/.test(line)) construct = "";
    return member;
  });
}

/** What the source says. What is not in it, or not in the Thing, is 0: it is
    not there to see either. A number that cannot be read (yet) keeps the
    value it had, and its line is named in `unread`. */
export function readThing(source: string, before: ThingValues): { values: ThingValues; unread: Set<number> } {
  const values = Object.fromEntries(thingValues.map((name) => [name, 0])) as ThingValues;
  const unread = new Set<number>();
  const all = members(source);
  for (const member of all) {
    const number = numbers[`${member.construct}.${member.name}` as ThingNumber];
    if (!number) continue;
    const read = NUMBER.exec(member.value)?.[1];
    if (read === undefined) unread.add(member.row);
    values[number.name] = read === undefined ? before[number.name] : Number(read);
  }
  const parts = all.filter((member) => member.construct === "Thing").map((member) => member.value);
  // A part that is not in the Thing is not there to see; with no microscope
  // nothing is.
  if (!parts.includes("Neurons()")) values.neurons = 0;
  if (!parts.includes("Sparks()")) values.sparks = 0;
  if (!parts.includes("Microscope()")) values.exposure = 0;
  for (const member of all) {
    if (member.construct === "Thing" && !numbers[`Thing.${member.name}` as ThingNumber] && !/^(Neurons|Sparks|Microscope)\(\)$/.test(member.value)) unread.add(member.row);
  }
  return { values, unread };
}

/** The source as a whole program, to run: it says what is in it. */
export function thingProgram(source: string) {
  const all = members(source);
  const says = all.filter((member) => member.construct === "Thing").flatMap((member) => {
    const part = /^([A-Z]\w*)\(\)$/.exec(member.value)?.[1];
    if (!part) return [member.name];
    return all.filter((inner) => inner.construct === part).map((inner) => `${member.name}.${inner.name}`);
  });
  return `${source.trim()}

@main {
    let thing: Thing()
${says.map((path) => `    print(message: "${path} \\(thing.${path})")`).join("\n")}
}`;
}

/** The numbers in the source that can be dragged, and where each is written. */
export function thingNumbers(source: string) {
  return members(source).flatMap((member) => {
    const name = `${member.construct}.${member.name}` as ThingNumber;
    if (!numbers[name] || !/^-?\d+(?:\.\d+)?$/.test(member.value)) return [];
    return [{
      name, row: member.row, column: member.column, start: member.start, length: member.value.length,
      part: Math.max(0, Math.min(1, (Number(member.value) - numbers[name].from) / (numbers[name].to - numbers[name].from))),
    }];
  });
}

/** A number as dragging writes it: no more decimals than it needs, and at
    least the one that says it is a Float. */
export function dragged(name: ThingNumber, part: number) {
  const { from, to, step, decimals } = numbers[name];
  const text = (Math.round((from + Math.max(0, Math.min(1, part)) * (to - from)) / step) * step || 0).toFixed(decimals);
  return decimals ? text.replace(/(\.\d+?)0+$/, "$1") : text;
}

export type ThingToken = { text: string; role?: string; declaration?: boolean; depth?: number };

const TOKEN = /(\/\/.*)|\b(let|state|derived|binding|return)\b|(\d+(?:\.\d+)?)|([A-Za-z_]\w*)|([{}():<>,.\-+*/=]+)|(\s+|.)/g;

/** One line, in the colours the rest of the page's code has. */
export function thingTokens(line: string): ThingToken[] {
  let declares = false;
  return [...line.matchAll(TOKEN)].map(([text, comment, keyword, number, name, punctuation]) => {
    if (comment) return { text, role: "comment" };
    if (keyword) {
      declares = keyword !== "return";
      return { text, role: "keyword" };
    }
    if (number) return { text, role: "number" };
    if (name) {
      const declaration = declares || /^\s*[A-Z]\w*\s*\{/.test(line);
      const depth = declares ? 1 : 0;
      declares = false;
      return { text, role: depth ? "property" : /^[A-Z]/.test(name) ? "type" : "plain", declaration, depth };
    }
    return punctuation ? { text, role: "punctuation" } : { text };
  });
}

/** The number at a place in the source, moved one step up or down. */
export function nudge(source: string, caret: number, up: boolean, large: boolean) {
  for (const match of source.matchAll(/\d+(?:\.\d+)?/g)) {
    const start = match.index;
    const end = start + match[0].length;
    if (caret < start || caret > end) continue;
    const decimals = match[0].split(".")[1]?.length ?? 0;
    const value = Number(match[0]);
    const step = (Math.abs(value) >= 1000 ? 100 : decimals ? 0.1 : 1) * (large ? 10 : 1);
    const text = (Math.max(0, value + (up ? step : -step)) || 0).toFixed(Math.max(decimals, step < 1 ? 1 : 0));
    return { start, end, text };
  }
}
