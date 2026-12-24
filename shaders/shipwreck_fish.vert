#version 450
// Instanced 3D sheltering reef fish around MV Hebat Allah (anthias, glassy sweepers & chromis).
// Reads FishInstance (32 bytes per instance) and expands sculpted 3D body + fins from sardine_shape.glsl.
layout(location = 0) in vec4 inPosSize; // xyz position, w length in metres
layout(location = 1) in vec4 inVelMeta; // xyz velocity, w packed species + panic + tail phase

#include "shipwreck_frame.glsl"
#include "sardine_shape.glsl"

layout(location = 0) out vec3 worldPos;
layout(location = 1) out vec3 skin;      // local x, y, flank/fin flag
layout(location = 2) out vec4 fishTint;  // rgb species base, w panic flash

void main() {
    vec3 pos = inPosSize.xyz;
    float size = inPosSize.w;
    // Persistent pitch-bounded unit heading from 3D Boids (|fwd.y| <= 0.58, so world +Y never flips!).
    vec3 fwd = normalize(inVelMeta.xyz);
    vec3 side = normalize(cross(vec3(0.0, 1.0, 0.0), fwd));
    vec3 up = cross(fwd, side);

    float meta = inVelMeta.w;
    float species = floor(meta / 4096.0);
    float rem = meta - species * 4096.0;
    float panic = floor(rem / 32.0) / 63.0;
    float phase = rem - floor(rem / 32.0) * 32.0;

    int j = gl_VertexIndex;
    vec3 v;
    if (j >= 72) {
        v = vec3(fins[j - 72], 0.0);
        skin = vec3(v.xy, 2.0);
    } else {
        vec3 station = stations[j / 8];
        float theta = float(j % 8) * 0.785398163;
        v = vec3(station.x, station.yz * vec2(cos(theta), sin(theta)));
        skin = vec3(v.xy, cos(theta));
    }

    // Crisp carangiform tail wag scaled up when startled back into shelter!
    float flex = max(0.29 - v.x, 0.0);
    float wagAmp = 0.16 + 0.16 * panic;
    v.z += wagAmp * flex * flex * sin(phase + v.x * 6.5);

    // Slightly deeper reef-fish profile than pelagic sardines.
    float bodyScale = species < 0.5 ? 1.85 : (species < 1.5 ? 1.65 : 1.75);
    vec3 local = fwd * v.x + side * (v.z * 1.45) - up * (v.y * bodyScale);
    // Fade smoothly if practically touching the lens.
    float camDist = distance(frame.eye.xyz, pos);
    size *= smoothstep(0.35, 1.15, camDist);
    worldPos = pos + local * size;

    // 3 iconic Red Sea shipwreck schooling species:
    //   0: Lyretail Anthias (vivid warm copper-orange / coral-gold)
    //   1: Glassy Sweeper (warm translucent bronze-silver that flashes bright in shadow)
    //   2: Blue-Green Chromis (iridescent seafoam-turquoise)
    vec3 col = species < 0.5 ? vec3(1.45, 0.34, 0.05)
             : species < 1.5 ? vec3(0.86, 0.78, 0.62)
                             : vec3(0.24, 0.88, 0.92);
    fishTint = vec4(col, panic);
    gl_Position = frame.viewProj * vec4(worldPos, 1.0);
}
