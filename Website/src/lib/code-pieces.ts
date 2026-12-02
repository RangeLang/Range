// The Range source of every code piece on the intro page, in one place.
// The page renders these, and scripts/generate-code-roles.ts feeds them to
// the compiler (`compiler --tokens`) to learn what each name is, so the
// highlighting and the text can never drift apart.
//
// `wrap` is for a piece that only parses inside an enclosing declaration
// (today's clamp lives in `Math { … }`): the generator compiles it wrapped
// and shifts the positions back.

import { holeViewSource } from "./black-hole-view-source";
import { holeMlNewSource } from "./black-hole-ml-new";

export type CodePieceSource = {
  source: string;
  // Fed to the compiler (`--roles`); what it misses for older or newer
  // spellings is corrected in code-roles.manual.json.
  compiled: boolean;
  wrap?: { before: string; after: string; indent: number };
};

export const codePieces = {
  // Before the collapse: the earlier spellings.
  directionOld: {
    compiled: true,
    source: `enum Direction {
    case north
    case east
    case south
    case west
}`,
  },
  colorOld: {
    compiled: true,
    source: `construct Color {
    let red: Float<bits: 32>
    let green: Float<bits: 32>
    let blue: Float<bits: 32>
    let alpha: Float<bits: 32>(value: 1.0)
}`,
  },
  // The black hole at the end: real Range in today's spelling, from
  // Language/Functions/Math.range and Language/Types/Interval.range (comments
  // left out), joined into one long line by the component.
  holeMath: {
    compiled: true,
    source: `Math {
    add<T: @integer | @float> {
        let a: T
        let b: T
        return a + b
    }
    clamp<T: @integer | @float> {
        let value: T
        let low: T
        let high: T
        low > high -> diagnostic(message: "clamp: low is above high")
        value < low -> return low
        value > high -> return high
        return value
    }
    absolute<T: @integer | @float> {
        let of: T
        of < -of -> return -of
        return of
    }
    smaller<T: @integer | @float> {
        let a: T
        let b: T
        b < a -> return b
        return a
    }
    larger<T: @integer | @float> {
        let a: T
        let b: T
        b > a -> return b
        return a
    }
}`,
  },
  // The black hole's other two strips: real View code, and a new ML
  // sketch written for the website (see the two files they come from).
  holeView: {
    compiled: true,
    source: holeViewSource,
  },
  holeMl: {
    compiled: true,
    source: holeMlNewSource,
  },
  holeInterval: {
    compiled: true,
    source: `@interval
Interval {
    let lower: Int
    let upper: Int

    @iteration
    element {
        let at: Int
        lower + at < upper -> return lower + at
        return .absent
    }
}`,
  },
  clampOld: {
    compiled: true,
    source: `function clamp(value: Int, low: Int, high: Int): Int {
    if low > high { diagnostic(message: "clamp: low is above high") }
    if value < low { return low }
    if value > high { return high }
    return value
}`,
  },
  // At the collapse.
  thing: {
    compiled: true,
    source: `Thing {
    ...
}`,
  },
  // After the collapse: today's spellings.
  directionToday: {
    compiled: true,
    source: `Direction {
    north
    east
    south
    west
}`,
  },
  colorToday: {
    compiled: true,
    source: `Color {
    let red: Float<bits: 32>
    let green: Float<bits: 32>
    let blue: Float<bits: 32>
    let alpha: Float<bits: 32>(value: 1.0)
}`,
  },
  clampToday: {
    compiled: true,
    wrap: { before: "Math {", after: "}", indent: 4 },
    source: `clamp<T: @integer | @float> {
    let value: T
    let low: T
    let high: T
    low > high -> diagnostic(message: "clamp: low is above high")
    value < low -> return low
    value > high -> return high
    return value
}`,
  },
} satisfies Record<string, CodePieceSource>;

export type CodePieceName = keyof typeof codePieces;
