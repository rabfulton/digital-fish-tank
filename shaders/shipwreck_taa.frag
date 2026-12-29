#version 450
layout(set = 0, binding = 3) uniform sampler2D depthTex;
float fetchDepth(ivec2 p) {
    return texelFetch(depthTex, p, 0).r;
}
#include "shipwreck_taa.glsl"
