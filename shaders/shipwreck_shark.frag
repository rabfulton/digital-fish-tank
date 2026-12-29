#version 450
// Blacktip Reef Shark PBR shader: 4K-sourced albedo + normal/roughness/metallic maps,
// dermal-denticle satin sheen, glossy cornea glint, sand-bounce countershaded belly,
// dappled deep caustics & crisp underwater rim-scatter.
#include "shipwreck_frame.glsl"
#include "shipwreck_water.glsl"

layout(location = 0) in vec3 worldPos;
layout(location = 1) in vec3 worldNormal;
layout(location = 2) in vec4 worldTangent;
layout(location = 3) in vec2 uv;
layout(location = 4) in vec4 restMeta;
layout(location = 0) out vec4 outColor;

layout(set = 0, binding = 4) uniform sampler2D sharkAlbedo;   // sRGB
layout(set = 0, binding = 5) uniform sampler2D sharkMaterial; // normal.xy, roughness, metallic

const float PI = 3.14159265;
float ggx(float nh, float a) {
    float a2 = a * a, d = nh * nh * (a2 - 1.0) + 1.0;
    return a2 / (PI * d * d);
}
float smithG(float nv, float nl, float a) {
    float k = (a + 1.0) * (a + 1.0) / 8.0;
    return nv / (nv * (1.0 - k) + k) * nl / (nl * (1.0 - k) + k);
}
vec3 fresnel(float c, vec3 f0) {
    float x = 1.0 - c, x2 = x * x;
    return f0 + (1.0 - f0) * (x2 * x2 * x);
}

void main() {
    // Hardware back-face culling (VK_CULL_MODE_BACK_BIT) rejects interior backfaces early.
    WreckWater w = wreckWater(frame.eye.w);
    vec3 albedo = texture(sharkAlbedo, uv).rgb;
    // Subtle natural individual bronze-grey to cool-slate variation across the pack.
    float tint = restMeta.w;
    vec3 packTint = mix(vec3(0.94, 0.96, 1.02), vec3(1.08, 1.02, 0.92), tint);
    // Keep pure black fin tips & white belly clean while tinting the bronze-grey dorsal flank.
    float midTone = smoothstep(0.04, 0.14, albedo.g) * (1.0 - smoothstep(0.45, 0.72, albedo.g));
    albedo *= mix(vec3(1.0), packTint, midTone * 0.75);

    vec4 mat = texture(sharkMaterial, uv);
    float rough = clamp(mat.b * 0.82 + 0.16, 0.26, 0.86);
    float metal = mat.a;

    // Glossy shark eyes sit symmetrically at measured rest (0.3254, -0.0041, +/-0.0400).
    float eyeDist = distance(vec3(restMeta.xy, abs(restMeta.z)), vec3(0.3254, -0.0041, 0.0400));
    float cornea = (1.0 - smoothstep(0.008, 0.015, eyeDist)) * (1.0 - smoothstep(0.03, 0.12, albedo.g));
    rough = mix(rough, 0.14, cornea);

    // Shadowed oral-slit occlusion: prevent overhead sunlight, caustics & blue rim from lighting up
    // the recessed crescent mouth crease under the snout.
    float inMouthX = smoothstep(0.258, 0.276, restMeta.x) * (1.0 - smoothstep(0.362, 0.378, restMeta.x));
    float inMouthY = smoothstep(-0.056, -0.044, restMeta.y) * (1.0 - smoothstep(-0.022, -0.012, restMeta.y));
    float inMouthZ = 1.0 - smoothstep(0.030, 0.045, abs(restMeta.z));
    float mouthMask = inMouthX * inMouthY * inMouthZ;
    float mouthAO = 1.0 - 0.72 * mouthMask;
    rough = mix(rough, 0.90, mouthMask * 0.7);

    vec3 n = normalize(worldNormal);
    float visibility = wreckVisibility(worldPos, n, 2);
    vec3 t = normalize(worldTangent.xyz - n * dot(n, worldTangent.xyz));
    vec3 b = cross(n, t) * sign(worldTangent.w);
    vec2 nxy = (mat.xy * 2.0 - 1.0) * 1.10;
    n = normalize(n + (t * nxy.x + b * nxy.y) * (1.0 - cornea) * (1.0 - 0.65 * mouthMask));

    float caustWeight = smoothstep(-0.15, 0.55, n.y);
    float caust = (visibility > 0.0 && caustWeight > 0.0) ? wreckCaustics(w, worldPos) * caustWeight * 1.25 * mouthAO : 0.0;
    vec3 sun = wreckDirectSun(w, worldPos) * (1.0 + caust) * visibility;

    vec3 v = normalize(frame.eye.xyz - worldPos);
    vec3 l = w.sunDir;
    vec3 h = normalize(v + l);
    float nl = max(dot(n, l), 0.0);
    float nv = clamp(dot(n, v), 1e-3, 1.0);
    float nh = max(dot(n, h), 0.0);

    vec3 f0 = mix(vec3(0.045), albedo, metal);
    vec3 F = fresnel(clamp(dot(h, v), 0.0, 1.0), f0);
    float a = rough * rough;
    vec3 spec = ggx(nh, a) * smithG(nv, nl, a) * F / (4.0 * nv * max(nl, 1e-3));
    vec3 diffuse = (1.0 - F) * (1.0 - metal) * albedo / PI;

    // Soft subcutaneous wrap light around the sleek cylindrical trunk.
    float nlWrap = clamp((dot(n, l) + 0.28) / 1.28, 0.0, 1.0);
    vec3 lit = (diffuse * nlWrap + spec * nl * 0.85 * mouthAO) * sun * PI * mouthAO;
    lit += albedo * (1.0 - metal) * wreckAmbient(w, n, worldPos.y) * mix(0.45, 1.0, mouthAO);

    // Extra warm sand bounce illuminating the ivory-white belly when cruising near the seabed/deck.
    float belly = smoothstep(0.0, -0.75, n.y);
    lit += albedo * belly * vec3(0.14, 0.19, 0.18) * exp(-0.12 * max(worldPos.y, 0.0)) * mouthAO;

    // Eye highlight + crisp forward-scattered underwater rim so backlit high sharks read razor-sharp.
    lit += cornea * smoothstep(0.35, 0.88, reflect(-v, n).y) * vec3(0.18, 0.32, 0.42);
    float rim = pow(1.0 - nv, 3.6) * (1.0 - 0.85 * mouthMask);
    float sb = max(0.0, dot(-v, w.sunDir));
    float sunBack = 0.4 + 0.6 * (sb * sb * sb);
    lit += rim * (w.inscatter * 0.48 + vec3(0.02, 0.14, 0.24) * sunBack);

    outColor = vec4(wreckFog(w, max(lit, vec3(0.0)), frame.eye.xyz, worldPos) * frame.params.x, 1.0);
}
