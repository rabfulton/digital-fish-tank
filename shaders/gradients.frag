#version 450
#extension GL_GOOGLE_include_directive : require
#define BAKE_GRADIENTS
#include "gradients.glsl"
layout(location=0) in vec2 uv;
layout(location=0) out vec2 gradient;
void main(){
    gradient=grad2(floor(gl_FragCoord.xy)-256.);
}
