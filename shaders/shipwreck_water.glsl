// Shared deep Red Sea underwater light transport for the Shipwreck biome.
// Used by backdrop, hull, seabed, sharks, sheltering fish and snow/bubbles so
// every surface fades seamlessly into the exact same deep blue water column.
// World coordinates in metres (+Y up), seabed at Y ~ 0, surface at Y = 26m.
#ifndef SHIPWRECK_WATER_GLSL
#define SHIPWRECK_WATER_GLSL

layout(set = 0, binding = 11) uniform sampler2D wreckCausticMap;
layout(set = 0, binding = 12) uniform sampler3D wreckNoise3D;
layout(constant_id = 1) const bool fastShading = false;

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
    float fade = exp(-0.058 * max(w.surfaceY - worldPos.y, 0.0));
    if (fastShading)
        return textureLod(wreckCausticMap, p * (1.0 / 16.0), 0.0).r * fade;
    vec2 q = p + 0.14 * sin(p.yx * 2.4 + w.time * 0.48)
               + 0.05 * cos(p * 4.5 - p.yx * 6.2 - w.time * 0.62);
    float edge = wreckCausticLayer(q, w.time * 0.58);
    float pool = sin(p.x * 1.3 + sin(p.y * 2.1 + w.time * 0.32) - w.time * 0.41);
    return (0.85 * exp(-10.5 * edge) + 0.32 * pool - 0.10) * fade;
}

vec3 wreckWaterColumn(WreckWater w, vec3 v, float eyeDepth) {
    // Brooding abyssal navy below, luminous sapphire-cyan rising toward Snell's window.
    vec3 deep = vec3(0.0002, 0.009, 0.034);
    vec3 mid = w.inscatter;
    vec3 c = mix(deep, mid, smoothstep(-0.72, 0.20, v.y));
    c += vec3(0.003, 0.048, 0.092) * smoothstep(0.04, 0.78, v.y);
    float sun = max(0.0, dot(v, w.sunDir));
    float s2 = sun * sun, s6 = s2 * s2 * s2;
    c += vec3(0.032, 0.145, 0.205) * s6;
    c *= exp(-0.034 * eyeDepth);
    if (v.y < -0.22)
        return c;
    vec3 upper = vec3(0.0006, 0.042, 0.135) * mix(0.45, 1.0, smoothstep(0.0, 0.48, v.y));
    return mix(c, upper, smoothstep(-0.22, 0.18, v.y)) + vec3(0.050, 0.095, 0.180) * (s6 * s2 * s2 * sun);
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

float wreckShaftIntensity(WreckWater w, vec3 eye, vec3 v, float dist) {
    float sunAlign = max(0.0, dot(v, w.sunDir));
    float forward = 0.24 + 0.96 * pow(sunAlign, 2.8);
    float march = min(dist, 36.0);
    const int steps = fastShading ? 4 : 6;
    float dt = march * (1.0 / float(steps));
    vec2 sunRatio = w.sunDir.xz / w.sunDir.y;
    vec2 proj0 = eye.xz + sunRatio * (w.surfaceY - eye.y);
    vec2 dProj = (v.xz - sunRatio * v.y) * dt;
    vec2 p0 = proj0 + 0.5 * dProj;

    float a1 = p0.x * 0.34 + p0.y * 0.17 + w.time * 0.24;
    float da1 = dProj.x * 0.34 + dProj.y * 0.17;
    float a2 = p0.x * 0.67 - p0.y * 0.49 - w.time * 0.19 + 1.4;
    float da2 = dProj.x * 0.67 - dProj.y * 0.49;

    float s1 = sin(a1), c1 = cos(a1), ds1 = sin(da1), dc1 = cos(da1);
    float s2 = sin(a2), c2 = cos(a2), ds2 = sin(da2), dc2 = cos(da2);

    float y0 = eye.y + 0.5 * v.y * dt;
    float fade = exp(-0.058 * (w.surfaceY - y0));
    float dfade = exp(0.058 * v.y * dt);

    float sum = 0.0;
    for (int i = 0; i < steps; ++i) {
        float u = smoothstep(0.24, 0.96, 0.50 + 0.32 * s1 + 0.26 * s2);
        if (u > 0.0) {
            float b = fastShading ? (u * sqrt(u) * (0.85 + 0.15 * u)) : pow(u, 1.65);
            sum += b * min(fade, 1.0);
        }
        float ns1 = s1 * dc1 + c1 * ds1;
        c1 = c1 * dc1 - s1 * ds1;
        s1 = ns1;
        float ns2 = s2 * dc2 + c2 * ds2;
        c2 = c2 * dc2 - s2 * ds2;
        s2 = ns2;
        fade *= dfade;
    }
    float gain = fastShading ? (0.010 * 1.5) : 0.010;
    return sum * march * gain * forward;
}

// The green channel of the caustic bake holds 16 distance slices in a 4x4
// atlas. Keep the bilinear footprint inside each tile, even at screen edges.
float shaftSlice(float slice, vec2 pixel) {
    vec2 tile = vec2(mod(slice, 4.0), floor(slice * 0.25));
    return textureLod(wreckCausticMap, (64.0 * tile + pixel) / 256.0, 0.0).g;
}

vec3 wreckShaftScatter(WreckWater w, vec3 eye, vec3 v, float dist) {
    const vec3 tint = vec3(0.014, 0.068, 0.118);
    if (!fastShading)
        return tint * wreckShaftIntensity(w, eye, v, dist);
    vec2 pixel = gl_FragCoord.xy * frame.invScene.xy * 63.0 + 0.5;
    if (dist >= 36.0)
        return tint * shaftSlice(15.0, pixel);
    float z = dist * (15.0 / 36.0);
    float lo = floor(z);
    return tint * mix(shaftSlice(lo, pixel), shaftSlice(lo + 1.0, pixel), z - lo);
}

const float wreckHorizon = 78.0;
vec3 wreckFog(WreckWater w, vec3 surface, vec3 eye, vec3 worldPos) {
    vec3 d = worldPos - eye;
    float dist = length(d);
    vec3 v = d / max(dist, 1e-4);
    float horizon = 1.0 - smoothstep(42.0, wreckHorizon, dist);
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
layout(set = 0, binding = 9) uniform sampler2D hullMinDepth;
layout(set = 0, binding = 10) uniform sampler2D sandHullVis;

vec4 wreckOcclusion(float receiver, vec4 depth) {
    vec4 gap = (receiver - depth) * 32.0;
    return smoothstep(0.028, 0.092, gap) / (1.0 + 0.105 * max(gap, 0.0));
}

float wreckMapShade(sampler2D depthMap, vec2 uv, float receiver, int radius, float edgeFade) {
    vec2 size = vec2(textureSize(depthMap, 0));
    vec2 invSize = 1.0 / size;
    vec2 f = fract(uv * size - 0.5);
    if (radius <= 1) {
        vec4 occ = wreckOcclusion(receiver, textureGather(depthMap, uv));
        vec2 a = 1.0 - f;
        vec2 b = f;
        float shade = dot(occ, vec4(a.x, b.x, b.x, a.x) * vec4(b.y, b.y, a.y, a.y));
        return 0.80 * shade * edgeFade;
    }
    float shade = 0.0;
    float r = float(radius);
    for (int y = 1 - radius; y < radius; y += 2) {
        for (int x = 1 - radius; x < radius; x += 2) {
            vec2 offset = vec2(x, y);
            vec4 occ = wreckOcclusion(receiver, textureGather(depthMap, uv + offset * invSize));
            vec2 a = r - abs(offset - f);
            vec2 b = r - abs(offset + 1.0 - f);
            shade += dot(occ, vec4(a.x, b.x, b.x, a.x) * vec4(b.y, b.y, a.y, a.y));
        }
    }
    return 0.80 * shade / (r * r * r * r) * edgeFade;
}

// A tent filter over 4x4 samples on steel and 8x8 on the sand. Compare hull and shark maps
// at their own texel sizes (sharkDepth is 1024x640, half hullDepth) and take max occlusion
// so a high shark never weakens a darker shadow from steel below.
float wreckVisibility(vec3 pos, vec3 normal, int radius) {
    vec3 clip = wreckSunProjection(pos + normal * 0.032);
    float edge = max(abs(clip.x), abs(clip.y));
    if (edge >= 1.0) return 1.0;
    vec2 uv = clip.xy * 0.5 + 0.5;
    ivec2 tile = wreckShadowTile(uv);
    bool hasShark = wreckHasSharkAt(tile);
    float minHullD = texelFetch(hullMinDepth, tile, 0).r;
    bool hasHull = clip.z > minHullD + (0.028 / 32.0);
    if (!hasHull && !hasShark) return 1.0;
    float edgeFade = 1.0 - smoothstep(0.90, 1.0, edge);
    float shade = 0.0;
    if (hasHull) {
        int hullR = fastShading ? (radius <= 2 ? 1 : 2) : radius;
        shade = wreckMapShade(hullDepth, uv, clip.z, hullR, edgeFade);
    }
    if (hasShark) {
        int sharkR = fastShading ? 1 : max(1, radius / 2);
        shade = max(shade, wreckMapShade(sharkDepth, uv, clip.z, sharkR, edgeFade));
    }
    return 1.0 - shade;
}

// Seabed fast path: always read the one-time baked static hull shade, and inside active shark
// tiles combine only the half-res moving shark shadow map via max occlusion.
float wreckSandVisibility(vec3 pos, vec3 normal, int radius) {
    vec3 clip = wreckSunProjection(pos + normal * 0.032);
    float edge = max(abs(clip.x), abs(clip.y));
    if (edge >= 1.0) return 1.0;
    vec2 uv = clip.xy * 0.5 + 0.5;
    vec2 baked = texture(sandHullVis, uv).rg;
    float shade = radius <= 2 ? baked.g : baked.r;
    ivec2 tile = wreckShadowTile(uv);
    if (wreckHasSharkAt(tile)) {
        float edgeFade = 1.0 - smoothstep(0.90, 1.0, edge);
        int sharkR = fastShading ? 1 : max(1, radius / 2);
        shade = max(shade, wreckMapShade(sharkDepth, uv, clip.z, sharkR, edgeFade));
    }
    return 1.0 - shade;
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
    // Low/Medium use the volume sampler's trilinear interpolation directly.
    // Keep the half-texel offset so world-space lattice points stay aligned.
    if (fastShading)
        return textureLod(wreckNoise3D, (p + 0.5) * (1.0 / 64.0), 0.0).r * 2.0 - 1.0;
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
// Exact y=0 slice of wreckNoise3 for seabed shading (halves hash evaluations).
float wreckNoiseXZ(vec2 p) {
    if (fastShading)
        return wreckNoise3(vec3(p, 0.0));
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float n00 = wreckHash3(vec3(i.x, 0.0, i.y));
    float n10 = wreckHash3(vec3(i.x + 1.0, 0.0, i.y));
    float n01 = wreckHash3(vec3(i.x, 0.0, i.y + 1.0));
    float n11 = wreckHash3(vec3(i.x + 1.0, 0.0, i.y + 1.0));
    return mix(mix(n00, n10, f.x), mix(n01, n11, f.x), f.y) * 2.0 - 1.0;
}
#endif
