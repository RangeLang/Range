// The Range source of every code piece on the intro page, in one place.
//
// What the app shows too stands once, in Examples/RangeApp/Samples: the text
// in a `.range` file, and beside it in `.roles` what Range says of each word
// (Range/Compiler/Tools/make-roles writes it). The page shows those files.
// The pieces that only the page has are written here, and
// scripts/generate-code-roles.ts asks the compiler what their names are.
//
// `wrap` is for a piece that only parses inside an enclosing declaration:
// the generator compiles it wrapped and shifts the positions back.

import direction from "../../../Examples/RangeApp/Samples/Direction.range?raw";
import directionRoles from "../../../Examples/RangeApp/Samples/Direction.roles?raw";
import color from "../../../Examples/RangeApp/Samples/Color.range?raw";
import colorRoles from "../../../Examples/RangeApp/Samples/Color.roles?raw";
import clamp from "../../../Examples/RangeApp/Samples/Clamp.range?raw";
import clampRoles from "../../../Examples/RangeApp/Samples/Clamp.roles?raw";
import caseIterable from "../../../Examples/RangeApp/Samples/CaseIterable.range?raw";
import caseIterableRoles from "../../../Examples/RangeApp/Samples/CaseIterable.roles?raw";
import holeMath from "../../../Examples/RangeApp/Samples/HoleMath.range?raw";
import holeMathRoles from "../../../Examples/RangeApp/Samples/HoleMath.roles?raw";
import holeInterval from "../../../Examples/RangeApp/Samples/HoleInterval.range?raw";
import holeIntervalRoles from "../../../Examples/RangeApp/Samples/HoleInterval.roles?raw";
import holeView from "../../../Examples/RangeApp/Samples/HoleView.range?raw";
import holeViewRoles from "../../../Examples/RangeApp/Samples/HoleView.roles?raw";
import holeMl from "../../../Examples/RangeApp/Samples/HoleMl.range?raw";
import holeMlRoles from "../../../Examples/RangeApp/Samples/HoleMl.roles?raw";
import mandelbrot from "../../../Examples/RangeApp/Samples/Mandelbrot.range?raw";
import mandelbrotRoles from "../../../Examples/RangeApp/Samples/Mandelbrot.roles?raw";

export type CodePieceSource = {
  source: string;
  // What Range says of each word, for a sample of the app's.
  roles?: string;
  wrap?: { before: string; after: string; indent: number };
};

const sample = (source: string, roles: string) => ({ source: source.trimEnd(), roles });

export const codePieces = {
  directionToday: sample(direction, directionRoles),
  colorToday: sample(color, colorRoles),
  clampToday: sample(clamp, clampRoles),
  caseIterable: sample(caseIterable, caseIterableRoles),
  holeMath: sample(holeMath, holeMathRoles),
  holeInterval: sample(holeInterval, holeIntervalRoles),
  holeView: sample(holeView, holeViewRoles),
  holeMl: sample(holeMl, holeMlRoles),
  mandelbrot: sample(mandelbrot, mandelbrotRoles),
  named: {
    source: `macro named: Construct {
    #graph { extension #Construct.name { let name: String } }
}

@named construct Track {}
@named construct Instrument {}

function label {
    let item: @named
    return item.name
}`,
  },
  nextPitch: {
    source: `function next {
    let pitch: Int
    return pitch + 1
}`,
  },
  // At the collapse.
  thing: {
    source: `Thing {
    ...
}`,
  },
} satisfies Record<string, CodePieceSource>;

export type CodePieceName = keyof typeof codePieces;
