// Thing.range on the page. The compiler writes its GPU functions in Metal
// (generated/Thing.metal: the program prints metalSource()); this turns that
// text into WebGL's GLSL, word by word. Change Thing.range, print it again,
// and the page follows.
//
// Written here by hand is only what Range or WebGL cannot say yet: each
// stage's entry (WebGL has no buffers to read beads, blobs and sparks from,
// so they come in as attributes), and in the camera's the one reading of a
// texture, the light added up at the pixel.
import metal from "./generated/Thing.metal?raw";

const body = metal
  .replace(/^#include.*$|^using namespace.*$/gm, "")
  .replace(/^(?:vertex|fragment) [\s\S]*?^}$/gm, "") // the entries
  .replace(/ \[\[\w+\]\]/g, "")
  .replace(/\bfloat([234])\b/g, "vec$1")
  .replace(/\batan2\b/g, "atan")
  .replace(/\bsaturate\(/g, "saturated(")
  .replace(/return (\w+)\{(.*)\};/g, "return $1($2);");

/** A stage's result, member by member, as what passes between the stages. */
function carried(type: string) {
  const members = new RegExp(`struct ${type} \\{ (.*) \\};`).exec(metal)![1]!;
  return [...members.matchAll(/(\w+) (\w+)(?: \[\[(\w+)\]\])?;/g)].map(([, kind, name, role]) => ({
    name: name!, flat: role === "flat" ? "flat " : "", kind: kind!.replace(/^float([234])$/, "vec$1"), place: role === "position",
  }));
}

const head = `#version 300 es
precision highp float;
precision highp int;
float saturated(float value) { return clamp(value, 0.0, 1.0); }
`;

/** Two stages with a Range construct passed between them. `pixel` is given
    that construct, put together again, and gives the colour. */
function stages(type: string, inputs: string, corner: string, pixel: (carried: string) => string, read = "") {
  const members = carried(type);
  const passed = members.filter((member) => !member.place);
  return {
    vertex: `${head}${body}
uniform Scene u_scene;
${inputs}
${passed.map((member) => `${member.flat}out ${member.kind} v_${member.name};`).join("\n")}
void main() {
  ${type} result = ${corner};
  gl_Position = result.${members.find((member) => member.place)!.name};
  ${passed.map((member) => `v_${member.name} = result.${member.name};`).join("\n  ")}
}`,
    fragment: `${head}${body}
${passed.map((member) => `${member.flat}in ${member.kind} v_${member.name};`).join("\n")}
out vec4 color;
uniform Scene u_scene;
${read}
void main() {
  color = ${pixel(`${type}(${members.map((member) => (member.place ? "gl_FragCoord" : `v_${member.name}`)).join(", ")})`)};
}`,
  };
}

// Eight numbers, as two attributes of four.
const eight = (name: string, at: number) => `layout(location = ${at}) in vec4 ${name}A;\nlayout(location = ${at + 1}) in vec4 ${name}B;`;
const pair = (name: string) => `${name}A.x, ${name}A.y, ${name}A.z, ${name}A.w, ${name}B.x, ${name}B.y, ${name}B.z, ${name}B.w`;
const beads = ["before", "from", "to", "after"];

export const threadStages = stages(
  "Thread",
  beads.map((name, index) => eight(name, index * 2)).join("\n"),
  `threadCorner(gl_VertexID, ${beads.map((name) => `Bead(${pair(name)})`).join(", ")}, u_scene)`,
  (thread) => `threadPixel(${thread}, u_scene)`,
);
export const dotStages = stages("Dot", eight("blob", 0), `dotCorner(gl_VertexID, Blob(${pair("blob")}), u_scene)`, (dot) => `dotPixel(${dot}, u_scene)`);
export const flashStages = stages(
  "Flash",
  eight("spark", 0),
  `flashCorner(gl_VertexID, float(gl_InstanceID), Spark(${pair("spark")}), u_scene)`,
  (flash) => `flashPixel(${flash}, u_scene)`,
);
// The camera. By hand: the light that the object's stages added up at this
// pixel is read from the texture they drew into.
export const cameraStages = stages(
  "Layer",
  "",
  "layerCorner(gl_VertexID, u_scene)",
  (layer) => `cameraPixel(${layer}, light.r, light.g)`,
  "uniform sampler2D u_light;\n#define light texelFetch(u_light, ivec2(gl_FragCoord.xy - u_corner), 0)\nuniform vec2 u_corner;",
);

/** The scene's members, in Thing.range's words. */
export const sceneMembers = carried("Scene").map((member) => member.name);
