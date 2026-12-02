// A droplet of clear glass lying on the page, which magnifies what is under it.
// Its middle magnifies evenly; toward its rim the glass bends the image back
// until it meets the page around it. Its form is only layers of soft light
// and dark: shadows on the page, light inside its top, dark inside its foot.
//
// It can be pulled: it stays one round droplet, and the space it is in is
// stretched smoothly around where it is held. The outline, the light and the
// shadows are read in that stretched space, so nothing creases.
// Lengths are in radii of the resting droplet, from where it rests.

struct Droplet {
    centre: vec2f, // where it rests, in canvas pixels
    radius: f32,   // of the resting droplet, in canvas pixels
    zoom: f32,     // how much its middle magnifies
    pull: vec2f,   // how far it is pulled
    grip: vec2f,   // where it is held
    pageCentre: vec2f, // the square of the page the texture holds
    pageHalf: f32,
};

@group(0) @binding(0) var<uniform> droplet: Droplet;
@group(0) @binding(1) var page: texture_2d<f32>;
@group(0) @binding(2) var pageSampler: sampler;

const BEVEL = 0.3; // how far in from the rim it curves
const TAPS = 12;

@vertex
fn dropletVertex(@builtin(vertex_index) corner: u32) -> @builtin(position) vec4f {
    return vec4f(f32(corner % 2u) * 4.0 - 1.0, f32(corner / 2u) * 4.0 - 1.0, 0.0, 1.0);
}

// How much of the pull reaches a place of the resting droplet.
fn given(rest: vec2f) -> f32 {
    let away = rest - droplet.grip;
    return exp(-dot(away, away));
}

// Where a place on the page would be if the droplet were at rest. (The pull
// is short enough that repeating this closes in on the answer.)
fn atRest(at: vec2f) -> vec2f {
    var rest = at - droplet.pull * given(at);
    for (var turn = 0; turn < 6; turn += 1) { rest = at - droplet.pull * given(rest); }
    return rest;
}

// The distance to the outline: below 0 inside.
fn outline(at: vec2f) -> f32 {
    return length(atRest(at)) - 1.0;
}

// How curved it is at a depth: 0 flat, 1 at the rim.
fn curve(depth: f32) -> f32 {
    return saturate(1.0 + depth / BEVEL);
}

// The page's colour as seen at a place on it.
fn seenAt(at: vec2f, c: f32) -> vec3f {
    // What it magnifies stays put while it is pulled.
    let place = mix(at / droplet.zoom, at, c * c * (3.0 - 2.0 * c));
    let ink = textureSampleLevel(page, pageSampler, (place - droplet.pageCentre) / droplet.pageHalf * 0.5 + 0.5, 0.0);
    return ink.rgb + (1.0 - ink.a);
}

// One layer of shadow on the page: how far it falls, how soft it is.
fn shade(at: vec2f, fall: f32, soft: f32) -> f32 {
    let away = max(outline(at - vec2f(0.0, fall)) + soft * 0.5, 0.0) / soft;
    return exp(-away * away);
}

// One layer just inside the rim, on the side it is moved toward.
fn inside(at: vec2f, toward: f32, soft: f32) -> f32 {
    let away = min(outline(at + vec2f(0.0, toward)), 0.0) / soft;
    return exp(-away * away);
}

@fragment
fn dropletFragment(@builtin(position) position: vec4f) -> @location(0) vec4f {
    let at = (position.xy - droplet.centre) / droplet.radius;
    let pixel = 1.0 / droplet.radius;
    let depth = outline(at);

    let shadow = 0.07 * shade(at, 0.01, 0.025) + 0.035 * shade(at, 0.04, 0.08) + 0.025 * shade(at, 0.1, 0.2);
    if (depth > 2.0 * pixel) { return vec4f(0.0, 0.0, 0.0, shadow); }

    let step = 0.01;
    let slope = vec2f(
        outline(at + vec2f(step, 0.0)) - outline(at - vec2f(step, 0.0)),
        outline(at + vec2f(0.0, step)) - outline(at - vec2f(0.0, step)),
    );
    let steep = max(length(slope) / (2.0 * step), 0.1); // how fast the outline's distance changes here
    let outward = slope / max(length(slope), 0.00001);

    // Several looks across the rim, since it squeezes a lot of page into few
    // pixels.
    var seen = vec3f(0.0);
    for (var tap = 0; tap < TAPS; tap += 1) {
        let shift = ((f32(tap) + 0.5) / f32(TAPS) - 0.5) * pixel;
        let c = curve(min(depth + shift * steep, 0.0));
        seen += seenAt(at + outward * shift, c);
    }
    seen /= f32(TAPS);

    var glass = seen * (1.0 - 0.035 * inside(at, 0.05, 0.1) - 0.09 * inside(at, 0.0, 0.02));
    glass = mix(glass, vec3f(1.0), 0.6 * inside(at, -0.05, 0.05));

    let edge = saturate(0.5 - depth / (pixel * steep));
    return vec4f(saturate(glass) * edge, edge + shadow * (1.0 - edge));
}
