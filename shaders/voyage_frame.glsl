// Mirrors Renderer::Impl::VoyageUniforms (std140).
layout(set = 0, binding = 0) uniform Frame {
    mat4 viewProj;
    mat4 model;
    mat4 joints[12];
    vec4 eye;    // xyz in local metres, w simulation time
    vec4 origin; // wrapped XZ, exposure, reserved
    vec4 reef;   // top-down relief centre XZ, reciprocal width, fast lighting texel size (0 on High)
} frame;
