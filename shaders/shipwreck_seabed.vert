#version 450
#include "shipwreck_frame.glsl"

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inBed;
layout(location = 0) out vec3 worldPos;
layout(location = 1) out vec3 worldNormal;
layout(location = 2) out vec2 bed;

void main() {
    worldPos = inPosition;
    worldNormal = inNormal;
    bed = inBed;
    gl_Position = frame.viewProj * vec4(worldPos, 1.0);
}
