#version 450
// MV Hebat Allah PBR shader: crisp 4K UV-safe photogrammetry albedo + 2K 8K-derived micro-relief & cavity
// + sculptural raking key sun + cool underwater fill + subtle biological tinting + corroded steel rigging.
#include "shipwreck_frame.glsl"
#include "shipwreck_water.glsl"

layout(location = 0) in vec3 worldPos;
layout(location = 1) in vec3 worldNormal;
layout(location = 2) in vec2 uv;
layout(location = 3) in vec4 meta; // x=ao, y=skirt, z=growth, w=material
layout(location = 0) out vec4 outColor;

layout(set = 0, binding = 2) uniform sampler2D wreckAlbedo;   // 4K BC1 sRGB
layout(set = 0, binding = 3) uniform sampler2D wreckMaterial; // 2K BC3 UNORM: detail, rust, roughness, cavity
layout(constant_id = 0) const int hullMode = 0; // 0=dynamic, 1=pure scan, 2=rigging, 3=pure steel, 4=stone, 5=scan+steel seam

const float PI = 3.14159265;

vec3 bumpFromHeight(vec3 n, float h, float strength) {
    vec3 dx = dFdx(worldPos), dy = dFdy(worldPos);
    vec3 rx = cross(dy, n), ry = cross(n, dx);
    float det = dot(dx, rx);
    vec3 grad = rx * dFdx(h) + ry * dFdy(h);
    vec3 slope = grad * sign(det) / max(abs(det), 1e-9);
    return slope * strength / max(1.0, length(slope) * 2.8);
}

// At close range linear interpolation of the height map gives a visible
// grid of discontinuities in its slope. A cubic B-spline has a continuous
// derivative and takes four bilinear samples at the finest mip.
float smoothHeight(vec2 coord) {
    vec2 size = vec2(textureSize(wreckMaterial, 0));
    vec2 p = coord * size - 0.5;
    vec2 f = fract(p), g = 1.0 - f;
    vec2 w0 = g * g * g / 6.0;
    vec2 w1 = (4.0 - 6.0 * f * f + 3.0 * f * f * f) / 6.0;
    vec2 w3 = f * f * f / 6.0;
    vec2 low = w0 + w1;
    vec2 a = (floor(p) + 0.5 - w0 / low) / size;
    vec2 b = (floor(p) + 1.5 + w3 / (1.0 - low)) / size;
    vec2 top = vec2(textureLod(wreckMaterial, a, 0.0).r,
                    textureLod(wreckMaterial, vec2(b.x, a.y), 0.0).r);
    vec2 bottom = vec2(textureLod(wreckMaterial, vec2(a.x, b.y), 0.0).r,
                       textureLod(wreckMaterial, b, 0.0).r);
    vec2 row = mix(bottom, top, low.y);
    return mix(row.y, row.x, low.x);
}

void main() {
    WreckWater w = wreckWater(frame.eye.w);
    vec3 n = normalize(worldNormal);
    if (!gl_FrontFacing)
        n = -n;
    vec3 smoothN = n;
    vec3 geoN = normalize(cross(dFdx(worldPos), dFdy(worldPos)));
    if (dot(geoN, n) < 0.0) geoN = -geoN;
    bool isCable = hullMode == 2 ? true : (hullMode != 0 ? false : (meta.w > 0.5 && meta.w < 1.5));
    bool stone = hullMode == 4 ? true : (hullMode != 0 ? false : (meta.w > 2.5));
    float steel = hullMode == 3 ? 1.0
                : (hullMode == 1 || hullMode == 2 || hullMode == 4) ? 0.0
                : (meta.w > 1.5 && !stone ? 1.0 : clamp(-meta.w, 0.0, 1.0));
    bool isScan = hullMode == 1 || hullMode == 5 || (hullMode == 0 && !stone && !isCable && meta.w <= 0.0);
    // Isolated slivers in the scan can tilt far away from the welded
    // normals of the surrounding plate. Avoid lighting them as sharp ridges.
    float faceWeight = smoothstep(0.48, 0.92, dot(n, geoN));
    n = normalize(mix(n, geoN, 0.28 * (1.0 - steel) * faceWeight));

    float bakedAO = meta.x;
    float growth = meta.z;
    float skirt = isCable ? 0.0 : smoothstep(0.05, 0.85, meta.y);
    float coverage = 1.0;

    float pixel = length(fwidth(worldPos));
    float fineFilter = 1.0 - smoothstep(0.012, 0.060, pixel);
    float coarse = stone ? 0.0 : wreckNoise3(worldPos * 0.72);
    float med = wreckNoise3(worldPos * 2.8 + vec3(coarse * 0.4));
    float fine = (!isCable && fineFilter > 0.0) ? wreckNoise3(worldPos * 12.0) * fineFilter : 0.0;

    vec3 albedo = vec3(0.0);
    float rough = 0.0;
    float height = 0.0;
    float cavity = 1.0;
    float sandBlend = 0.0;

    if (stone) {
        float strata = sin(worldPos.y * 45.0 + worldPos.x * 2.0 + med * 1.5);
        float dust = smoothstep(0.32, 0.98, n.y + 0.3 * med);
        albedo = mix(vec3(0.120, 0.125, 0.102), vec3(0.230, 0.242, 0.195), dust);
        albedo *= 0.94 + 0.27 * med + 0.26 * fine + 0.07 * strata;
        height = 0.012 * med + 0.008 * fine + 0.003 * strata;
        rough = 0.95;
    } else if (isCable) {
        // The constant UV.y direction runs along the wire. Project the
        // interpolated radius onto its screen normal and integrate one pixel.
        vec3 axis = dFdx(worldPos) * dFdy(uv.y) - dFdy(worldPos) * dFdx(uv.y);
        vec3 side = normalize(cross(axis, frame.eye.xyz - worldPos));
        float x = abs(dot(worldNormal, side)) * meta.z;
        coverage = clamp(meta.y + 0.5 - x, 0.0, 1.0) - clamp(0.5 - meta.y - x, 0.0, 1.0);
        // Transparent back faces keep early depth rejection available to
        // the opaque hull, which shares this shader with the blended wires.
        if (!gl_FrontFacing || coverage <= 0.0) {
            outColor = vec4(0.0);
            return;
        }
        float detail = smoothstep(0.9, 3.2, meta.y);
        float twist = 0.5 + 0.5 * detail * sin(uv.x * 48.0 + uv.y * 6.2831853 * 3.0);
        float rustPatch = smoothstep(-0.1, 0.65, med + 0.3 * coarse);
        float mossPatch = smoothstep(0.25, 0.85, coarse - 0.3 * med);
        albedo = mix(vec3(0.048, 0.042, 0.038), vec3(0.145, 0.055, 0.025), rustPatch * 0.75);
        albedo = mix(albedo, vec3(0.045, 0.082, 0.038), mossPatch * 0.45);
        albedo *= 0.82 + 0.32 * twist;
        rough = 0.78;
        height = (twist * 0.008 + med * 0.006) * 0.85 * detail;
    } else if (isScan) {
        // Let the crisp 4K UV-safe photogrammetry texture be the HERO (preserving real rivets, welds & plates!).
        albedo = texture(wreckAlbedo, uv).rgb;
        vec4 mat = texture(wreckMaterial, uv);
        float footprint = distance(frame.eye.xyz, worldPos) / frame.params.z;
        float closeUp = 1.0 - smoothstep(0.003, 0.010, footprint);
        float texDetail = mat.r;
        if (!fastShading && closeUp > 0.0) texDetail = mix(texDetail, smoothHeight(uv), closeUp);
        float texRust = mat.g;
        rough = clamp(mat.b, 0.38, 0.96);
        cavity = mat.a;

        // Subtle, physically-grounded weathering & biological tinting (enhances real scan detail, never smothers it!).
        float vertFace = 1.0 - smoothstep(0.42, 0.86, abs(n.y));
        float streak = wreckNoise3(vec3(worldPos.x * 2.2, worldPos.y * 0.45, worldPos.z * 2.2));
        float rustMask = clamp(texRust * 0.55 + vertFace * smoothstep(0.05, 0.78, streak + 0.4 * med) * 0.45, 0.0, 1.0);
        vec3 rustTint = mix(vec3(0.24, 0.072, 0.024), vec3(0.38, 0.135, 0.042), 0.5 + 0.5 * med);
        albedo = mix(albedo, mix(albedo * vec3(1.35, 0.78, 0.52), rustTint, 0.55), rustMask * 0.40);

        // The scan's exposure mask favours ridges and railings. Break up the
        // edges with the actual pitting and corrosion, leaving bare plate between patches.
        float exposed = smoothstep(0.23, 0.70, growth + 0.12 * coarse) * (1.0 - skirt);
        float relief = (texDetail - 0.5) * fineFilter;
        float patchiness = 0.46 * coarse + 0.54 * med + 0.28 * fine + 0.55 * relief + 0.19 * texRust;
        float crust = exposed * smoothstep(0.12, 0.51, patchiness);
        float macro = crust > 0.0 ? wreckNoise3(worldPos * 0.30 + vec3(3.1, 0.0, 1.7)) : 0.0;
        float turf = smoothstep(-0.12, 0.75, n.y + 0.42 * macro);
        vec3 tint = mix(vec3(1.36, 0.77, 0.63), vec3(0.80, 1.18, 0.66), turf);
        vec3 deposit = mix(vec3(0.24, 0.075, 0.042), vec3(0.145, 0.195, 0.064), turf);
        albedo = mix(albedo, albedo * tint + deposit * (0.21 + 0.14 * fine), crust);
        rough = mix(rough, 0.92, crust);

        // Seamless Red Sea sand blending only on the keel collar & subtle dust on upward decks.
        float ripple = sin(worldPos.x * 5.2 + 1.4 * coarse + 0.8 * sin(worldPos.z * 3.1));
        vec3 sandColor = vec3(0.30, 0.33, 0.27) * (0.90 + 0.07 * ripple + 0.09 * med + 0.08 * fine);
        float deckDust = smoothstep(0.72, 0.98, n.y + 0.14 * med) * 0.14 * (1.0 - smoothstep(1.5, 9.0, worldPos.y));
        float keelSand = (1.0 - smoothstep(0.0, 0.68, worldPos.y + 0.14 * coarse)) * 0.55;
        sandBlend = clamp(max(max(deckDust, keelSand), skirt), 0.0, 1.0);
        albedo = mix(albedo, sandColor, sandBlend);

        // World-space pitting carries the detail below the texture resolution.
        float pits = 0.0;
        if (closeUp > 0.0) {
            pits = wreckNoise3(worldPos * 37.0 + 0.42 * fine) * 0.0042;
            if (!fastShading)
                pits += wreckNoise3(worldPos * 93.0) * 0.0016 * (1.0 - smoothstep(0.002, 0.006, footprint));
        }
        float textureHeight = (texDetail - 0.5) * mix(0.052, 0.020, closeUp);
        height = textureHeight + med * 0.010 + fine * 0.006 + crust * 0.009 + pits * closeUp;
    }
    if (steel > 0.0) {
        // Blend the finish down onto the scan. Use the same world-space
        // pitting and surface relief on both sides of the overlap.
        float pits = wreckNoise3(worldPos * 39.0) * fineFilter;
        float oxide = smoothstep(0.02, 0.58, 0.48 * coarse + med + 0.45 * fine + 0.25 * pits);
        vec3 metal = mix(vec3(0.185, 0.205, 0.166), vec3(0.21, 0.095, 0.038), oxide);
        // The upward faces of the steel carry the same pale deposits as
        // the adjoining scan. Break up broad oxide bands on sloping spars.
        float patina = smoothstep(0.18, 0.94, n.y + 0.33 * med + 0.24 * fine);
        metal = mix(metal, vec3(0.205, 0.244, 0.164), 0.68 * patina);
        metal *= 0.96 + 0.30 * med + 0.54 * fine + 0.34 * pits;
        albedo = mix(albedo, metal, steel);
        rough = mix(rough, 0.77 + 0.12 * oxide, steel);
        cavity = mix(cavity, 1.0, steel);
        height = mix(height, 0.007 * med + 0.009 * fine + 0.003 * pits, steel);
    }
    vec3 v = normalize(frame.eye.xyz - worldPos);
    // Damp screen-space bump derivatives at shallow grazing angles (e.g. hold coaming lips)
    // where 2x2 quad derivatives straddle silhouettes and inject single-pixel normal spikes.
    float bumpFade = smoothstep(0.06, 0.28, abs(dot(geoN, v)));
    n = normalize(n - bumpFromHeight(n, height, (1.0 - 0.60 * skirt) * bumpFade));

    // Geometric specular AA: widen GGX roughness by screen-space normal curvature so curved
    // or beveled steel lips don't sparkle into single-pixel highlights at shallow angles.
    // Use first derivatives of the interpolated normal on the fast path. The
    // geometric and bump normals already contain screen-space derivatives.
    vec3 varianceN = fastShading ? smoothN : n;
    vec3 dndx = dFdx(varianceN), dndy = dFdy(varianceN);
    float normalVariance = clamp(dot(dndx, dndx) + dot(dndy, dndy), 0.0, 0.18);
    float aaRough = sqrt(clamp(rough * rough + normalVariance * 0.5, 0.0, 1.0));

    float ao = mix(bakedAO * cavity, 1.0, skirt * 0.78);
    // Deepen cavernous shadows inside both open cargo holds.
    float inHoldX = smoothstep(-10.5, -8.5, worldPos.x) * (1.0 - smoothstep(4.5, 6.8, worldPos.x));
    float inHoldZ = 1.0 - smoothstep(1.8, 3.2, abs(worldPos.z));
    float inHoldY = 1.0 - smoothstep(1.4, 4.3, worldPos.y);
    ao *= 1.0 - 0.48 * inHoldX * inHoldZ * inHoldY;
    // Opaque scans have blending disabled. Mark the upper holds in unused
    // scene alpha for fast TAA. Rigging still needs its actual coverage.
    if (fastShading && isScan)
        coverage = 1.0 - inHoldX * inHoldZ * (1.0 - inHoldY);

    vec3 l = w.sunDir;
    vec3 h = normalize(v + l);
    float nl = max(dot(n, l), 0.0);
    float nv = clamp(dot(n, v), 1e-3, 1.0);
    float nh = max(dot(n, h), 0.0);

    // Crisp GGX specular catching sunlit steel plates, edges & wet encrustation.
    float a2 = aaRough * aaRough * aaRough * aaRough;
    float denom = nh * nh * (a2 - 1.0) + 1.0;
    float D = a2 / (PI * denom * denom);
    float hv1 = 1.0 - max(dot(h, v), 0.0);
    float hv2 = hv1 * hv1;
    vec3 F = vec3(0.045 + 0.955 * (hv2 * hv2 * hv1));
    vec3 spec = D * F * 0.34 * (1.0 - sandBlend * 0.78);

    float visibility = wreckVisibility(worldPos, geoN, 2);
    // Crisp directional contrast (less flat wrap so ribs, plates & bollards sculpt sharply like Sketchfab!).
    float nlDirect = clamp((dot(n, l) + 0.08) / 1.08, 0.0, 1.0);
    vec3 direct = vec3(0.0);
    if (visibility > 0.0 && (nlDirect > 0.0 || nl > 0.0)) {
        float caustWeight = smoothstep(-0.15, 0.55, n.y);
        float caust = caustWeight > 0.0 ? wreckCaustics(w, worldPos) * caustWeight : 0.0;
        vec3 sun = wreckDirectSun(w, worldPos) * (1.0 + caust) * visibility;
        direct = (albedo * (1.0 / PI) * nlDirect + spec * nl) * sun * PI * mix(0.32, 1.0, ao);
    }

    // Cool cyan underwater bounce/fill from the opposite azimuth so backlit bow plates stay sculptural!
    vec3 fillDir = normalize(vec3(-w.sunDir.x, 0.45, -w.sunDir.z));
    float nFill = max(dot(n, fillDir), 0.0);
    vec3 fill = albedo * vec3(0.039, 0.119, 0.188) * nFill * ao * mix(0.68, 1.0, visibility);
    vec3 amb = albedo * wreckAmbient(w, n, worldPos.y) * mix(0.38, 1.0, ao);

    // Subtle sapphire silhouette rim on upper steel & masts (damped on high-variance subpixel edges).
    float rim = pow(1.0 - nv, 4.2) * smoothstep(2.0, 12.0, worldPos.y) * (isCable ? 0.35 : 1.0) *
                (1.0 - normalVariance * 2.5);
    vec3 lit = direct + fill + amb + rim * (w.inscatter * 0.55 + vec3(0.004, 0.028, 0.058));

    outColor = vec4(wreckFog(w, max(lit, vec3(0.0)), frame.eye.xyz, worldPos) * frame.params.x, coverage);
}
