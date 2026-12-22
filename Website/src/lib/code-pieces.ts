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
  // Compiles and runs today: Color(...).size() prints 4.
  counted: {
    compiled: true,
    source: `// A macro named counted, for constructs.
macro counted: Construct {
    // Ask the construct what it holds.
    let count: #Construct.members.count

    // Add a function to it in the graph.
    #graph {
        extension #Construct.name {
            function size { return #count }
        }
    }
}

@counted
construct Color {
    let red: Float<bits: 32>
    let green: Float<bits: 32>
    let blue: Float<bits: 32>
    let alpha: Float<bits: 32>(value: 1.0)
}

// Every Color now answers size() with 4.`,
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
    let alpha: Float<bits: 32>(value: 1.0)
}`,
  },
  // Excerpts from Language/Core/Math.range and Language/Types/Interval.range.
  holeMath: {
    compiled: true,
    source: `construct Math {
    function add<T: @integer | @float> {
        let a: T
        let b: T
        return a + b
    }
    @metal(name: "clamp")
    function clamp<T: @integer | @float> {
        let value: T
        let low: T
        let high: T
        low > high -> diagnostic(message: "clamp: low is above high")
        value < low -> return low
        value > high -> return high
        return value
    }
    @metal(name: "abs")
    function absolute<T: @integer | @float> {
        let of: T
        of < -of -> return -of
        return of
    }
    @metal(name: "min")
    function smaller<T: @integer | @float> {
        let a: T
        let b: T
        b < a -> return b
        return a
    }
    @metal(name: "max")
    function larger<T: @integer | @float> {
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
    let value: Int
    let low: Int
    let high: Int
    low > high -> diagnostic(message: "clamp: low is above high")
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
  // Proposed constraint spelling for the introduction. --roles can color
  // this example, but the compiler currently requires @integer | @float.
  clampToday: {
    compiled: true,
    source: `function clamp<T: Int | Float> {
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
