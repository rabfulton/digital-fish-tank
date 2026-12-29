#version 450
// Live-animated 16x16-cell (38.1m x 38.1m) tileable Voronoi caustics for Shipwreck Low/Medium.
#include "shipwreck_frame.glsl"
#include "shipwreck_water.glsl"

layout(location = 0) in vec2 uv;
layout(location = 0) out vec2 outCaustic;

float wreckCausticLayer16(vec2 p, float t) {
    vec2 i = floor(p), f = fract(p);
    vec2 nearest = vec2(8.0);
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            vec2 g = vec2(x, y);
            vec2 cell = i + g;
            cell -= 16.0 * floor(cell * (1.0 / 16.0));
            vec2 h = fract(sin(vec2(dot(cell, vec2(127.1, 311.7)), dot(cell, vec2(269.5, 183.3)))) * 43758.5453);
            vec2 o = g + 0.5 + 0.36 * sin(t + 6.283185 * h) - f;
            float d = dot(o, o);
            nearest = vec2(min(nearest.x, d), min(nearest.y, max(nearest.x, d)));
        }
    return nearest.y - nearest.x;
}

void main() {
    float t = frame.eye.w;
    vec2 p = uv * 16.0;
    // Harmonics snapped to multiples of 2*pi/16 so the 38.1m tile wraps seamlessly.
    vec2 q = p + 0.14 * sin(p.yx * 2.3561945 + t * 0.48)
               + 0.05 * cos(p * 4.3196899 - p.yx * 6.2831853 - t * 0.62);
    float edge = wreckCausticLayer16(q, t * 0.58);
    float pool = sin(p.x * 1.1780972 + sin(p.y * 1.9634954 + t * 0.32) - t * 0.41);
    outCaustic.r = 0.85 * exp(-10.5 * edge) + 0.32 * pool - 0.10;

    // Share this draw with a low-resolution, camera-aligned shaft volume.
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    int slice = (pixel.y / 64) * 4 + pixel.x / 64;
    vec2 ndc = vec2(pixel % 64) * (2.0 / 63.0) - 1.0;
    vec4 point = frame.invViewProj * vec4(ndc, 1.0, 1.0);
    vec3 ray = normalize(point.xyz - frame.eye.xyz * point.w);
    outCaustic.g = wreckShaftIntensity(wreckWater(t), frame.eye.xyz, ray, float(slice) * (36.0 / 15.0));
}
