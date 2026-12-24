// The Range source of every code piece on the intro page, in one place.
// The page renders these, and scripts/generate-code-roles.ts feeds them to
// the compiler (`compiler --tokens`) to learn what each name is, so the
// highlighting and the text can never drift apart.
//
// `wrap` is for a piece that only parses inside an enclosing declaration
// (today's clamp lives in `Math { … }`): the generator compiles it wrapped
// and shifts the positions back.

import terminal from "./try/Mandelbrot.range?raw";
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
  named: {
    compiled: true,
    source: `macro named: Construct {
    #graph { let name: String }
}

@named construct Track {}
@named construct Instrument {}

function label {
    let item: @named
    return item.name
}`,
  },
  mandelbrot: {
    compiled: true,
    source: terminal.trimEnd(),
  },
  nextPitch: {
    compiled: true,
    source: `function next {
    let pitch: Int
    return pitch + 1
}`,
  },
  // Compiles and runs today: prints the four cases, one to a line.
  caseIterable: {
    compiled: true,
    source: `// Reads an enum's cases and gives it a list of them.
macro caseIterable: Enum {
    #graph {
        extension #Enum.name { derived cases: #Enum.cases }
    }
}

@caseIterable
enum Direction {
    case north
    case east
    case south
    case west
}

// Prints north, east, south and west.
@main {
    Direction.cases.each { way in
        print("\\(way)")
    }
}`,
  },
  // The animated declarations show the same source.
  directionToday: {
    compiled: true,
    source: `enum Direction {
    case north
    case east
    case south
    case west
}`,
  },
  colorToday: {
    compiled: true,
    source: `construct Color {
    let red: Float<bits: 32>
    let green: Float<bits: 32>
    let blue: Float<bits: 32>
    let alpha: Float<bits: 32>(1.0)
}`,
  },
  // Excerpts from Core/Math.range and Language/Types/Interval.range.
  holeMath: {
    compiled: true,
    source: `construct Math {
    function add<T: @integer | @float> {
        let _ a: T
        let _ b: T
        return a + b
    }
    @metal(name: "clamp")
    function clamp<T: @integer | @float> {
        let _ value: T
        let low: T
        let high: T
        low > high -> diagnostic("clamp: low is above high")
        value < low -> return low
        value > high -> return high
        return value
    }
    @metal(name: "abs")
    function absolute<T: @integer | @float> {
        let _ of: T
        of < -of -> return -of
        return of
    }
    @metal(name: "min")
    function smaller<T: @integer | @float> {
        let _ a: T
        let _ b: T
        b < a -> return b
        return a
    }
    @metal(name: "max")
    function larger<T: @integer | @float> {
        let _ a: T
        let _ b: T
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
construct Interval {
    let lower: Int
    let upper: Int

    @iteration
    function element {
        let at: Int
        lower + at < upper -> return lower + at
        return Int?.absent
    }
}`,
  },
  clampOld: {
    compiled: true,
    source: `function clamp {
    let _ value: Int
    let low: Int
    let high: Int
    low > high -> diagnostic("clamp: low is above high")
    value < low -> return low
    value > high -> return high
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
  // The introduction calls it. Range's own, in Core/Math.range, asks for
  // @integer | @float, which takes every size of them.
  clampToday: {
    compiled: true,
    source: `function clamp<T: Int | Float> {
    let _ value: T
    let low: T
    let high: T
    low > high -> diagnostic("clamp: low is above high")
    value < low -> return low
    value > high -> return high
    return value
}`,
  },
} satisfies Record<string, CodePieceSource>;

export type CodePieceName = keyof typeof codePieces;
