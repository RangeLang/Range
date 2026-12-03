// The sun at the end of the intro, as Range source: what it starts as, what
// its numbers say, and the colours of its tokens. It is a program the compiler
// accepts; here only its members' numbers are read, as they are typed.

export const sunSource = `Sun {
    let heat: 5800.0
    let radius: 1.0
    let spin: 0.3
    let boil: 1.0
    let spots: 0.2
    let flare: 1.0
}`;

export const sunMembers = ["heat", "radius", "spin", "boil", "spots", "flare"] as const;
export type SunMember = (typeof sunMembers)[number];
export type SunValues = Record<SunMember, number>;

const MEMBER = /^\s*(?:let|state)\s+([A-Za-z_]\w*)\s*(?::\s*(.*?)\s*)?$/;
const NUMBER = /^(?:Float(?:<bits:\s*\d+>)?\(\s*(?:value:\s*)?)?(-?\d+(?:\.\d+)?)\)?$/;
const withoutComment = (line: string) => line.replace(/\/\/.*$/, "");

/** What the source says. A member that is not in it is 0: it is not in the
    sun either. One whose number cannot be read (yet) keeps the value it had,
    and its line is named in `unread`. */
export function readSun(source: string, before: SunValues): { values: SunValues; unread: Set<number> } {
  const values = Object.fromEntries(sunMembers.map((name) => [name, 0])) as SunValues;
  const unread = new Set<number>();
  source.split("\n").forEach((line, index) => {
    const [, name, value] = MEMBER.exec(withoutComment(line)) ?? [];
    if (!name || !(sunMembers as readonly string[]).includes(name)) return;
    const number = NUMBER.exec(value ?? "")?.[1];
    if (number === undefined) unread.add(index);
    values[name as SunMember] = number === undefined ? before[name as SunMember] : Number(number);
  });
  return { values, unread };
}

export type SunToken = { text: string; role?: string; declaration?: boolean; depth?: number };

const TOKEN = /(\/\/.*)|\b(let|state|derived|binding|return)\b|(\d+(?:\.\d+)?)|([A-Za-z_]\w*)|([{}():<>,.\-+*/=]+)|(\s+|.)/g;

/** One line, in the colours the rest of the page's code has. */
export function sunTokens(line: string): SunToken[] {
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
  for (const match of source.matchAll(/-?\d+(?:\.\d+)?/g)) {
    const start = match.index;
    const end = start + match[0].length;
    if (caret < start || caret > end) continue;
    const decimals = match[0].split(".")[1]?.length ?? 0;
    const value = Number(match[0]);
    const step = (Math.abs(value) >= 1000 ? 100 : decimals ? 0.1 : 1) * (large ? 10 : 1);
    const text = Math.max(0, value + (up ? step : -step)).toFixed(Math.max(decimals, step < 1 ? 1 : 0));
    return { start, end, text };
  }
}
