#version 450
#include "voyage_frame.glsl"
#include "voyage_water.glsl"
layout(location=0) in vec3 ray;
layout(location=0) out vec4 color;
void main() {
    Water w = defaultWater(frame.eye.w, frame.origin.xy);
    color = vec4(waterBackdrop(w, normalize(ray), frame.eye.y) * frame.origin.z, 1);
}
