#version 450
// Open Voyage hero creature: metallic-roughness PBR (Meshy 4K maps) under the
// shared underwater light model. Writes linear HDR into the scene target.
#include "voyage_water.glsl"
#include "voyage_terrain.glsl"

layout(location = 0) in vec3 worldPos;
layout(location = 1) in vec3 worldNormal;
layout(location = 2) in vec4 worldTangent;
layout(location = 3) in vec2 uv;
layout(location = 4) in vec4 rest;
layout(location = 0) out vec4 outColor;

#include "voyage_frame.glsl"
layout(set = 0, binding = 1) uniform sampler2D baseColorMap; // sRGB
layout(set = 0, binding = 2) uniform sampler2D materialMap; // normal.xy, roughness, metallic

const float PI = 3.14159265;
float ggx(float nh, float a) {
    float a2 = a * a, d = nh * nh * (a2 - 1.0) + 1.0;
    return a2 / (PI * d * d);
}
float smithG(float nv, float nl, float a) {
    float k = (a + 1.0) * (a + 1.0) / 8.0;
    return nv / (nv * (1.0 - k) + k) * nl / (nl * (1.0 - k) + k);
}
vec3 fresnel(float c, vec3 f0) { return f0 + (1.0 - f0) * pow(1.0 - c, 5.0); }

// Convert a small height field in metres to a surface gradient. Using the
// deformed position keeps the relief aligned even on flexing, mirrored UVs.
vec3 bump(vec3 n, vec2 heights, vec2 weights) {
    vec3 dx = dFdx(worldPos), dy = dFdy(worldPos);
    vec3 rx = cross(dy, n), ry = cross(n, dx);
    float det = dot(dx, rx);
    // Apply the footprint filter after differentiation. Its weights already
    // depend on pixel derivatives, so differentiating them is undefined.
    vec3 grad = rx*dot(dFdx(heights), weights) + ry*dot(dFdy(heights), weights);
    vec3 slope = grad * sign(det) / max(abs(det), 1e-10);
    return slope / max(1., length(slope) * 4.);
}

void main() {
    Water w = defaultWater(frame.eye.w, frame.origin.xy);
    float shell = smoothstep(.18, .9, rest.w);
    float back = shell * smoothstep(-.066, -.003, rest.y);
    // Separate pigment from relief. The pale seams in the colour map
    // are much brighter and sharper than the surrounding scale pigment.
    vec3 dye = texture(baseColorMap, uv, .16).rgb;
    vec3 average = texture(baseColorMap, uv, 1.65).rgb;
    vec3 albedo = mix(dye, average, mix(.12, .33, back));
    float bright = max(albedo.r, max(albedo.g, albedo.b));
    albedo *= vec3(1.88,1.31,1.05) / (1. + bright * mix(.63, 1.27, back));

    // Shade the thin pale lines where pigment borders meet in a groove.
    float groove = smoothstep(.018, .19, dye.g - average.g);
    albedo *= 1. - mix(.16, .46, back) * groove;

    float footprint = length(fwidth(rest.xyz));
    vec2 filterWeight = 1. - smoothstep(vec2(.009,.002), vec2(.03,.009), vec2(footprint));
    // Weathering follows the bind pose even during a stroke.
    vec3 p = rest.xyz + 1.;
    float patches = volumeNoise(p, .073, 0u);
    vec2 detail = vec2(volumeNoise(p, .016, 0u), volumeNoise(p, .004, 0u));
    float flakes = detail.x * filterWeight.x, grain = detail.y * filterWeight.y;
    float patina = back * smoothstep(-.24, .83, patches + .7*flakes + .55*grain);
    albedo = mix(albedo, vec3(.095,.10,.043), .57*patina);
    albedo *= 1. + .10*patches + .13*flakes + .22*grain;

    vec4 material = texture(materialMap, uv);
    float rough = clamp(material.b + mix(.19,.08,shell) + .16*patina + .08*grain, .32, .9);
    float metal = material.a;
    // The corneas on this rig sit either side of the beak. Keep them
    // smooth and reflective even when the surrounding scales are rough.
    float eyeDist = distance(vec3(rest.xy, abs(rest.z)), vec3(.502,.039,.038));
    float cornea = (1. - smoothstep(.009,.014,eyeDist)) * (1. - smoothstep(.02,.075,dye.g));
    rough = mix(rough, .31, cornea);

    vec3 n = normalize(worldNormal);
    vec3 t = normalize(worldTangent.xyz - n * dot(n, worldTangent.xyz));
    vec3 b = cross(n, t) * sign(worldTangent.w);
    // The source normals lift the white borders. Reverse their slopes to
    // recess the grooves between scutes and the creases between scales.
    vec2 xy = (material.xy * 2.0 - 1.0) * mix(3.4, 4.1, back);
    vec3 relief = bump(n, detail, vec2(.00092,.00036) * filterWeight);
    n = normalize(n - (t*xy.x + b*xy.y + relief) * (1. - cornea));
    if (!gl_FrontFacing)
        n = -n; // thin flipper edges

    vec3 v = normalize(frame.eye.xyz - worldPos);
    vec3 l = w.sunDir;
    vec3 h = normalize(v + l);
    float nl = max(dot(n, l), 0.0), nv = clamp(dot(n, v), 1e-3, 1.), nh = max(dot(n, h), 0.0);
    vec3 f0 = mix(vec3(0.04), albedo, metal);
    vec3 F = fresnel(clamp(dot(h, v), 0.0, 1.), f0);
    float a = rough * rough;
    vec3 spec = ggx(nh, a) * smithG(nv, nl, a) * F / (4.0 * nv * max(nl, 1e-3));
    vec3 diffuse = (1.0 - F) * (1.0 - metal) * albedo / PI;

    // Sun: Beer-Lambert to this depth, dappled by caustics.
    vec3 sun = sunAt(w, worldPos.y) * (1.0 + caustics(w, worldPos));
    // Soft tissue scatters more light around the edges than the shell.
    float wrap = mix(.26, .035, shell);
    float nlWrap = clamp((dot(n, l) + wrap) / (1.0 + wrap), 0.0, 1.0);
    vec3 lit = (diffuse * nlWrap + spec * nl * .6) * sun * PI;
    lit += albedo * (1.0 - metal) * ambientAt(w, n, worldPos.y);
    // Underwater rim: forward scattering lights silhouettes against the bright water.
    float rim = pow(1.0 - nv, 4.0);
    lit += cornea * smoothstep(.48,.9,reflect(-v,n).y) * vec3(.065,.145,.2);
    lit += rim * w.inscatter * 0.21;

    outColor = vec4(underwaterFog(w, lit, frame.eye.xyz, worldPos) * frame.origin.z, 1.0);
}
