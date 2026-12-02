// The whirlpool's GPU code for WebGPU. The truth is BlackHole.range next
// to this file: this is a line-by-line translation of its @gpu and @vertex
// functions, by hand for now (the compiler writes Metal,
// generated/BlackHole.metal, but no WGSL yet). Same names, same order,
// same arithmetic; change the Range first, then this.
// The one addition: textureSampleBias of the glyph atlas in glyphFragment,
// which Range's GPU code cannot express yet.

struct Glyph { column: f32, row: f32, red: f32, green: f32, blue: f32, side: f32 };
struct Arm { first: i32, length: i32, angle: f32 };
struct Step { angle: f32, radius: f32 };
struct Space {
    head: i32, fraction: f32, slots: i32,
    viewportWidth: f32, viewportHeight: f32, centreX: f32, centreY: f32,
    radius: f32, pitch: f32, glyph: f32, knee: f32, spin: f32,
    tiltCosine: f32, tiltSine: f32, turnCosine: f32, turnSine: f32, perspective: f32,
    fade: f32, farStart: f32, farLength: f32, sounding: f32, quiet: f32,
    cellWidth: f32, cellHeight: f32, gridColumns: f32, gridRows: f32,
    depth: f32, sway: f32, haze: f32,
};
struct Corner {
    @builtin(position) place: vec4f,
    @location(0) atlas: vec2f,
    @location(1) @interpolate(flat) tint: vec4f,
};

@group(0) @binding(0) var<storage, read> glyphs: array<Glyph>;
@group(0) @binding(1) var<storage, read> arms: array<Arm>;
@group(0) @binding(2) var<uniform> spaces: Space;
@group(0) @binding(3) var<storage, read> steps: array<Step>;
@group(0) @binding(4) var atlasTexture: texture_2d<f32>;
@group(0) @binding(5) var atlasSampler: sampler;

fn depthAt(angle: f32, space: Space) -> f32 {
    return cos(angle * space.sway);
}

fn liftAt(angle: f32, space: Space) -> f32 {
    return 1.0 / (1.0 + space.depth * depthAt(angle, space));
}

fn sizeAt(angle: f32, radius: f32, space: Space) -> f32 {
    return space.glyph * radius / (radius + space.knee) * liftAt(angle, space);
}

fn pathPoint(angle: f32, radius: f32, start: f32, space: Space) -> vec2f {
    let turn = start + space.spin * angle;
    let r = radius * liftAt(angle, space);
    return vec2f(r * cos(turn), r * sin(turn));
}

fn project(point: vec2f, space: Space) -> vec3f {
    let x = point.x * space.turnCosine - point.y * space.turnSine;
    let y = point.x * space.turnSine + point.y * space.turnCosine;
    let scale = space.perspective / (space.perspective + y * space.tiltSine);
    return vec3f(space.centreX + x * scale * space.radius, space.centreY + y * space.tiltCosine * scale * space.radius, scale);
}

@vertex
fn glyphVertex(@builtin(vertex_index) corner: u32, @builtin(instance_index) instance: u32) -> Corner {
    let space = spaces;
    let arm = arms[instance / 2048u];
    let slot = i32(instance % 2048u);
    let last = slot + 1 >= space.slots;
    let current = steps[min(slot, space.slots - 1)];
    let following = steps[min(slot + 1, space.slots - 1)];
    let angle = current.angle + (following.angle - current.angle) * space.fraction;
    let radius = current.radius + (following.radius - current.radius) * space.fraction;
    let j = space.head - slot;
    let remainder = j % arm.length;
    let index = select(remainder, remainder + arm.length, remainder < 0);
    let glyph = glyphs[arm.first + index];
    let size = sizeAt(angle, radius, space);
    let height = size / space.radius;
    let here = pathPoint(angle, radius, arm.angle, space);
    let ahead = pathPoint(angle + 0.001, radius * (1.0 - space.pitch * 0.001), arm.angle, space);
    let toward = vec2f(ahead.x - here.x, ahead.y - here.y);
    let distance = max(length(toward), 0.000001);
    let reading = vec2f(0.0 - toward.x / distance, 0.0 - toward.y / distance);
    let across = vec2f(0.0 - reading.y, reading.x);
    let screen = project(here, space);
    let alongScreen = project(vec2f(here.x + reading.x * 0.001, here.y + reading.y * 0.001), space);
    let acrossScreen = project(vec2f(here.x + across.x * 0.001, here.y + across.y * 0.001), space);
    let perAtlas = height * 1.3 / space.cellHeight / 0.001;
    let axis = vec2f((alongScreen.x - screen.x) * perAtlas, (alongScreen.y - screen.y) * perAtlas);
    let upward = vec2f((acrossScreen.x - screen.x) * perAtlas, (acrossScreen.y - screen.y) * perAtlas);
    let turned = select(1.0, -1.0, axis.x * upward.y - axis.y * upward.x < 0.0);
    let up = upward * turned;
    let unit = vec2f(f32(corner % 2u), f32(corner / 2u));
    let local = vec2f((unit.x - 0.12) * space.cellWidth, (unit.y - 0.72) * space.cellHeight);
    let point = vec2f(screen.x + axis.x * local.x + up.x * local.y, screen.y + axis.y * local.x + up.y * local.y);
    let clip = vec2f(point.x / space.viewportWidth * 2.0 - 1.0, 1.0 - point.y / space.viewportHeight * 2.0);
    let seen = size * screen.z;
    let shown = select(1.0, 0.0, last || seen < 0.3 || glyph.column < 0.0);
    let away = length(vec2f(screen.x - space.centreX, screen.y - space.centreY));
    let far = saturate(1.0 - (away - space.farStart) / space.farLength);
    let sounding = select(1.0, space.quiet, glyph.side >= 0.0 && glyph.side != space.sounding && space.sounding >= 0.0);
    let haze = 1.0 - space.haze * (0.5 + 0.5 * depthAt(angle, space));
    let fade = far * saturate(seen / space.fade) * sounding * haze;
    var result: Corner;
    result.place = vec4f(clip.x * shown, clip.y * shown, 0.0, 1.0);
    result.atlas = vec2f((glyph.column + unit.x) / space.gridColumns, (glyph.row + unit.y) / space.gridRows);
    result.tint = vec4f(glyph.red * fade, glyph.green * fade, glyph.blue * fade, fade);
    return result;
}

fn glyphPixel(corner: Corner, coverage: f32) -> vec4f {
    return corner.tint * coverage;
}

// Added by hand: the glyph's shape, read from the atlas, half a mip level
// sharper than the default so small glyphs stay crisp.
@fragment
fn glyphFragment(corner: Corner) -> @location(0) vec4f {
    return glyphPixel(corner, textureSampleBias(atlasTexture, atlasSampler, corner.atlas, -0.5).a);
}
