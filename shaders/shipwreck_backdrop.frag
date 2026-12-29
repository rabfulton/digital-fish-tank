#version 450
#include "shipwreck_frame.glsl"
#include "shipwreck_water.glsl"
layout(set = 0, binding = 6) uniform sampler2D waves;
layout(location = 0) in vec3 ray;
layout(location = 0) out vec4 color;

vec4 waveBand(vec2 p, mat2 dp, vec2 k, float travel) {
    mat2 basis = mat2(k.x, -k.y, k.y, k.x);
    vec2 uv = (basis * p - vec2(travel * length(k), 0.0)) / 256.0;
    vec4 wave = (textureGrad(waves, uv, basis * dp[0], basis * dp[1]) * 255.0 - 128.0) * (3.5 / 127.0);
    wave.xy = wave.xy * basis / length(k);
    return wave;
}

vec3 surfaceLight(WreckWater w, vec3 v, float depth) {
    float elevation = max(0.14, v.y);
    vec2 slope = v.xz / elevation;
    vec2 p = frame.eye.xz + slope * depth;
    mat2 dp = mat2(dFdx(p), dFdy(p)) / 256.0;
    vec3 water = wreckWaterColumn(w, v, depth);
    // Volumetric sun shafts visible even looking horizontally / slightly down across the wreck.
    water += wreckShaftScatter(w, frame.eye.xyz, v, 36.0) * 1.15;
    if (v.y < 0.08)
        return water;

    float t = w.time;
    float sun = max(0.0, dot(v, w.sunDir));
    float s2 = sun * sun, s4 = s2 * s2, s8 = s4 * s4;
    float glow = s8 * s2;

    vec4 swell = waveBand(p, dp, vec2(3.0, 1.0), 0.54 * t);
    p += slope * (0.040 * swell.z) + swell.xy * 0.042;
    vec4 chop = waveBand(p, dp, vec2(6.0, 5.0), 0.38 * t);
    p += slope * (0.016 * chop.z) + chop.xy * 0.020;
    vec4 wave = waveBand(p, dp, vec2(12.0, 3.0), 0.28 * t);
    vec4 ripple = waveBand(p + 0.008 * wave.xy, dp, vec2(23.0, 17.0), 0.21 * t);
    vec4 crossSea = waveBand(p + 0.009 * ripple.xy, dp, vec2(-31.0, 43.0), 0.19 * t);
    vec2 g = 0.036 * swell.xy + 0.044 * chop.xy + 0.038 * wave.xy + 0.026 * ripple.xy + 0.024 * crossSea.xy;

    vec3 n = normalize(vec3(-g.x, 1.0, -g.y));
    float mu = dot(n, v) - 0.05 * (1.0 - s4 * s2 * sun);
    float sky = smoothstep(0.625, 0.680, mu);
    float skyCos = sqrt(max(0.0, 1.0 - 1.777 * (1.0 - mu * mu)));
    float alignment = max(0.0, dot(normalize(v + vec3(g.x, 0.0, g.y) * 0.52), w.sunDir));
    float a2 = alignment * alignment, a4 = a2 * a2, a8 = a4 * a4;
    float highlight = a8 * a8 * a2;
    vec3 skyColor = vec3(0.48, 0.92, 1.48) + vec3(1.55, 1.95, 2.25) * highlight;
    float crest = 0.22 * swell.w + 0.28 * chop.w + 0.24 * wave.w + 0.20 * ripple.w;
    float haze = smoothstep(0.20, 0.80, v.y);
    float transmission = exp(-0.085 * max(depth / elevation - 14.0, 0.0));
    vec3 light = (0.68 + 0.30 * skyCos + 0.16 * crest + 0.03 * crossSea.w) * skyColor * sky;
    light += vec3(0.36, 0.68, 1.05) * exp(-abs(mu - 0.668) * 58.0) * (0.68 + 0.34 * crest);

    float scatter = 0.45 + 0.10 * swell.w + 0.07 * chop.w + 0.10 * wave.w;
    water += vec3(0.08, 0.16, 0.27) * scatter * (0.12 + 0.88 * glow) * haze;
    water += vec3(0.26, 0.42, 0.58) * smoothstep(0.68, 0.90, v.y) * (s8 * s4);

    // Converging god-rays radiating from the sun through the deep Red Sea water column.
    vec3 side = cross(w.sunDir, vec3(0.0, 1.0, 0.0));
    float angle = atan(dot(v, normalize(side)), dot(v, normalize(cross(side, w.sunDir))));
    float shaft = textureLod(waves, vec2(angle * 0.24 + 0.0012 * t, 0.51 - 0.003 * t), 2.0).b - 0.5;
    float beam = textureLod(waves, vec2(angle * 0.88 - 0.0035 * t, 0.27 + 0.003 * t), 2.0).b - 0.5;
    float volume = pow(sun, 6.5) * smoothstep(0.06, 0.58, v.y);
    water += vec3(0.055, 0.115, 0.195) * volume * (1.0 + 1.7 * shaft + 1.2 * beam + 0.38 * scatter);
    return water + light * transmission * smoothstep(0.24, 0.50, v.y);
}

void main() {
    vec3 v = normalize(ray);
    WreckWater w = wreckWater(frame.eye.w);
    float depth = max(0.01, w.surfaceY - frame.eye.y);
    color = vec4(surfaceLight(w, v, depth) * frame.params.x, 1.0);
}
