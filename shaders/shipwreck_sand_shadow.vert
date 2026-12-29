#version 450
// One-time sun-space projection of the static seabed mesh to bake static hull shadows.
#include "shipwreck_frame.glsl"

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inBed;
layout(location = 0) out float receiverZ;

void main() {
    vec3 clip = wreckSunProjection(inPosition + inNormal * 0.032);
    receiverZ = clip.z;
    gl_Position = vec4(clip.xy, 0.0, 1.0);
}
