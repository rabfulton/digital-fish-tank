#version 450
#include "shipwreck_frame.glsl"
#include "shipwreck_water.glsl"

layout(location = 0) in vec3 worldPos;
layout(location = 1) in vec3 skin;
layout(location = 2) in vec4 fishTint;
layout(location = 0) out vec4 outColor;

void main() {
    WreckWater w = wreckWater(frame.eye.w);
    bool fin = skin.z > 1.5;
    vec3 n = normalize(cross(dFdx(worldPos), dFdy(worldPos)));
    vec3 v = normalize(frame.eye.xyz - worldPos);
    if (dot(n, v) < 0.0) n = -n;

    float flank = fin ? 0.55 : clamp(abs(skin.z), 0.0, 1.0);
    float belly = smoothstep(0.05, 0.35, skin.y);
    float eye = 1.0 - smoothstep(0.018, 0.036, distance(skin.xy, vec2(0.32, -0.025)));

    vec3 base = mix(fishTint.rgb * 0.45, fishTint.rgb, 0.35 + 0.65 * flank);
    base = mix(base, vec3(0.92, 0.95, 0.98), belly * 0.45);
    if (fin)
        base *= 0.85;
    base *= 1.0 - 0.85 * eye;

    // Slight darkening when tucked deep inside the hull's shadowed cargo holds,
    // contrasted with a crisp silvery/golden flash when startled by a shark!
    float inHold = smoothstep(-10.5, -8.0, worldPos.x) * (1.0 - smoothstep(4.5, 6.8, worldPos.x)) *
                   (1.0 - smoothstep(1.8, 3.3, abs(worldPos.z))) * (1.0 - smoothstep(2.0, 4.6, worldPos.y));
    float shade = mix(1.0, 0.52, inHold);

    vec3 h = normalize(v + w.sunDir);
    float nl = clamp((dot(n, w.sunDir) + 0.35) / 1.35, 0.0, 1.0);
    float spec = pow(max(dot(n, h), 0.0), 18.0) * (0.45 + 0.85 * fishTint.w);
    vec3 sun = wreckDirectSun(w, worldPos) * (1.0 + 0.7 * wreckCaustics(w, worldPos)) * wreckVisibility(worldPos, n, 2);
    vec3 lit = base * (wreckAmbient(w, n, worldPos.y) * shade + sun * nl) +
               vec3(0.9, 0.96, 1.0) * spec * sun * 0.6;

    outColor = vec4(wreckFog(w, max(lit, vec3(0.0)), frame.eye.xyz, worldPos) * frame.params.x, 1.0);
}
