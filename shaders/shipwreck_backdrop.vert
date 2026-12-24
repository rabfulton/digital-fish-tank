#version 450
#include "shipwreck_frame.glsl"
layout(location = 0) out vec3 ray;
void main() {
    vec2 p = vec2((gl_VertexIndex & 1) * 4 - 1, (gl_VertexIndex & 2) * 2 - 1);
    gl_Position = vec4(p, 1.0, 1.0);
    vec4 farPoint = inverse(frame.viewProj) * vec4(p, 1.0, 1.0);
    ray = farPoint.xyz / farPoint.w - frame.eye.xyz;
}
