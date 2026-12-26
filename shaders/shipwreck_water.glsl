// Shared deep Red Sea underwater light transport for the Shipwreck biome.
// Used by backdrop, hull, seabed, sharks, sheltering fish and snow/bubbles so
// every surface fades seamlessly into the exact same deep blue water column.
// World coordinates in metres (+Y up), seabed at Y ~ 0, surface at Y = 26m.
#ifndef SHIPWRECK_WATER_GLSL
#define SHIPWRECK_WATER_GLSL

struct WreckWater {
    vec3 sigmaT;    // Beer-Lambert extinction per metre (red >> green > blue)
    vec3 inscatter; // deep Red Sea horizontal water colour
    vec3 sunDir;    // direction TOWARD refracted sun (+Y up)
    vec3 sunColor;  // irradiance just under the surface
    float surfaceY; // world Y of the sea surface
    float time;
};

WreckWater wreckWater(float time) {
    WreckWater w;
    // Deep ~30m Red Sea drop-off: moody abyssal navy-indigo column with a dramatic
    // raking 3/4 key sun angle that sculpts hull ribs, plating, winches & coamings!
    w.sigmaT = vec3(0.092, 0.047, 0.038);
    w.inscatter = vec3(0.0009, 0.036, 0.128);
    w.sunDir = wreckSunDirection;
    w.sunColor = vec3(5.2, 3.85, 3.20);
    w.surfaceY = 29.0;
    w.time = time;
    return w;
}

vec3 wreckSunAt(WreckWater w, float y) {
    float path = max(w.surfaceY - y, 0.0) / max(w.sunDir.y, 0.25);
    return w.sunColor * exp(-w.sigmaT * path);
}

// Smooth 2D Voronoi-gap deep-water caustics (slower and broader than shallow reef).
float wreckCausticLayer(vec2 p, float t) {
    vec2 i = floor(p), f = fract(p);
    vec2 nearest = vec2(8.0);
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            vec2 g = vec2(x, y);
            vec2 cell = i + g;
            vec2 h = fract(sin(vec2(dot(cell, vec2(127.1, 311.7)), dot(cell, vec2(269.5, 183.3)))) * 43758.5453);
            vec2 o = g + 0.5 + 0.36 * sin(t + 6.283185 * h) - f;
            float d = dot(o, o);
            nearest = vec2(min(nearest.x, d), min(nearest.y, max(nearest.x, d)));
        }
    return nearest.y - nearest.x;
}

float wreckCaustics(WreckWater w, vec3 worldPos) {
    vec2 p = (worldPos.xz + w.sunDir.xz / w.sunDir.y * (w.surfaceY - worldPos.y)) * 0.42;
    vec2 q = p + 0.14 * sin(p.yx * 2.4 + w.time * 0.48)
               + 0.05 * cos(p * 4.5 - p.yx * 6.2 - w.time * 0.62);
    float edge = wreckCausticLayer(q, w.time * 0.58);
    float pool = sin(p.x * 1.3 + sin(p.y * 2.1 + w.time * 0.32) - w.time * 0.41);
    // Stronger on the high masts & bridge (y=8..15m), softer down on the sand (y=0m).
    float fade = exp(-0.058 * max(w.surfaceY - worldPos.y, 0.0));
    return (0.85 * exp(-10.5 * edge) + 0.32 * pool - 0.10) * fade;
}

vec3 wreckWaterColumn(WreckWater w, vec3 v, float eyeDepth) {
    // Brooding abyssal navy below, luminous sapphire-cyan rising toward Snell's window.
    vec3 deep = vec3(0.0002, 0.009, 0.034);
    vec3 mid = w.inscatter;
    vec3 c = mix(deep, mid, smoothstep(-0.72, 0.20, v.y));
    c += vec3(0.003, 0.048, 0.092) * smoothstep(0.04, 0.78, v.y);
    float sun = max(0.0, dot(v, w.sunDir));
    c += vec3(0.032, 0.145, 0.205) * pow(sun, 6.0);
    c *= exp(-0.034 * eyeDepth);
    if (v.y < -0.22)
        return c;
    vec3 upper = vec3(0.0006, 0.042, 0.135) * mix(0.45, 1.0, smoothstep(0.0, 0.48, v.y));
    return mix(c, upper, smoothstep(-0.22, 0.18, v.y)) + vec3(0.050, 0.095, 0.180) * pow(sun, 11.0);
}

// The same slowly moving pools of light modulate the water and the
// surfaces below it. Only the direct component receives this variation.
float wreckBeam(WreckWater w, vec3 p) {
    vec2 proj = p.xz + w.sunDir.xz / w.sunDir.y * (w.surfaceY - p.y);
    float s1 = sin(proj.x * 0.34 + proj.y * 0.17 + w.time * 0.24);
    float s2 = sin(proj.x * 0.67 - proj.y * 0.49 - w.time * 0.19 + 1.4);
    return pow(smoothstep(0.24, 0.96, 0.50 + 0.32 * s1 + 0.26 * s2), 1.65);
}

vec3 wreckDirectSun(WreckWater w, vec3 pos) {
    return wreckSunAt(w, pos.y) * (0.97 + 0.15 * wreckBeam(w, pos));
}

vec3 wreckShaftScatter(WreckWater w, vec3 eye, vec3 v, float dist) {
    float sunAlign = max(0.0, dot(v, w.sunDir));
    float forward = 0.24 + 0.96 * pow(sunAlign, 2.8);
    vec3 accum = vec3(0.0);
    float march = min(dist, 36.0);
    for (int i = 0; i < 6; ++i) {
        float t = march * (float(i) + 0.5) / 6.0;
        vec3 p = eye + v * t;
        float beam = wreckBeam(w, p);
        float depthFade = exp(-0.058 * max(w.surfaceY - p.y, 0.0));
        accum += vec3(0.014, 0.068, 0.118) * beam * depthFade * (march * 0.010);
    }
    return accum * forward;
}

vec3 wreckFog(WreckWater w, vec3 surface, vec3 eye, vec3 worldPos) {
    vec3 d = worldPos - eye;
    float dist = length(d);
    vec3 v = d / max(dist, 1e-4);
    float horizon = 1.0 - smoothstep(42.0, 78.0, dist);
    // Integrate an exponentially thinning layer of silt along the sightline.
    // Use the midpoint limit for nearly horizontal rays.
    vec2 height = max(vec2(eye.y, worldPos.y), vec2(0.0)) * 0.48;
    vec2 density = exp(-height);
    float dy = height.y - height.x;
    float silt = abs(dy) < 0.01 ? 0.5 * (density.x + density.y) : (density.x - density.y) / dy;
    vec3 extinction = w.sigmaT + silt * vec3(0.012, 0.010, 0.008);
    vec3 T = exp(-extinction * dist) * horizon;
    vec3 col = surface * T + wreckWaterColumn(w, v, max(0.0, w.surfaceY - eye.y)) * (1.0 - T);
    // Converge shaft scatter smoothly to the exact backdrop coefficient (1.15) at the horizon so
    // the seabed dissolves seamlessly into the deep water column with zero visible edge!
    float shaftGain = mix(1.15, 0.68, T.b);
    col += wreckShaftScatter(w, eye, v, dist) * shaftGain;
    return col;
}

vec3 wreckAmbient(WreckWater w, vec3 n, float y) {
    vec3 sky = w.inscatter * 0.61 + 0.105 * wreckSunAt(w, y);
    vec3 sandBounce = vec3(0.24, 0.30, 0.28) * 0.16 * wreckSunAt(w, 0.0) * exp(-0.09 * max(y, 0.0));
    return mix(sandBounce, sky, 0.5 + 0.5 * n.y);
}

layout(set = 0, binding = 7) uniform sampler2D hullDepth;
layout(set = 0, binding = 8) uniform sampler2D sharkDepth;

vec4 wreckOcclusion(float receiver, vec4 depth) {
    vec4 gap = (receiver - depth) * 32.0;
    return smoothstep(0.028, 0.092, gap) / (1.0 + 0.105 * max(gap, 0.0));
}

// A tent filter over 4x4 samples on steel and 8x8 on the sand. Compare each height separately so
// thin lines cast partial shadows. Scattered light fills in distant shadows.
float wreckVisibility(vec3 pos, vec3 normal, int radius) {
    vec3 clip = wreckSunProjection(pos + normal * 0.032);
    float edge = max(abs(clip.x), abs(clip.y));
    if (edge >= 1.0) return 1.0;
    vec2 uv = clip.xy * 0.5 + 0.5;
    vec2 size = vec2(textureSize(hullDepth, 0));
    vec2 f = fract(uv * size - 0.5);
    float shade = 0.0;
    float r = float(radius);
    for (int y = 1 - radius; y < radius; y += 2) {
        for (int x = 1 - radius; x < radius; x += 2) {
            vec2 offset = vec2(x, y);
            // Apply distance falloff before combining each pair of samples.
            // A high shark must never replace a stronger shadow from steel below.
            vec2 tap = uv + offset / size;
            vec4 hull = wreckOcclusion(clip.z, textureGather(hullDepth, tap));
            vec4 shark = wreckOcclusion(clip.z, textureGather(sharkDepth, tap));
            vec4 occlusion = max(hull, shark);
            vec2 a = r - abs(offset - f);
            vec2 b = r - abs(offset + 1.0 - f);
            // Gather order: lower left, lower right, upper right, upper left.
            shade += dot(occlusion, vec4(a.x, b.x, b.x, a.x) * vec4(b.y, b.y, a.y, a.y));
        }
    }
    return 1.0 - 0.80 * shade / (r * r * r * r) * (1.0 - smoothstep(0.90, 1.0, edge));
}

// Simple 3D hash noise for world-space hull weathering, corrosion & seabed grit.
// Adjacent cells must hash their shared corners identically. Reordering
// the floating-point operations leaves bright lines in the bump gradients.
precise float wreckHash3(vec3 p) {
    p = fract(p * vec3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yxz + 33.33);
    return fract((p.x + p.y) * p.z);
}
float wreckNoise3(vec3 p) {
    vec3 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float n000 = wreckHash3(i + vec3(0, 0, 0));
    float n100 = wreckHash3(i + vec3(1, 0, 0));
    float n010 = wreckHash3(i + vec3(0, 1, 0));
    float n110 = wreckHash3(i + vec3(1, 1, 0));
    float n001 = wreckHash3(i + vec3(0, 0, 1));
    float n101 = wreckHash3(i + vec3(1, 0, 1));
    float n011 = wreckHash3(i + vec3(0, 1, 1));
    float n111 = wreckHash3(i + vec3(1, 1, 1));
    return mix(mix(mix(n000, n100, f.x), mix(n010, n110, f.x), f.y),
               mix(mix(n001, n101, f.x), mix(n011, n111, f.x), f.y), f.z) * 2.0 - 1.0;
}
#endif
