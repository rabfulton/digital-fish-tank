#version 450
// One-time bake of exact tent-filtered static hull shadows onto the seabed.
// R stores radius-4 shade (Medium/High), G stores radius-2 shade (Low).
#include "shipwreck_frame.glsl"
#include "shipwreck_water.glsl"

layout(location = 0) in float receiverZ;
layout(location = 0) out vec2 outShade;

void main() {
    vec2 size = vec2(textureSize(hullDepth, 0));
    vec2 uv = gl_FragCoord.xy / size;
    vec2 clipXY = uv * 2.0 - 1.0;
    float edge = max(abs(clipXY.x), abs(clipXY.y));
    if (edge >= 1.0) {
        outShade = vec2(0.0);
        return;
    }
    ivec2 tile = wreckShadowTile(uv);
    float minHullD = texelFetch(hullMinDepth, tile, 0).r;
    if (receiverZ <= minHullD + (0.028 / 32.0)) {
        outShade = vec2(0.0);
        return;
    }
    vec2 invSize = 1.0 / size;
    vec2 f = fract(uv * size - 0.5);
    float shade4 = 0.0, shade2 = 0.0;
    for (int y = -3; y < 4; y += 2) {
        for (int x = -3; x < 4; x += 2) {
            vec2 offset = vec2(x, y);
            vec4 hull = wreckOcclusion(receiverZ, textureGather(hullDepth, uv + offset * invSize));
            vec2 a4 = 4.0 - abs(offset - f);
            vec2 b4 = 4.0 - abs(offset + 1.0 - f);
            shade4 += dot(hull, vec4(a4.x, b4.x, b4.x, a4.x) * vec4(b4.y, b4.y, a4.y, a4.y));
            if (x >= -1 && x < 2 && y >= -1 && y < 2) {
                vec2 a2 = 2.0 - abs(offset - f);
                vec2 b2 = 2.0 - abs(offset + 1.0 - f);
                shade2 += dot(hull, vec4(a2.x, b2.x, b2.x, a2.x) * vec4(b2.y, b2.y, a2.y, a2.y));
            }
        }
    }
    float edgeFade = 1.0 - smoothstep(0.90, 1.0, edge);
    outShade = vec2(0.80 * shade4 / 256.0, 0.80 * shade2 / 16.0) * edgeFade;
}
