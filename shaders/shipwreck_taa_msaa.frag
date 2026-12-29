#version 450
layout(constant_id = 0) const int msaaSamples = 4;
layout(set = 0, binding = 3) uniform sampler2DMS depthTex;
float fetchDepth(ivec2 p) {
    float d = texelFetch(depthTex, p, 0).r;
    for (int s = 1; s < msaaSamples; ++s)
        d = min(d, texelFetch(depthTex, p, s).r);
    return d;
}
#include "shipwreck_taa.glsl"
