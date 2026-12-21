// Import the same source strings as the essay, including comments, blank
// lines and proposed syntax. No Svelte build or browser is needed.
import { codePieces } from "../../../Website/src/lib/code-pieces";
import nodes from "../../../Website/src/lib/generated/view-graph.json";
import { declarationTree } from "./declaration-tree";

const out = process.argv[2];
const strips = [
  [codePieces.holeMath, codePieces.holeInterval, codePieces.directionToday, codePieces.colorToday],
  [codePieces.holeMl],
  [codePieces.holeView],
].map(group => group.map(piece => piece.source).join("\n\n"));
// Keep the arm boundaries in source lines so the whirlpool can share
// Processor's compiler roles without lexing flattened text a second time.
await Bun.write(`${out}/Strips.txt`, strips.map(strip => strip.split("\n").length).join("\n"));
const pieces = {
  Direction: codePieces.directionToday,
  Color: codePieces.colorToday,
  Clamp: codePieces.clampToday,
  Notes: codePieces.notes,
  Phrase: codePieces.phrase,
  Codable: codePieces.codable,
  RoundTrip: codePieces.roundTrip,
  Thing: codePieces.thing,
  Processor: { source: strips.join("\n\n") },
};
for (const [name, piece] of Object.entries(pieces)) {
  await Bun.write(`${out}/${name}.range`, piece.source);
}

await Bun.write(`${out}/Graph.txt`, declarationTree(nodes));
