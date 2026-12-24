// Mirrors Renderer::Impl::WreckUniforms and SharkGpu (std140/std430).
layout(set = 0, binding = 0) uniform WreckFrame {
    mat4 viewProj;
    vec4 eye;            // xyz in world metres, w simulation time
    vec4 params;         // x exposure, y quality, z unused, w sharkCount
    vec4 waterTint;      // rgb subtle palette tint, w reserved
    vec4 sharkShadow[8]; // xyz hero shark pos, w shark length
} frame;
