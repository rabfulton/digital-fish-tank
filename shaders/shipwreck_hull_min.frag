#version 450
// One-time reduction of the static hull shadow map into 64 x 40 tiles (32 x 32 texels each),
// expanded by a 5-texel border so radius-2 and radius-4 kernels can conservatively early-out.
layout(set = 0, binding = 7) uniform sampler2D hullDepth;
layout(location = 0) out float outMinDepth;

void main() {
    vec2 size = vec2(textureSize(hullDepth, 0));
    vec2 invSize = 1.0 / size;
    ivec2 base = ivec2(gl_FragCoord.xy) * 32;
    float minD = 1.0;
    for (int dy = -5; dy <= 35; dy += 2) {
        for (int dx = -5; dx <= 35; dx += 2) {
            vec2 uv = (vec2(base + ivec2(dx, dy)) + 1.0) * invSize;
            vec4 g = textureGather(hullDepth, uv);
            minD = min(minD, min(min(g.x, g.y), min(g.z, g.w)));
        }
    }
    outMinDepth = minD;
}
