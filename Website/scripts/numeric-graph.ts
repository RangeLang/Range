// The Introduction shows just the generic Math functions shared by
// integers and floats. Extract that slice at build time, never in a browser.
import { readFileSync, writeFileSync } from "node:fs";
import { resolve } from "node:path";

export function readNumericGraph(root = resolve(import.meta.dir, "../../Range")) {
  const read = (file: string) => readFileSync(resolve(root, file + ".range"), "utf8")
    .replace(/\/\/[^\n]*/g, "");
  const math = read("Core/Math");
  const declarations = [...math.matchAll(/function\s+(\w+)<T:\s*@integer\s*\|\s*@float>\s*\{([^{}]*)\}/g)];
  const types = ["Int", "Byte", "Float"].map(name => {
    const source = read("Language/Types/" + name);
    const attachment = source.split("construct " + name + "<")[0].match(/@(integer|float)\b/);
    if (!attachment || !source.includes("construct " + name + "<")) throw Error("Check attachments for " + name);
    return { name, macro: attachment[0] };
  });
  const macros = [...new Set(types.map(t => t.macro))].map(name => {
    const file = name[1].toUpperCase() + name.slice(2);
    const source = read("Language/Macros/" + file);
    const graph = source.split("@builtin #graph {")[1]?.split(/\n  \}/)[0];
    if (!graph || !source.includes("macro " + name.slice(1) + ": Construct")) throw Error("Check " + name);
    return [...new Set([...graph.matchAll(/function\s+([^\s]+)\s*\{/g)].map(m => m[1]))];
  });
  const shared = macros[0].filter(op => macros.every(ops => ops.includes(op)));
  const uses = declarations.flatMap(([, name, body]) => {
    // Count uses, including unary minus, but never read a return arrow as two operators.
    const symbols = body.replace(/"[^"]*"|->/g, " ").match(/<=|>=|[+*/%<>-]/g) ?? [];
    return shared.flatMap(op => {
      const count = symbols.filter(s => s === op).length;
      return count ? [{ op, name: "Math." + name, count }] : [];
    });
  });
  if (!uses.length) throw Error("No shared Math operators found");
  return { types, operators: shared.filter(op => uses.some(use => use.op === op)), uses };
}

if (import.meta.main) {
  writeFileSync(resolve(import.meta.dir, "../src/lib/generated/numeric-graph.json"),
    JSON.stringify(readNumericGraph(), null, 2) + "\n");
}
