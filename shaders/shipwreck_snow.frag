#version 450
#include "shipwreck_frame.glsl"
layout(location = 0) in vec2 uv;
layout(location = 1) in vec2 kindOpacity;
layout(location = 0) out vec4 color;

void main() {
    float r2 = dot(uv, uv);
    if (r2 > 1.0) discard;
    float r = sqrt(r2);
    float kind = kindOpacity.x;
    float opacity = kindOpacity.y;
    if (kind > 0.5) {
        // Crisp silver-cyan bubble rim with tiny upper specular glint.
        float rim = smoothstep(0.35, 0.88, r) * (1.0 - smoothstep(0.88, 1.0, r));
        float glint = exp(-dot(uv - vec2(-0.28, -0.32), uv - vec2(-0.28, -0.32)) * 18.0);
        float a = opacity * (0.22 * (1.0 - r2) + 0.75 * rim + 0.9 * glint);
        vec3 col = mix(vec3(0.32, 0.68, 0.88), vec3(0.85, 0.96, 1.0), glint);
        color = vec4(col * frame.params.x, a);
    } else {
        float soft = exp(-r2 * 4.2);
        vec3 tint = kind < -0.5 ? vec3(0.21, 0.31, 0.30) : vec3(0.24, 0.48, 0.62);
        color = vec4(tint * frame.params.x, opacity * soft);
    }
}
