#version 450
#include "voyage_frame.glsl"
layout(location=0) in vec3 inPos;
layout(location=1) in vec3 inSurface;
layout(location=2) in vec3 inNormal;
layout(location=0) out vec3 pos;
layout(location=1) out vec3 surface; // metres above ground, colour seed, layer type
layout(location=2) out vec3 normal;
layout(push_constant) uniform Pass { float overhead; } pass;

void main() {
    pos = inPos;
    surface = inSurface;
    normal = inNormal;
    if (pass.overhead > .5)
        gl_Position = vec4((pos.xz-frame.reef.xy)*frame.reef.z*2., .5-pos.y*.08, 1.);
    else
        gl_Position = frame.viewProj * vec4(pos,1.);
}
