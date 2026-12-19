#include <metal_stdlib>
using namespace metal;
struct Thread { float4 place [[position]]; float across; float light; float fieldX; float fieldY; };
struct Bead { float x; float y; float z; float along; float neuron; float thick; float light; float spare; };
struct Scene { float viewportWidth; float viewportHeight; float centreX; float centreY; float radius; float seconds; float neurons; float sparks; float rate; float field; float focus; float depthOfField; float exposure; float grain; };
struct Dot { float4 place [[position]]; float x; float y; float fieldX; float fieldY; float radius [[flat]]; float wide [[flat]]; float light [[flat]]; float shell [[flat]]; };
struct Blob { float x; float y; float z; float across; float light; float neuron; float shell; float smear; };
struct Flash { float4 place [[position]]; float x; float y; float fieldX; float fieldY; float heart [[flat]]; float glow [[flat]]; float level [[flat]]; };
struct Spark { float x; float y; float z; float seed; float other; float neuron; float spare; float more; };
struct Lines { float4 place [[position]]; Thread thread; Scene scene; };
struct Dots { float4 place [[position]]; Dot dot; Scene scene; };
struct Flashes { float4 place [[position]]; Flash flash; Scene scene; };
struct Layer { float4 place [[position]]; float x; float y; float radius [[flat]]; float exposure [[flat]]; float grain [[flat]]; float seconds [[flat]]; };
struct Counted { float4 place [[position]]; Layer layer; float stays; float flashes; };
struct Corner { float4 position [[position]]; float2 local; float2 halfSize [[flat]]; float4 radii [[flat]]; float4 color [[flat]]; float2 point; float4 clip [[flat]]; };
struct Position_points_2 { float x; float y; };
struct Size_dimensions_2 { float width; float height; };
struct Corners { float topLeft; float topRight; float bottomRight; float bottomLeft; };
struct Angle { float radians; };
struct Color { float red; float green; float blue; float alpha; };
struct Frame { Position_points_2 position; Size_dimensions_2 size; };
struct Quad { Position_points_2 position; Size_dimensions_2 size; Corners corners; Angle angle; Color color; Frame clip; };
float magnified(Scene scene) {
    return (scene.radius * 2.0) / max(scene.field, 1.0);
}
float spread(float height, Scene scene) {
    return 0.13 + ((0.13 * abs(height - scene.focus)) / max(scene.depthOfField, 0.01));
}
float4 imaged(float x, float y, Scene scene) {
    float size = magnified(scene);
    return float4((((scene.centreX + (x * size)) / scene.viewportWidth) * 2.0) - 1.0, (((scene.centreY + (y * size)) / scene.viewportHeight) * 2.0) - 1.0, 0.0, 1.0);
}
Thread threadCorner(int corner, Bead before, Bead from, Bead to, Bead after, Scene scene) {
    int end = corner / 2;
    float side = (float(corner % 2) * 2.0) - 1.0;
    float hereX = (end == 1) ? to.x : from.x;
    float hereY = (end == 1) ? to.y : from.y;
    float hereZ = (end == 1) ? to.z : from.z;
    float wayX = (end == 1) ? (after.x - from.x) : (to.x - before.x);
    float wayY = (end == 1) ? (after.y - from.y) : (to.y - before.y);
    float way = max(sqrt((wayX * wayX) + (wayY * wayY)), 0.000001);
    float thick = (end == 1) ? to.thick : from.thick;
    float given = (end == 1) ? to.light : from.light;
    float size = magnified(scene);
    float blur = spread(hereZ, scene);
    float wide = max(sqrt(((thick * thick) * 0.084) + (blur * blur)), 0.55 / size);
    float reach = wide * 2.5;
    float there = saturate(scene.neurons - from.neuron);
    float same = ((((from.neuron == to.neuron) && (from.along >= (-0.001))) && (to.along >= (-0.001))) && (there > 0.0)) ? float(1.0) : float(0.0);
    float shown = (sqrt((from.x * from.x) + (from.y * from.y)) < (((scene.field * 0.55) + reach) + 3.0)) ? same : float(0.0);
    float x = hereX - ((((wayY / way) * side) * reach) * shown);
    float y = hereY + ((((wayX / way) * side) * reach) * shown);
    return Thread{imaged(x, y, scene), side * 2.5, ((given * there) * shown) / (2.5066 * wide), x, y};
}
vertex Thread threadVertex(uint corner [[vertex_id]], uint instance [[instance_id]], constant Bead *beads [[buffer(0)]], constant Scene *scenes [[buffer(1)]]) {
    long first = long(instance);
    return threadCorner(int(corner), beads[first], beads[first + 1], beads[first + 2], beads[first + 3], scenes[0]);
}
Dot dotCorner(int corner, Blob blob, Scene scene) {
    float right = (float(corner % 2) * 2.0) - 1.0;
    float up = (float(corner / 2) * 2.0) - 1.0;
    float size = magnified(scene);
    float own = ((blob.across * 0.29) * (1.0 - blob.shell)) + blob.smear;
    float blur = spread(blob.z, scene);
    float wide = max(sqrt((own * own) + (blur * blur)), 0.6 / size);
    float radius = (blob.across * 0.5) * blob.shell;
    float there = saturate(scene.neurons - blob.neuron);
    float reach = radius + (wide * 2.6);
    float shown = ((there > 0.0) && (sqrt((blob.x * blob.x) + (blob.y * blob.y)) < ((scene.field * 0.5) + reach))) ? float(1.0) : float(0.0);
    return Dot{imaged(blob.x + ((right * reach) * shown), blob.y + ((up * reach) * shown), scene), right * reach, up * reach, blob.x + ((right * reach) * shown), blob.y + ((up * reach) * shown), radius, wide, (blob.light * there) * shown, blob.shell};
}
vertex Dot dotVertex(uint corner [[vertex_id]], uint instance [[instance_id]], constant Blob *blobs [[buffer(0)]], constant Scene *scenes [[buffer(1)]]) {
    return dotCorner(int(corner), blobs[long(instance)], scenes[0]);
}
float fraction(float of) {
    float turn = (of * 6.2831853) - 3.1415927;
    return (atan2(sin(turn), cos(turn)) / 6.2831853) + 0.5;
}
float chance(float seed) {
    return fraction(sin((seed * 12.9898) + 4.1414) * 43.8545);
}
float falling(float by) {
    return pow(2.718282, 0.0 - by);
}
Flash flashCorner(int corner, float index, Spark spark, Scene scene) {
    float right = (float(corner % 2) * 2.0) - 1.0;
    float up = (float(corner / 2) * 2.0) - 1.0;
    float often = chance((spark.seed * 91.0) + 3.0);
    float period = (0.22 + ((2.34 * often) * often)) / max(scene.rate, 0.0001);
    float turns = (scene.seconds / period) + (spark.other * 17.0);
    float part = fraction(turns);
    float since = part * period;
    float place = chance((spark.seed * 57.0) + 8.0);
    float time = chance(((turns - part) * 7.31) + (spark.seed * 40.0));
    float strength = saturate(((place * place) * 0.85) + (((time * time) * time) * 0.6));
    float after = max(since - 0.010, 0.0);
    float course = saturate(since / 0.010) * ((0.86 * falling(after / 0.012)) + (0.14 * falling(after / 0.060)));
    float there = (saturate(scene.sparks - index) * max(saturate(scene.neurons - spark.neuron), 1.0 - saturate(scene.neurons))) * saturate(scene.rate * 1000.0);
    float wide = spread(spark.z, scene);
    float sharp = 0.07 + (0.29 * strength);
    float heart = sharp + wide;
    float glow = 1.13 + wide;
    float level = (((((0.26 + (0.86 * strength)) * course) * there) * (sharp + 0.13)) * (sharp + 0.13)) / (heart * heart);
    float reach = (level > 0.01) ? (max(glow, 1.0 / magnified(scene)) * 3.4) : float(0.0);
    return Flash{imaged(spark.x + (right * reach), spark.y + (up * reach), scene), right * reach, up * reach, spark.x + (right * reach), spark.y + (up * reach), heart, glow, level};
}
vertex Flash flashVertex(uint corner [[vertex_id]], uint instance [[instance_id]], constant Spark *sparks [[buffer(0)]], constant Scene *scenes [[buffer(1)]]) {
    return flashCorner(int(corner), float(instance), sparks[long(instance)], scenes[0]);
}
float covered(float x, float y, Scene scene) {
    float away = sqrt((x * x) + (y * y)) * magnified(scene);
    return 1.0 - saturate((away - scene.radius) + 1.0);
}
float4 threadPixel(Thread thread, Scene scene) {
    float light = (thread.light * falling((thread.across * thread.across) * 0.5)) * covered(thread.fieldX, thread.fieldY, scene);
    return float4(light, 0.0, 0.0, 0.0);
}
fragment float4 threadFragment(Lines lines [[stage_in]]) {
    return threadPixel(lines.thread, lines.scene);
}
float4 dotPixel(Dot dot, Scene scene) {
    float away = sqrt((dot.x * dot.x) + (dot.y * dot.y));
    float point = falling((away * away) / ((2.0 * dot.wide) * dot.wide)) / ((6.2832 * dot.wide) * dot.wide);
    float off = away - dot.radius;
    float skin = falling((off * off) / ((2.0 * dot.wide) * dot.wide)) / ((15.75 * dot.wide) * max(dot.radius, dot.wide));
    float light = (dot.light * ((dot.shell > 0.5) ? skin : point)) * covered(dot.fieldX, dot.fieldY, scene);
    return float4(light, 0.0, 0.0, 0.0);
}
fragment float4 dotFragment(Dots dots [[stage_in]]) {
    return dotPixel(dots.dot, dots.scene);
}
float4 flashPixel(Flash flash, Scene scene) {
    float away = sqrt((flash.x * flash.x) + (flash.y * flash.y));
    float near = away / flash.heart;
    float light = (flash.level * max(((0.55 * falling((near * near) * 0.5)) + (0.45 * falling(away / flash.glow))) - 0.015, 0.0)) * covered(flash.fieldX, flash.fieldY, scene);
    return float4(0.0, light, 0.0, 0.0);
}
fragment float4 flashFragment(Flashes flashes [[stage_in]]) {
    return flashPixel(flashes.flash, flashes.scene);
}
Layer layerCorner(int corner, Scene scene) {
    float x = (float(corner % 2) * 2.0) * scene.viewportWidth;
    float y = (float(corner / 2) * 2.0) * scene.viewportHeight;
    return Layer{float4(((x / scene.viewportWidth) * 2.0) - 1.0, ((y / scene.viewportHeight) * 2.0) - 1.0, 0.0, 1.0), x - scene.centreX, y - scene.centreY, scene.radius, scene.exposure, scene.grain, scene.seconds};
}
vertex Layer layerVertex(uint corner [[vertex_id]], constant Scene *scenes [[buffer(0)]]) {
    return layerCorner(int(corner), scenes[0]);
}
float speck(float x, float y, float salt) {
    return fraction(sin(((x * 12.9898) + (y * 78.233)) + (salt * 37.719)) * 43758.5453);
}
float3 lit(float light) {
    return float3(0.008 + (0.92 * light), 0.076 + (1.02 * light), 0.170 + light);
}
float3 shade(float level) {
    float red = 0.725 * pow(level, 1.6);
    float green = 0.75 * level;
    float blue = (0.118 * saturate(level / 0.19)) + (0.22 * saturate((level - 0.5) / 0.5));
    return float3(red, green, blue);
}
float4 cameraPixel(Layer layer, float stays, float flashes) {
    float pictures = layer.seconds * 100.0;
    float picture = pictures - fraction(pictures);
    float one = speck(layer.x - fraction(layer.x), layer.y - fraction(layer.y), picture);
    float other = speck((layer.y - fraction(layer.y)) + 31.0, (layer.x - fraction(layer.x)) + 17.0, picture + 0.5);
    float counted = ((0.066 + stays) + flashes) * layer.exposure;
    float jump = ((((one + other) - 1.0) / 0.408) * layer.grain) * sqrt(counted * 0.157);
    float seen = max((stays * layer.exposure) + jump, -0.04);
    float3 color = lit(seen) + shade(min(flashes * layer.exposure, 1.0));
    float away = sqrt((layer.x * layer.x) + (layer.y * layer.y));
    float cover = (1.0 - saturate((away - layer.radius) + 1.0)) * saturate(layer.exposure * 1000.0);
    return float4(color.x * cover, color.y * cover, color.z * cover, cover);
}
fragment float4 cameraFragment(Counted counted [[stage_in]]) {
    return cameraPixel(counted.layer, counted.stays, counted.flashes);
}
float2 Vector_dimensions_2_scaled(float2 receiver, float by) {
    return float2(receiver.x * by, receiver.y * by);
}
vertex Corner quadVertex(uint corner [[vertex_id]], uint instance [[instance_id]], constant Quad *quads [[buffer(0)]], constant float2 *viewport [[buffer(1)]]) {
    Quad quad = quads[long(instance)];
    float2 size = float2(float(quad.size.width), float(quad.size.height));
    float2 unit = float2(float(corner % 2u), float(corner / 2u));
    float2 local = (unit - float2(0.5, 0.5)) * size;
    float c = cos(quad.angle.radians);
    float s = sin(quad.angle.radians);
    float2 turned = float2((local.x * c) - (local.y * s), (local.x * s) + (local.y * c));
    float2 point = (float2(float(quad.position.x), float(quad.position.y)) + Vector_dimensions_2_scaled(size, 0.5)) + turned;
    float2 clip = ((point / viewport[0]) * float2(2.0, -2.0)) + float2(-1.0, 1.0);
    float most = min(size.x, size.y) * 0.5;
    Corners corners = quad.corners;
    float4 radii = float4(float(corners.topLeft), float(corners.topRight), float(corners.bottomRight), float(corners.bottomLeft));
    return Corner{float4(clip.x, clip.y, 0.0, 1.0), local, Vector_dimensions_2_scaled(size, 0.5), min(radii, float4(most, most, most, most)), float4(quad.color.red, quad.color.green, quad.color.blue, quad.color.alpha), point, float4(float(quad.clip.position.x), float(quad.clip.position.y), float(quad.clip.position.x + quad.clip.size.width), float(quad.clip.position.y + quad.clip.size.height))};
}
float roundedOutside(float2 local, float2 halfSize, float radius) {
    float2 inside = (abs(local) - halfSize) + float2(radius, radius);
    return (length(max(inside, float2(0.0, 0.0))) + min(max(inside.x, inside.y), 0.0)) - radius;
}
fragment float4 quadFragment(Corner corner [[stage_in]]) {
    float2 local = corner.local;
    float radius = ((local.x < 0.0) && (local.y < 0.0)) ? corner.radii.x : ((local.x < 0.0) ? corner.radii.w : ((local.y < 0.0) ? corner.radii.y : corner.radii.z));
    float outside = roundedOutside(local, corner.halfSize, radius);
    float coverage = saturate(0.5 - (outside / max(fwidth(outside), 0.0001)));
    float2 p = corner.point;
    float clipped = ((((p.x < corner.clip.x) || (p.y < corner.clip.y)) || (p.x > corner.clip.z)) || (p.y > corner.clip.w)) ? float(0.0) : coverage;
    return float4(corner.color.x, corner.color.y, corner.color.z, corner.color.w * clipped);
}

