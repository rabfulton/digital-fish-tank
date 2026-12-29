#version 450
// One-time-per-reef-update bake of seabed reef lighting (ambient occlusion, sun shade, trapped silt)
// from the top-down reliefMap, replacing 23 reliefMap fetches per seabed fragment with 1 bilinear fetch.
#include "voyage_frame.glsl"
#include "voyage_water.glsl"
#include "voyage_terrain.glsl"

layout(set = 0, binding = 3) uniform sampler2D reliefMap;
layout(location = 0) out vec4 outLight; // r = occlusion, g = sun shade, b = trapped * 0.5

float obstruction(vec2 uv, vec2 delta) {
    return smoothstep(.005, .135, textureLod(reliefMap, uv + delta * frame.reef.z, 0.).g);
}

float bedY(float h, vec2 uv) {
    vec2 current = vec2(.18, .06);
    vec2 across = vec2(-current.y, current.x) * .7;
    float drift = obstruction(uv, -current) + .6 * obstruction(uv, -2. * current)
                + .45 * (obstruction(uv, -current + across) + obstruction(uv, -current - across));
    float scour = obstruction(uv, current * .68) + .4 * obstruction(uv, vec2(0));
    float silt = clamp(.58 * drift - .79 * scour, -1., 1.);
    return h + .041 * silt;
}

float blocker(vec2 uv, float y, float bias, float softness) {
    vec4 sampleHeight = textureLod(reliefMap, uv, 0.);
    float rise = sampleHeight.r / max(.001, sampleHeight.a) - y;
    return sampleHeight.a * smoothstep(.0, .026, sampleHeight.g) * smoothstep(bias, bias + softness, rise);
}

void main() {
    vec2 uv = gl_FragCoord.xy / (0.5 * vec2(textureSize(reliefMap, 0)));
    vec2 xz = frame.reef.xy + (uv - 0.5) / frame.reef.z;
    float h = seabed(xz, frame.origin.xy).x;
    float y = bedY(h, uv);
    vec3 n;
    if (frame.reef.w > 0.0) {
        // The light pass covers a regular world-space grid. On Low/Medium
        // use neighbouring fragments instead of evaluating four more heights.
        n = normalize(vec3(-dFdx(h), frame.reef.w, -dFdy(h)));
    } else {
        float eps = 0.125;
        float yL = seabed(xz - vec2(eps, 0.0), frame.origin.xy).x;
        float yR = seabed(xz + vec2(eps, 0.0), frame.origin.xy).x;
        float yD = seabed(xz - vec2(0.0, eps), frame.origin.xy).x;
        float yU = seabed(xz + vec2(0.0, eps), frame.origin.xy).x;
        n = normalize(vec3(yL - yR, 2.0 * eps, yD - yU));
    }

    Water w = defaultWater(frame.eye.w, frame.origin.xy);
    float nearOcclusion = 0., farOcclusion = 0.;
    const float kDiag = 0.7071067811865476;
    const vec2 kRays[8] = vec2[8](
        vec2( 1.0,  0.0), vec2( kDiag,  kDiag),
        vec2( 0.0,  1.0), vec2(-kDiag,  kDiag),
        vec2(-1.0,  0.0), vec2(-kDiag, -kDiag),
        vec2( 0.0, -1.0), vec2( kDiag, -kDiag)
    );
    float nearStep = .072 * frame.reef.z;
    float farStep = .176 * frame.reef.z;
    for (int i = 0; i < 8; ++i) {
        vec2 ray = kRays[i];
        float facing = clamp(1. + dot(n.xz, ray), 0., 1.);
        nearOcclusion += facing * blocker(uv + ray * nearStep, y, .008, .068);
        farOcclusion += facing * blocker(uv + ray * farStep, y, .021, .192);
    }
    float shade = 0.;
    vec2 slope = w.sunDir.xz / w.sunDir.y * frame.reef.z;
    for (int i = 0; i < 7; ++i) {
        float rise = .034 + float(i * i) * .019;
        shade = max(shade, blocker(uv + slope * rise, y + rise, .004, .036 + .19 * rise));
    }
    float occlusion = min(.8, .139 * nearOcclusion + .091 * farOcclusion);
    float trapped = .113 * nearOcclusion + .076 * farOcclusion;
    outLight = vec4(occlusion, shade, trapped * 0.5, 1.0);
}
