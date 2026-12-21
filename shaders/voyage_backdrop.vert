#version 450
#include "voyage_frame.glsl"
layout(location=0) out vec3 ray;
void main() {
    vec2 corner = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2) * 2.0 - 1.0;
    gl_Position = vec4(corner, 0.0, 1.0);
    vec4 world = inverse(frame.viewProj) * vec4(corner, .95, 1);
    ray = world.xyz / world.w - frame.eye.xyz;
}
