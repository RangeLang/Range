#include <metal_stdlib>
using namespace metal;
struct Corner { float4 place [[position]]; float2 atlas; float4 tint [[flat]]; };
struct Glyph { float column; float row; float red; float green; float blue; float side; };
struct Arm { int first; int length; float angle; };
struct Space { int head; float fraction; int slots; float viewportWidth; float viewportHeight; float centreX; float centreY; float radius; float reach; float glyph; float knee; float spin; float tiltCosine; float tiltSine; float turnCosine; float turnSine; float perspective; float fade; float farStart; float farLength; float sounding; float quiet; float cellWidth; float cellHeight; float gridColumns; float gridRows; };
struct Step { float angle; };
float radiusAt(float angle, Space space) {
    return space.reach / angle;
}
float sizeAt(float angle, Space space) {
    float r = radiusAt(angle, space);
    return (space.glyph * r) / (r + space.knee);
}
float2 pathPoint(float angle, float start, Space space) {
    float turn = start + (space.spin * angle);
    float r = radiusAt(angle, space);
    return float2(r * cos(turn), r * sin(turn));
}
float3 project(float2 point, Space space) {
    float x = (point.x * space.turnCosine) - (point.y * space.turnSine);
    float y = (point.x * space.turnSine) + (point.y * space.turnCosine);
    float scale = space.perspective / (space.perspective + (y * space.tiltSine));
    return float3(space.centreX + ((x * scale) * space.radius), space.centreY + (((y * space.tiltCosine) * scale) * space.radius), scale);
}
float2 Vector_dimensions_2_scaled(float2 receiver, float by) {
    return float2(receiver.x * by, receiver.y * by);
}
vertex Corner glyphVertex(uint corner [[vertex_id]], uint instance [[instance_id]], constant Glyph *glyphs [[buffer(0)]], constant Arm *arms [[buffer(1)]], constant Space *spaces [[buffer(2)]], constant Step *steps [[buffer(3)]]) {
    Space space = spaces[0];
    Arm arm = arms[long(instance / 2048u)];
    int slot = int(instance % 2048u);
    bool last = (slot + 1) >= space.slots;
    Step current = steps[long(min(slot, space.slots - 1))];
    Step following = steps[long(min(slot + 1, space.slots - 1))];
    float angle = current.angle + ((following.angle - current.angle) * space.fraction);
    int j = space.head - slot;
    int remainder = j % arm.length;
    int index = (remainder < 0) ? (remainder + arm.length) : remainder;
    Glyph glyph = glyphs[long(arm.first + index)];
    float size = sizeAt(angle, space);
    float height = size / space.radius;
    float2 here = pathPoint(angle, arm.angle, space);
    float2 ahead = pathPoint(angle + float(0.001), arm.angle, space);
    float2 toward = float2(ahead.x - here.x, ahead.y - here.y);
    float distance = max(length(toward), float(0.000001));
    float2 reading = float2(float(0.0) - (toward.x / distance), float(0.0) - (toward.y / distance));
    float2 across = float2(float(0.0) - reading.y, reading.x);
    float3 screen = project(here, space);
    float3 alongScreen = project(float2(here.x + (reading.x * float(0.001)), here.y + (reading.y * float(0.001))), space);
    float3 acrossScreen = project(float2(here.x + (across.x * float(0.001)), here.y + (across.y * float(0.001))), space);
    float perAtlas = ((height * float(1.3)) / space.cellHeight) / float(0.001);
    float2 axis = float2((alongScreen.x - screen.x) * perAtlas, (alongScreen.y - screen.y) * perAtlas);
    float2 upward = float2((acrossScreen.x - screen.x) * perAtlas, (acrossScreen.y - screen.y) * perAtlas);
    float turned = (((axis.x * upward.y) - (axis.y * upward.x)) < float(0.0)) ? float(-1.0) : float(1.0);
    float2 up = Vector_dimensions_2_scaled(upward, turned);
    float2 unit = float2(float(corner % 2u), float(corner / 2u));
    float2 local = float2((unit.x - float(0.12)) * space.cellWidth, (unit.y - float(0.72)) * space.cellHeight);
    float2 point = float2((screen.x + (axis.x * local.x)) + (up.x * local.y), (screen.y + (axis.y * local.x)) + (up.y * local.y));
    float2 clip = float2(((point.x / space.viewportWidth) * float(2.0)) - float(1.0), float(1.0) - ((point.y / space.viewportHeight) * float(2.0)));
    float seen = size * screen.z;
    float shown = ((last || (seen < float(0.3))) || (glyph.column < float(0.0))) ? float(0.0) : float(1.0);
    float away = length(float2(screen.x - space.centreX, screen.y - space.centreY));
    float far = saturate(float(1.0) - ((away - space.farStart) / space.farLength));
    float sounding = (((glyph.side >= float(0.0)) && (glyph.side != space.sounding)) && (space.sounding >= float(0.0))) ? space.quiet : float(1.0);
    float fade = (far * saturate(seen / space.fade)) * sounding;
    return Corner{float4(clip.x * shown, clip.y * shown, float(0.0), float(1.0)), float2((glyph.column + unit.x) / space.gridColumns, (glyph.row + unit.y) / space.gridRows), float4(glyph.red * fade, glyph.green * fade, glyph.blue * fade, fade)};
}

