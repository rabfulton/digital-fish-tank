#version 450
// MV Hebat Allah sunken freighter vertex shader (48-byte WreckVertex: ao, skirt, growth, material).
layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUV;
layout(location = 3) in float inAO;
layout(location = 4) in float inSkirt;
layout(location = 5) in float inGrowth;
layout(location = 6) in float inMaterial;

#include "shipwreck_frame.glsl"

layout(location = 0) out vec3 worldPos;
layout(location = 1) out vec3 worldNormal;
layout(location = 2) out vec2 uv;
layout(location = 3) out vec4 meta; // x=ao, y=skirt, z=growth, w=material

layout(constant_id = 0) const bool shadowPass = false;

void main() {
    worldPos = inPosition;
    worldNormal = normalize(inNormal);
    uv = inUV;
    meta = vec4(inAO, inSkirt, inGrowth, inMaterial);
    gl_Position = shadowPass ? vec4(wreckSunProjection(worldPos), 1.0) : frame.viewProj * vec4(inPosition, 1.0);
}
