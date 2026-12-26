#version 450
// Near-bed silt (negative indices), marine snow (0..1499) + rising streams of tiny silver wreck bubbles (1500..1799).
#include "shipwreck_frame.glsl"
#include "voyage_terrain.glsl"

layout(location = 0) out vec2 uv;
layout(location = 1) out vec2 kindOpacity; // x: -1=silt, 0=snow, 1=bubble; y: opacity

void main() {
    const vec2 corners[] = vec2[](vec2(-1, -1), vec2(-1, 1), vec2(1, -1),
                                  vec2(1, -1), vec2(-1, 1), vec2(1, 1));
    uv = corners[gl_VertexIndex];
    int i = gl_InstanceIndex - 300;
    float t = frame.eye.w;
    vec3 a = vec3(latticeHash(i, 1, 31u), latticeHash(i, 2, 31u), latticeHash(i, 3, 31u)) / 4294967296.0;

    vec3 pos;
    float size;
    float opacity;
    float kind = 0.0;

    if (i < 0) {
        // Fine sediment moves with the current, confined to the lower few metres.
        kind = -1.0;
        vec2 drift = vec2(0.16 * sin(18.0 * a.z + t * 0.34), 0.055 * t);
        vec2 offset = mod(20.0 * a.xz + drift - frame.eye.xz + 10.0, 20.0) - 10.0;
        pos.xz = frame.eye.xz + offset;
        pos.y = 0.53 + 3.2 * a.y * a.y + 0.10 * sin(pos.x + t * 0.52);
        float d = distance(frame.eye.xyz, pos);
        opacity = 0.16 * (1.0 - 0.7 * a.y) * smoothstep(0.5, 1.6, d) * (1.0 - smoothstep(4.5, 9.8, d));
        size = 0.003 + 0.005 * a.z + 0.0012 * d;
    } else if (i < 1500) {
        // Suspended Red Sea plankton / marine snow drifting softly in a 24m cube around the camera.
        vec3 p = 24.0 * a + vec3(0.18 * sin(a.z * 28.0 + t * 0.42), -0.025 * t, 0.055 * t);
        vec3 delta = mod(p - frame.eye.xyz + 12.0, 24.0) - 12.0;
        pos = frame.eye.xyz + delta;
        float d = length(delta);
        opacity = (0.04 + 0.36 * a.y * a.y) * smoothstep(0.35, 1.4, d) * (1.0 - smoothstep(6.0, 11.8, d));
        size = 0.002 + 0.0055 * a.x * a.x + 0.0007 * d;
    } else {
        // Delicate intermittent bubble streams rising from 6 vents/seams on MV Hebat Allah!
        kind = 1.0;
        int bi = i - 1500;
        const vec3 vents[6] = vec3[](
            vec3(-13.8, 5.2, 0.3),   // forecastle hatch
            vec3(-7.4, 2.2, -0.8),   // forward cargo hold seam
            vec3(1.6, 2.5, 0.6),     // aft cargo hold seam
            vec3(11.0, 7.6, -1.2),   // wheelhouse roof vent
            vec3(13.5, 6.2, 1.4),    // bridge aft stack
            vec3(17.8, 3.6, -0.4)    // stern counter
        );
        vec3 origin = vents[bi % 6];
        float riseSpeed = 0.65 + 0.45 * a.x;
        float cycle = mod(t * riseSpeed + a.z * 22.0, 21.0);
        float wobble = 0.22 + 0.03 * cycle;
        pos = origin + vec3(wobble * sin(t * 2.1 + a.y * 40.0 + cycle * 0.9),
                            cycle,
                            wobble * cos(t * 1.8 + a.x * 40.0 + cycle * 0.7));
        float d = distance(frame.eye.xyz, pos);
        float lifeFade = smoothstep(0.0, 0.9, cycle) * (1.0 - smoothstep(16.0, 21.0, cycle));
        // Keep bubbles subtle and intermittent, fading cleanly at distance.
        opacity = 0.58 * lifeFade * smoothstep(0.6, 1.8, d) * (1.0 - smoothstep(14.0, 30.0, d));
        size = (0.003 + 0.006 * a.y * a.y) * (1.0 + 0.025 * cycle);
    }

    kindOpacity = vec2(kind, opacity);
    gl_Position = frame.viewProj * vec4(pos, 1.0);
    gl_Position.xy += uv * size;
}
