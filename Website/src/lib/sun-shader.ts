// The sun's material. Everything about it comes in from its source
// (Sun.svelte); it is drawn over the white page, light as colour.

export const sunVertex = `
  attribute vec2 a_position;
  void main() { gl_Position = vec4(a_position, 0.0, 1.0); }
`;

export const sunFragment = `
  precision highp float;

  uniform vec2 u_resolution;
  uniform vec2 u_centre;
  uniform float u_radius;
  uniform float u_turned;
  uniform float u_boiled;
  uniform float u_flared;
  uniform float u_boil;
  uniform float u_spots;
  uniform float u_flare;
  uniform float u_lit;
  uniform vec3 u_low;
  uniform vec3 u_middle;
  uniform vec3 u_high;

  // Simplex noise in three dimensions (Ashima Arts and Stefan Gustavson, MIT).
  vec3 mod289(vec3 x) { return x - floor(x / 289.0) * 289.0; }
  vec4 mod289(vec4 x) { return x - floor(x / 289.0) * 289.0; }
  vec4 permute(vec4 x) { return mod289((x * 34.0 + 1.0) * x); }
  float noise(vec3 v) {
    const vec2 C = vec2(1.0 / 6.0, 1.0 / 3.0);
    vec3 i = floor(v + dot(v, C.yyy));
    vec3 x0 = v - i + dot(i, C.xxx);
    vec3 g = step(x0.yzx, x0.xyz);
    vec3 l = 1.0 - g;
    vec3 i1 = min(g, l.zxy);
    vec3 i2 = max(g, l.zxy);
    vec3 x1 = x0 - i1 + C.xxx;
    vec3 x2 = x0 - i2 + C.yyy;
    vec3 x3 = x0 - 0.5;
    i = mod289(i);
    vec4 p = permute(permute(permute(
      i.z + vec4(0.0, i1.z, i2.z, 1.0))
      + i.y + vec4(0.0, i1.y, i2.y, 1.0))
      + i.x + vec4(0.0, i1.x, i2.x, 1.0));
    vec3 ns = vec3(0.285714285714, -0.928571428571, 0.142857142857);
    vec4 j = p - 49.0 * floor(p * ns.z * ns.z);
    vec4 x_ = floor(j * ns.z);
    vec4 y_ = floor(j - 7.0 * x_);
    vec4 x = x_ * ns.x + ns.yyyy;
    vec4 y = y_ * ns.x + ns.yyyy;
    vec4 h = 1.0 - abs(x) - abs(y);
    vec4 b0 = vec4(x.xy, y.xy);
    vec4 b1 = vec4(x.zw, y.zw);
    vec4 s0 = floor(b0) * 2.0 + 1.0;
    vec4 s1 = floor(b1) * 2.0 + 1.0;
    vec4 sh = -step(h, vec4(0.0));
    vec4 a0 = b0.xzyw + s0.xzyw * sh.xxyy;
    vec4 a1 = b1.xzyw + s1.xzyw * sh.zzww;
    vec3 p0 = vec3(a0.xy, h.x);
    vec3 p1 = vec3(a0.zw, h.y);
    vec3 p2 = vec3(a1.xy, h.z);
    vec3 p3 = vec3(a1.zw, h.w);
    vec4 norm = 1.79284291400159 - 0.85373472095314 * vec4(dot(p0, p0), dot(p1, p1), dot(p2, p2), dot(p3, p3));
    p0 *= norm.x; p1 *= norm.y; p2 *= norm.z; p3 *= norm.w;
    vec4 m = max(0.6 - vec4(dot(x0, x0), dot(x1, x1), dot(x2, x2), dot(x3, x3)), 0.0);
    m = m * m;
    return 42.0 * dot(m * m, vec4(dot(p0, x0), dot(p1, x1), dot(p2, x2), dot(p3, x3)));
  }
  float clouds(vec3 p) {
    return noise(p) * 0.55 + noise(p * 2.1 + 3.7) * 0.28 + noise(p * 4.3 + 9.1) * 0.17;
  }
  float hash(float n) { return fract(sin(n * 127.1) * 43758.5453); }

  // From the coolest of it to the hottest.
  vec3 heated(float t) {
    vec3 colour = mix(u_low * 0.2, u_low, smoothstep(0.0, 0.36, t));
    colour = mix(colour, u_middle, smoothstep(0.3, 0.62, t));
    return mix(colour, u_high, smoothstep(0.62, 1.08, t));
  }

  vec3 surface(vec2 p) {
    float z = sqrt(max(0.0, 1.0 - dot(p, p)));
    vec3 n = vec3(p, z);
    n.yz = mat2(0.97, -0.24, 0.24, 0.97) * n.yz; // its axis leans to the reader
    float c = cos(u_turned), s = sin(u_turned);
    n.xz = mat2(c, s, -s, c) * n.xz;

    float slow = u_boiled * 0.09;
    vec3 drift = vec3(noise(n * 2.3 + slow), noise(n * 2.3 + 17.0 - slow), noise(n * 2.3 + 31.0 + slow));
    float broad = clouds(n * 2.6 + drift * 0.7);
    // Cells, bright in their middles, dark where they meet.
    vec3 q = n * 15.0 + drift * 1.1;
    float cells = 1.0 - abs(noise(q + vec3(0.0, 0.0, u_boiled * 0.35)));
    cells = cells * 0.62 + (1.0 - abs(noise(q * 2.3 - vec3(0.0, u_boiled * 0.5, 0.0)))) * 0.38;
    float seethe = min(1.0, u_boil) + max(0.0, u_boil - 1.0) * 0.35;
    float t = 0.74 + (broad * 0.42 + (cells - 0.68) * 0.62) * seethe;

    // Spots: a dark heart in a paler, ragged ring, with bright ground round
    // it. They keep to two bands, as the sun's do, until there are many.
    float field = noise(n * 3.1 + 41.0) * 0.8 + noise(n * 7.0 + 13.0) * 0.26 + noise(n * 24.0 + drift) * 0.06;
    float bands = exp(-pow((abs(n.y) - 0.36) / 0.2, 2.0));
    field -= (1.0 - bands) * 0.5 * (1.0 - u_spots);
    float edge = mix(0.8, -0.05, u_spots);
    float there = smoothstep(0.0, 0.03, u_spots);
    t += there * 0.16 * smoothstep(edge - 0.34, edge - 0.04, field);
    t -= there * (0.4 * smoothstep(edge - 0.03, edge + 0.04, field) + 0.5 * smoothstep(edge + 0.07, edge + 0.16, field));

    t *= mix(0.46, 1.0, pow(z, 0.62)); // darker toward its edge, as the sun is
    return heated(t) * u_lit;
  }

  // Light round it: how much, and how hot.
  vec2 around(vec2 p, float d) {
    float h = d - 1.0;
    vec2 way = p / d;
    float time = u_flared;
    float flare = u_flare;

    // The corona, in streamers.
    float rays = 0.5 + 0.5 * clouds(vec3(way * 2.4, time * 0.05 - h * 0.35));
    float fine = 0.5 + 0.5 * noise(vec3(way * 9.0, time * 0.07 - h * 0.6));
    float reach = 0.16 + 0.17 * flare * (0.35 + rays);
    float light = (0.34 + 0.3 * min(1.5, flare) * rays * mix(0.7, 1.2, fine)) * exp(-h / reach);
    float hot = 0.5 * exp(-h / (reach * 0.5));

    // Tongues of fire along its edge.
    float tall = flare * (0.04 + 0.34 * pow(max(0.0, 0.5 + 0.75 * clouds(vec3(way * 2.9, time * 0.09 + 5.0))), 3.0));
    float lick = clouds(vec3(p * 5.5 - way * time * 0.32, time * 0.16));
    float fire = smoothstep(1.0, 0.0, (h + lick * (0.02 + tall * 0.55)) / max(tall, 0.001));
    fire *= step(0.0001, flare) * (0.65 + 0.35 * noise(vec3(p * 13.0 - way * time * 0.5, time * 0.2)));
    light = max(light, fire * 0.95);
    hot = max(hot, fire * 0.75);

    // Flares: loops that rise from the edge, stand, and sink back.
    for (int index = 0; index < 5; index++) {
      float each = float(index);
      float age = time * 0.055 + each * 0.37;
      float life = fract(age);
      float seed = floor(age) * 7.3 + each * 3.1;
      float angle = 6.2831853 * (each / 5.0 + 0.17 * hash(seed));
      vec2 up = vec2(cos(angle), sin(angle));
      float standing = sin(3.14159 * life);
      float wide = (0.08 + 0.12 * hash(seed + 1.0)) * (0.8 + 0.25 * min(flare, 3.0));
      float high = wide * (0.9 + 1.7 * hash(seed + 2.0)) * standing * (0.35 * sqrt(flare) + 0.75 * flare);
      vec2 local = vec2(dot(p, vec2(-up.y, up.x)), dot(p, up) - 0.975);
      if (local.y < 0.0 || high < 0.004) continue;
      local += 0.02 * vec2(noise(vec3(p * 5.0, time * 0.25)), noise(vec3(p * 5.0, 40.0 + time * 0.25)));
      float ring = length(local / vec2(wide, high));
      // A body of fire, brighter along its threads, thinner at its top.
      float body = exp(-pow((ring - 0.95) / 0.27, 2.0));
      float threads = 0.5 + 0.5 * sin(ring * 30.0 + 4.0 * noise(vec3(p * 6.0, time * 0.2 + each)) + 2.0 * noise(vec3(p * 19.0, time * 0.4)));
      float run = 0.8 + 0.4 * noise(vec3(p * 14.0, time * 0.7 + each));
      float strands = body * mix(0.72, 1.4, threads * run) * mix(1.3, 0.85, clamp(local.y / high, 0.0, 1.0));
      strands *= smoothstep(0.0, 0.3, standing);
      light = max(light, min(1.0, strands));
      hot = max(hot, min(1.0, strands) * 0.62);
    }
    return vec2(clamp(light, 0.0, 1.0), hot);
  }

  void main() {
    vec2 p = (gl_FragCoord.xy - u_centre) / u_radius;
    float d = length(p);
    float pixel = 1.0 / u_radius;
    float disc = 1.0 - smoothstep(1.0 - pixel, 1.0 + pixel, d);
    vec4 colour = vec4(0.0);
    if (d > 1.0 - pixel && d < 4.5) {
      vec2 light = around(p, max(d, 1.0));
      vec2 border = min(gl_FragCoord.xy, u_resolution - gl_FragCoord.xy) / min(u_resolution.x, u_resolution.y);
      float alpha = light.x * u_lit * smoothstep(0.0, 0.12, min(border.x, border.y)) * (1.0 - smoothstep(3.0, 4.5, d));
      colour = vec4(mix(u_low, u_middle, smoothstep(0.1, 0.9, light.y)) * alpha, alpha);
    }
    if (disc > 0.0) colour = mix(colour, vec4(surface(p * min(1.0, 0.9999 / max(d, 0.0001))), 1.0), disc);
    // Enough unevenness that the faint light does not band.
    float dust = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453) - 0.5;
    gl_FragColor = colour * (1.0 + dust * 0.02);
  }
`;
