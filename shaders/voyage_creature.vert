#version 450
// Open Voyage hero creature: GPU linear-blend skinning, glTF-style vertex.
// Vertex stream produced by tools/pack_voyage_creature.py (see OPEN_VOYAGE_PLAN.md).
layout(location = 0) in vec3 inPosition;   // mesh units, bind pose
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec4 inTangent;    // xyz tangent, w bitangent sign
layout(location = 3) in vec2 inUV;
layout(location = 4) in uvec4 inJoints;    // R8G8B8A8_UINT
layout(location = 5) in vec4 inWeights;    // R8G8B8A8_UNORM, sums to 1

#include "voyage_frame.glsl"

layout(location = 0) out vec3 worldPos;
layout(location = 1) out vec3 worldNormal;
layout(location = 2) out vec4 worldTangent;
layout(location = 3) out vec2 uv;
layout(location = 4) out vec4 rest; // bind position and shell weight

void main() {
    mat4 skin = frame.joints[inJoints.x] * inWeights.x + frame.joints[inJoints.y] * inWeights.y +
                frame.joints[inJoints.z] * inWeights.z + frame.joints[inJoints.w] * inWeights.w;
    mat4 m = frame.model * skin;
    vec4 p = m * vec4(inPosition, 1.0);
    // Skinning matrices are rigid (+ uniform model scale), so mat3(m) is fine for normals.
    mat3 r = mat3(m);
    worldPos = p.xyz;
    worldNormal = normalize(r * inNormal);
    worldTangent = vec4(normalize(r * inTangent.xyz), inTangent.w);
    uv = inUV;
    // Joint 1 holds the body. Blend into the soft neck and flipper roots.
    rest = vec4(inPosition, dot(inWeights, vec4(equal(inJoints, uvec4(1)))));
    gl_Position = frame.viewProj * p;
}
