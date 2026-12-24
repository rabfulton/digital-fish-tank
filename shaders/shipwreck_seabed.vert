#version 450
// Procedural Red Sea coral sand floor surrounding MV Hebat Allah.
// 193x193 grid (shares the 16-bit index buffer shape with Open Voyage).
// Non-linear radial spacing keeps dense triangles near the hull and extends cleanly past fog range.
#include "shipwreck_frame.glsl"

layout(location = 0) out vec3 worldPos;
layout(location = 1) out vec3 worldNormal;

float seabedY(vec2 p) {
    float ripple = 0.08 * sin(p.x * 0.14 + 0.6 * cos(p.y * 0.11)) +
                   0.05 * cos(p.y * 0.21 - p.x * 0.07);
    float dx = max(0.0, abs(p.x) - 18.5);
    float dz = max(0.0, abs(p.y) - 4.2);
    float edge = sqrt(dx * dx + dz * dz);
    float mound = 0.18 * exp(-edge * edge * 0.045) * min(1.0, edge * 0.35);
    float farDune = 0.45 * sin(p.x * 0.032 + 0.5) * cos(p.y * 0.038 - 0.3) * clamp((edge - 3.0) / 14.0, 0.0, 1.0);
    return ripple + mound + farDune;
}

void main() {
    int ix = gl_VertexIndex % 193;
    int iz = gl_VertexIndex / 193;
    vec2 u = vec2(ix, iz) / 192.0 * 2.0 - 1.0;
    // Cubic radial stretch: dense ~0.5m quads near the wreck, reaching +/-220m far past the fog horizon.
    vec2 xz = (u * 0.22 + u * u * u * 0.78) * 220.0;
    float y = seabedY(xz);
    float e = 0.35;
    float hx = seabedY(xz + vec2(e, 0.0)) - seabedY(xz - vec2(e, 0.0));
    float hz = seabedY(xz + vec2(0.0, e)) - seabedY(xz - vec2(0.0, e));
    worldPos = vec3(xz.x, y, xz.y);
    worldNormal = normalize(vec3(-hx, 2.0 * e, -hz));
    gl_Position = frame.viewProj * vec4(worldPos, 1.0);
}
