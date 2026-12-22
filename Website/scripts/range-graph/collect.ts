// bun scripts/range-graph/collect.ts <fresh build directory containing compiler>
// Collect declarations without program entry blocks. The compiler and the
// libraries shipped by package-range define distinct types named Extent,
// so resolve them separately and share the language by source location.
import { spawnSync } from "node:child_process";
import { statSync, writeFileSync, unlinkSync } from "node:fs";
import { resolve } from "node:path";

const root = resolve(import.meta.dir, "../../../Range");
const out = resolve(process.argv[2]);
const language = ["Functions", "Grammar", "Macros", "Types"].map((s) => "Language/" + s);
const targets: Record<string, string[]> = {
  compiler: ["Compiler", "Files", "Highlighting/Roles.range"],
  library: ["Core", "Gpu", "View", "Server"],
};
const results: string[] = [];
for (const [name, inputs] of Object.entries(targets)) {
  const args = [...language, ...inputs];
  const run = (...flags: string[]) =>
    spawnSync(resolve(out, "compiler"), [...flags, ...args], {
      cwd: root,
      encoding: "utf8",
      maxBuffer: 128 * 1024 * 1024,
    });
  const obj = resolve(out, name + ".o");
  const build = run("--quiet", "--object", "-o", obj);
  if (build.status !== 0 || !statSync(obj).size) {
    console.error(name, build.error ?? build.stderr.slice(0, 380));
    process.exit(1);
  }
  unlinkSync(obj);
  for (const mode of ["outline", "means"]) {
    const report = run("--" + mode);
    if (report.status !== 0 || !report.stdout)
      throw Error(name + ": " + (report.error ?? report.stderr.slice(0, 400)));
    writeFileSync(resolve(out, name + "." + mode), report.stdout.replaceAll(root + "/", ""));
  }
  results.push(name);
  console.log("Compiled", name);
}
writeFileSync(resolve(out, "targets.json"), JSON.stringify(results));
