#version 450
// Instanced 11-bone GPU-skinned Blacktip Reef Shark vertex shader.
// Renders all hero patrol sharks + high distant wheeling silhouettes in one draw call.
layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec4 inTangent;
layout(location = 3) in vec2 inUV;
layout(location = 4) in uvec4 inJoints;
layout(location = 5) in vec4 inWeights;

#include "shipwreck_frame.glsl"

struct SharkGpu {
    mat4 model;
    vec4 meta;      // x tint (0..1), y distant flag, z length, w speed
    mat4 joints[12];
};
layout(std430, set = 0, binding = 1) readonly buffer SharkBuffer {
    SharkGpu sharks[];
};

layout(location = 0) out vec3 worldPos;
layout(location = 1) out vec3 worldNormal;
layout(location = 2) out vec4 worldTangent;
layout(location = 3) out vec2 uv;
layout(location = 4) out vec4 restMeta; // xyz rest bind pose, w tint

layout(constant_id = 0) const bool shadowPass = false;

void main() {
    // Index the storage buffer directly. Copying a SharkGpu into a local
    // materializes the entire joint array for every vertex in both passes.
    int id = gl_InstanceIndex;
    mat4 skin = sharks[id].joints[inJoints.x] * inWeights.x +
                sharks[id].joints[inJoints.y] * inWeights.y +
                sharks[id].joints[inJoints.z] * inWeights.z +
                sharks[id].joints[inJoints.w] * inWeights.w;
    mat4 m = sharks[id].model * skin;
    vec4 p = m * vec4(inPosition, 1.0);
    // Model matrix includes uniform shark length scaling -> normalize after mat3(m).
    mat3 r = mat3(m);
    worldPos = p.xyz;
    worldNormal = normalize(r * inNormal);
    worldTangent = vec4(normalize(r * inTangent.xyz), inTangent.w);
    uv = inUV;
    restMeta = vec4(inPosition, sharks[id].meta.x);
    gl_Position = shadowPass ? vec4(wreckSunProjection(worldPos), 1.0) : frame.viewProj * p;
}
