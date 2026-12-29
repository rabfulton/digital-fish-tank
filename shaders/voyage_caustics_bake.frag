#version 450
// Live-animated 16x16-cell tileable Voronoi caustics for Open Voyage Low/Medium.
// Period 16 divides kPeriod (4096) and matches every warp/pool harmonic exactly.
#include "voyage_frame.glsl"

layout(location = 0) in vec2 uv;
layout(location = 0) out float outCaustic;

float causticLayer16(vec2 p, float t) {
    vec2 i = floor(p), f = fract(p);
    vec2 nearest = vec2(8.0);
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            vec2 g = vec2(x, y);
            vec2 cell = i + g;
            cell -= 16.0 * floor(cell * (1.0 / 16.0));
            vec2 h = fract(sin(vec2(dot(cell, vec2(127.1, 311.7)), dot(cell, vec2(269.5, 183.3)))) * 43758.5453);
            vec2 o = g + 0.5 + 0.38 * sin(t + 6.2831 * h) - f;
            float d = dot(o, o);
            nearest = vec2(min(nearest.x, d), min(nearest.y, max(nearest.x, d)));
        }
    return nearest.y - nearest.x;
}

void main() {
    float t = frame.eye.w;
    vec2 p = uv * 16.0;
    vec2 q = p + 0.12 * sin(p.yx * 3.14159265 + t * 0.63)
               + 0.042 * cos(p * 6.2831853 + p.yx * 9.424778 - t * 0.85);
    float edge = causticLayer16(q, t * 0.84);
    float pool = sin(p.x * 1.5707963 + sin(p.y * 3.14159265 + t * 0.45) - t * 0.57);
    outCaustic = 0.95 * exp(-12.0 * edge) + 0.49 * pool - 0.15;
}
