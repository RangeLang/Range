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
  phrase: {
    compiled: true,
    source: `@codable
construct Phrase {
    let first: Int
    let second: Int
    let third: Int
}`,
  },
  nextPitch: {
    compiled: true,
    source: `function next {
    let pitch: Int
    return pitch + 1
}`,
  },
  notes: {
    compiled: true,
    source: `// This macro attaches to a construct.
macro notes: Construct {
    // The caller supplies the count.
    let count: Int

    // #target is the declaration below.
    let fields: #target.members

    // Reject a phrase of the wrong length.
    fields.count != count ->
        diagnostic(message: "Expected \\(count) notes")

    // Read each name at compile time.
    for field in fields {
        print(message: field.name)
    }

    // Give the program a function to call.
    // #count becomes the number 3.
    #graph {
        function noteCount { return #count }
    }
}

@notes(count: 3)
construct Phrase {
    let first: Int
    let second: Int
    let third: Int
}`,
  },
  codable: {
    compiled: true,
    // Feed the proposal to --roles for highlighting, not native execution.
    source: `// Like @notes, this macro reads a construct.
macro codable: Construct {
    // Keep the values the phrase stores.
    // Skip bindings and computed values.
    let fields: #target.members.filter { member in
        member = Let | member = State
    }

    // Give Phrase two functions.
    #graph {
        extension #target.name {
            function encoded {
                state pairs: Array<Field>()

                // Write one pair per note.
                // For example: second → 66.
                #fields.map { field in
                    pairs.append(value: Field(
                        key: #field.name,
                        value: #field))
                }
                return pairs
            }

            function decoded {
                let pairs: Array<Field>

                // Look up each pitch by name.
                // Use it to build a new Phrase.
                return #target.name(
                    #fields.map { field in
                        #field.name: lookup(
                            fields: pairs,
                            key: #field.name)
                    }
                )
            }
        }
    }
}`,
  },
  roundTrip: {
    compiled: true,
    source: `@main {
    let tune: Phrase(
        first: 62, second: 66, third: 69)
    let pairs: tune.encoded()
    let copy: tune.decoded(pairs: pairs)
    print(message: "\\(copy.second)")
}`,
  },
  // Before the collapse: Direction and the stored members of Color.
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
  // Language/Core/Math.range and Language/Types/Interval.range (comments
  // left out), joined into one long line by the component.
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
  // After the collapse: today's spellings.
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
