#version 450
// Rippled Red Sea coral sand seabed with hull ambient occlusion, deep caustics & shark shadows.
#include "shipwreck_frame.glsl"
#include "shipwreck_water.glsl"

layout(location = 0) in vec3 worldPos;
layout(location = 1) in vec3 worldNormal;
layout(location = 2) in vec2 bed; // keel distance, stone contact
layout(location = 0) out vec4 outColor;

void main() {
    WreckWater w = wreckWater(frame.eye.w);
    vec3 n = normalize(worldNormal);
    float pixel = length(fwidth(worldPos));
    float fineFilter = 1.0 - smoothstep(0.02, 0.09, pixel);

    float coarse = wreckNoise3(vec3(worldPos.x * 0.28, 0.0, worldPos.z * 0.28));
    float med = wreckNoise3(vec3(worldPos.x * 1.4, 0.0, worldPos.z * 1.4));
    float grit = wreckNoise3(vec3(worldPos.x * 7.5, 0.0, worldPos.z * 7.5)) * fineFilter;

    // Ripples bend around the hull and die out in newly deposited silt.
    float edge = max(bed.x, 0.0);
    float lee = exp(-0.29 * edge);
    float band = smoothstep(0.55, 5.0, edge + 1.2 * coarse) * (1.0 - bed.y);
    float phase = worldPos.x * 5.2 + 1.4 * coarse + 0.8 * sin(worldPos.z * 3.1)
                  + 2.8 * lee * sin(0.67 * worldPos.x + worldPos.z * 1.2);
    float ripple = sin(phase) * band;
    float slope = cos(phase) * band * 0.14 * (1.0 - smoothstep(10.0, 32.0, distance(frame.eye.xyz, worldPos)));
    n = normalize(n + vec3(slope, 0.0, med * 0.06 * fineFilter));

    vec3 sand = vec3(0.30, 0.33, 0.27) * (0.90 + 0.07 * ripple + 0.09 * med + 0.09 * grit);
    float rubble = smoothstep(0.28, 0.76, med + 0.45 * grit) * lee;
    sand = mix(sand, vec3(0.14, 0.13, 0.10), rubble * 0.55);
    float keelAO = 1.0 - 0.60 * exp(-edge * edge * 0.62);
    sand *= (1.0 - 0.38 * bed.y) * (1.0 - 0.12 * lee);
    float visibility = wreckVisibility(worldPos, worldNormal, frame.params.y < 0.5 ? 2 : 4);
    float caust = wreckCaustics(w, worldPos);
    vec3 sun = wreckDirectSun(w, worldPos) * max(dot(n, w.sunDir), 0.0) * (1.0 + caust) *
               visibility;
    vec3 lit = sand * (wreckAmbient(w, n, worldPos.y) * keelAO + sun);

    outColor = vec4(wreckFog(w, max(lit, vec3(0.0)), frame.eye.xyz, worldPos) * frame.params.x, 1.0);
}
