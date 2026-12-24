#version 450
// Rippled Red Sea coral sand seabed with hull ambient occlusion, deep caustics & shark shadows.
#include "shipwreck_frame.glsl"
#include "shipwreck_water.glsl"

layout(location = 0) in vec3 worldPos;
layout(location = 1) in vec3 worldNormal;
layout(location = 0) out vec4 outColor;

void main() {
    WreckWater w = wreckWater(frame.eye.w);
    vec3 n = normalize(worldNormal);
    float pixel = length(fwidth(worldPos));
    float fineFilter = 1.0 - smoothstep(0.02, 0.09, pixel);

    float coarse = wreckNoise3(vec3(worldPos.x * 0.28, 0.0, worldPos.z * 0.28));
    float med = wreckNoise3(vec3(worldPos.x * 1.4, 0.0, worldPos.z * 1.4));
    float grit = wreckNoise3(vec3(worldPos.x * 7.5, 0.0, worldPos.z * 7.5)) * fineFilter;

    // Fine wind-driven sand ripples matching the wreck's settled sand collar.
    float ripplePhase = worldPos.x * 5.2 + 1.4 * coarse + 0.8 * sin(worldPos.z * 3.1);
    float ripple = sin(ripplePhase);
    float rippleSlope = cos(ripplePhase) * 0.14 * (1.0 - smoothstep(10.0, 32.0, distance(frame.eye.xyz, worldPos)));
    n = normalize(n + vec3(rippleSlope, 0.0, med * 0.06 * fineFilter));

    vec3 sand = vec3(0.30, 0.33, 0.27) * (0.90 + 0.07 * ripple + 0.09 * med + 0.09 * grit);
    // Subtle dark shell/rubble flecks scattered around the wreck's scour zone.
    vec2 hullBox = max(abs(worldPos.xz) - vec2(18.5, 4.1), vec2(0.0));
    float hullDist = length(hullBox);
    float rubble = smoothstep(0.32, 0.78, med + 0.45 * grit) * exp(-hullDist * 0.18);
    sand = mix(sand, vec3(0.14, 0.13, 0.10), rubble * 0.55);

    // Broad ambient occlusion & cast shadow from the 37m freighter resting on the sand.
    float keelAO = 1.0 - 0.58 * exp(-hullDist * hullDist * 0.16);
    // Directional hull shadow projected along sunDir onto the sand floor.
    vec2 sunProj = worldPos.xz + w.sunDir.xz / w.sunDir.y * 5.5;
    vec2 shadowBox = max(abs(sunProj) - vec2(17.5, 3.8), vec2(0.0));
    float hullSunShadow = 1.0 - 0.68 * exp(-dot(shadowBox, shadowBox) * 0.14);

    float sharkOcc = wreckSharkShadow(w, worldPos, frame.sharkShadow);
    float caust = wreckCaustics(w, worldPos);
    vec3 sun = wreckSunAt(w, worldPos.y) * max(dot(n, w.sunDir), 0.0) * (1.0 + caust) *
               hullSunShadow * (1.0 - 0.78 * sharkOcc);
    vec3 lit = sand * (wreckAmbient(w, n, worldPos.y) * keelAO + sun);

    outColor = vec4(wreckFog(w, max(lit, vec3(0.0)), frame.eye.xyz, worldPos) * frame.params.x, 1.0);
}
