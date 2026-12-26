// Mirrors Renderer::Impl::WreckUniforms and SharkGpu (std140/std430).
layout(set = 0, binding = 0) uniform WreckFrame {
    mat4 viewProj;
    vec4 eye;            // xyz in world metres, w simulation time
    vec4 params;         // x exposure, y quality, z focal length in pixels, w sharkCount
    vec4 waterTint;      // rgb subtle palette tint, w reserved
} frame;

// Project along the refracted sun onto a fixed 64 x 40 m patch of sand.
// The stored depth is linear in height, from 28 m down to -4 m.
const vec3 wreckSunDirection = normalize(vec3(0.50, 0.86, -0.34));
vec3 wreckSunProjection(vec3 p) {
    vec2 sand = p.xz - p.y * wreckSunDirection.xz / wreckSunDirection.y;
    return vec3(sand / vec2(32.0, 20.0), (28.0 - p.y) / 32.0);
}
