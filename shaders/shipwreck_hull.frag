#version 450
// MV Hebat Allah PBR shader: crisp 4K UV-safe photogrammetry albedo + 2K 8K-derived micro-relief & cavity
// + sculptural raking key sun + cool underwater fill + subtle biological tinting + corroded steel rigging.
#include "shipwreck_frame.glsl"
#include "shipwreck_water.glsl"

layout(location = 0) in vec3 worldPos;
layout(location = 1) in vec3 worldNormal;
layout(location = 2) in vec2 uv;
layout(location = 3) in vec4 meta; // x=ao, y=skirt, z=growth, w=cable
layout(location = 0) out vec4 outColor;

layout(set = 0, binding = 2) uniform sampler2D wreckAlbedo;   // 4K BC1 sRGB
layout(set = 0, binding = 3) uniform sampler2D wreckMaterial; // 2K BC3 UNORM: detail, rust, roughness, cavity

const float PI = 3.14159265;

vec3 bumpFromHeight(vec3 n, float h, float strength) {
    vec3 dx = dFdx(worldPos), dy = dFdy(worldPos);
    vec3 rx = cross(dy, n), ry = cross(n, dx);
    float det = dot(dx, rx);
    vec3 grad = rx * dFdx(h) + ry * dFdy(h);
    vec3 slope = grad * sign(det) / max(abs(det), 1e-9);
    return slope * strength / max(1.0, length(slope) * 2.8);
}

void main() {
    WreckWater w = wreckWater(frame.eye.w);
    vec3 n = normalize(worldNormal);
    if (!gl_FrontFacing)
        n = -n;
    vec3 geoN = normalize(cross(dFdx(worldPos), dFdy(worldPos)));
    if (dot(geoN, n) < 0.0) geoN = -geoN;
    n = normalize(mix(n, geoN, 0.28));

    float bakedAO = meta.x;
    float skirt = smoothstep(0.05, 0.85, meta.y);
    float growth = meta.z;
    float isCable = meta.w;

    float pixel = length(fwidth(worldPos));
    float fineFilter = 1.0 - smoothstep(0.012, 0.060, pixel);
    float macro = wreckNoise3(worldPos * 0.30 + vec3(3.1, 0.0, 1.7));
    float coarse = wreckNoise3(worldPos * 0.72);
    float med = wreckNoise3(worldPos * 2.8 + vec3(coarse * 0.4));
    float fine = wreckNoise3(worldPos * 12.0) * fineFilter;

    vec3 albedo;
    float rough;
    float cavity = 1.0;
    float sandBlend = 0.0;

    if (isCable > 0.5) {
        // Dark weathered corroded-iron marine wire-rope rigging (matches hull steel, never bright cyan!).
        float twist = 0.5 + 0.5 * sin(uv.x * 48.0 + uv.y * 6.2831853 * 3.0);
        float rustPatch = smoothstep(-0.1, 0.65, med + 0.3 * coarse);
        float mossPatch = smoothstep(0.25, 0.85, coarse - 0.3 * med);
        albedo = mix(vec3(0.048, 0.042, 0.038), vec3(0.145, 0.055, 0.025), rustPatch * 0.75);
        albedo = mix(albedo, vec3(0.045, 0.082, 0.038), mossPatch * 0.45);
        albedo *= 0.82 + 0.32 * twist;
        rough = 0.78;
        n = normalize(n - bumpFromHeight(n, twist * 0.008 + med * 0.006, 0.85));
    } else {
        // Let the crisp 4K UV-safe photogrammetry texture be the HERO (preserving real rivets, welds & plates!).
        albedo = texture(wreckAlbedo, uv).rgb;
        vec4 mat = texture(wreckMaterial, uv);
        float texDetail = mat.r;
        float texRust = mat.g;
        rough = clamp(mat.b, 0.38, 0.96);
        cavity = mat.a;

        // Subtle, physically-grounded weathering & biological tinting (enhances real scan detail, never smothers it!).
        float vertFace = 1.0 - smoothstep(0.42, 0.86, abs(n.y));
        float streak = wreckNoise3(vec3(worldPos.x * 2.2, worldPos.y * 0.45, worldPos.z * 2.2));
        float rustMask = clamp(texRust * 0.55 + vertFace * smoothstep(0.05, 0.78, streak + 0.4 * med) * 0.45, 0.0, 1.0);
        vec3 rustTint = mix(vec3(0.24, 0.072, 0.024), vec3(0.38, 0.135, 0.042), 0.5 + 0.5 * med);
        albedo = mix(albedo, mix(albedo * vec3(1.35, 0.78, 0.52), rustTint, 0.55), rustMask * 0.40);

        // Subtle marine patina on sunlit steel surfaces (muted olive/teal biofilm, keeping photogrammetry authentic).
        float colMask = smoothstep(0.26, 0.88, growth + 0.20 * coarse) * (1.0 - skirt);
        float turf = colMask * smoothstep(0.05, 0.72, macro + 0.40 * med) * smoothstep(-0.05, 0.65, n.y);
        albedo = mix(albedo, albedo * vec3(0.76, 1.08, 0.72) + vec3(0.008, 0.022, 0.008), turf * 0.30);

        // Seamless Red Sea sand blending only on the keel collar & subtle dust on upward decks.
        float ripple = sin(worldPos.x * 5.2 + 1.4 * coarse + 0.8 * sin(worldPos.z * 3.1));
        vec3 sandColor = vec3(0.30, 0.33, 0.27) * (0.90 + 0.07 * ripple + 0.09 * med + 0.08 * fine);
        float deckDust = smoothstep(0.72, 0.98, n.y + 0.14 * med) * 0.14 * (1.0 - smoothstep(1.5, 9.0, worldPos.y));
        float keelSand = (1.0 - smoothstep(0.0, 0.68, worldPos.y + 0.14 * coarse)) * 0.55;
        sandBlend = clamp(max(max(deckDust, keelSand), skirt), 0.0, 1.0);
        albedo = mix(albedo, sandColor, sandBlend);

        // Crisp Sketchfab-grade micro-normal relief directly from the 8K-derived detail map + fine grain!
        float height = (texDetail - 0.5) * 0.052 + med * 0.010 + fine * 0.005;
        n = normalize(n - bumpFromHeight(n, height, 1.0 - 0.60 * skirt));
    }

    float ao = mix(bakedAO * cavity, 1.0, skirt * 0.78);
    // Deepen cavernous shadows inside both open cargo holds.
    float inHoldX = smoothstep(-10.5, -8.5, worldPos.x) * (1.0 - smoothstep(4.5, 6.8, worldPos.x));
    float inHoldZ = 1.0 - smoothstep(1.8, 3.2, abs(worldPos.z));
    float inHoldY = 1.0 - smoothstep(1.4, 4.3, worldPos.y);
    ao *= 1.0 - 0.48 * inHoldX * inHoldZ * inHoldY;

    vec3 v = normalize(frame.eye.xyz - worldPos);
    vec3 l = w.sunDir;
    vec3 h = normalize(v + l);
    float nl = max(dot(n, l), 0.0);
    float nv = clamp(dot(n, v), 1e-3, 1.0);
    float nh = max(dot(n, h), 0.0);

    // Crisp GGX specular catching sunlit steel plates, edges & wet encrustation.
    float a2 = rough * rough * rough * rough;
    float denom = nh * nh * (a2 - 1.0) + 1.0;
    float D = a2 / (PI * denom * denom);
    vec3 F = vec3(0.045 + 0.955 * pow(1.0 - max(dot(h, v), 0.0), 5.0));
    vec3 spec = D * F * 0.34 * (1.0 - sandBlend * 0.78);

    float caust = wreckCaustics(w, worldPos) * smoothstep(-0.15, 0.55, n.y);
    float sharkOcc = wreckSharkShadow(w, worldPos, frame.sharkShadow);
    vec3 sun = wreckSunAt(w, worldPos.y) * (1.0 + caust) * (1.0 - 0.78 * sharkOcc);
    // Crisp directional contrast (less flat wrap so ribs, plates & bollards sculpt sharply like Sketchfab!).
    float nlDirect = clamp((dot(n, l) + 0.08) / 1.08, 0.0, 1.0);
    vec3 direct = (albedo * (1.0 / PI) * nlDirect + spec * nl) * sun * PI * mix(0.32, 1.0, ao);

    // Cool cyan underwater bounce/fill from the opposite azimuth so backlit bow plates stay sculptural!
    vec3 fillDir = normalize(vec3(-w.sunDir.x, 0.45, -w.sunDir.z));
    float nFill = max(dot(n, fillDir), 0.0);
    vec3 fill = albedo * vec3(0.032, 0.105, 0.175) * nFill * ao * 1.15;
    vec3 amb = albedo * wreckAmbient(w, n, worldPos.y) * mix(0.38, 1.0, ao);

    // Subtle sapphire silhouette rim on upper steel & masts.
    float rim = pow(1.0 - nv, 4.2) * smoothstep(2.0, 12.0, worldPos.y) * (1.0 - isCable * 0.65);
    vec3 lit = direct + fill + amb + rim * (w.inscatter * 0.55 + vec3(0.004, 0.028, 0.058));

    outColor = vec4(wreckFog(w, max(lit, vec3(0.0)), frame.eye.xyz, worldPos) * frame.params.x, 1.0);
}
