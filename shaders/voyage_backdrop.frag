#version 450
#include "voyage_frame.glsl"
#include "voyage_water.glsl"
layout(set=0,binding=4) uniform sampler2D waves;
layout(location=0) in vec3 ray;
layout(location=0) out vec4 color;

// k is an integer wave vector in the 256 m floating-origin cell. Rotate
// slopes back into world space after sampling the wind-aligned field.
vec4 waveBand(vec2 p, mat2 dp, vec2 k, float travel) {
    mat2 basis = mat2(k.x, -k.y, k.y, k.x);
    vec2 uv = (basis * p - vec2(travel * length(k), 0.)) / 256.;
    vec4 wave = (textureGrad(waves, uv, basis * dp[0], basis * dp[1]) * 255. - 128.) * (3.5 / 127.);
    wave.xy = wave.xy * basis / length(k);
    return wave;
}

vec3 surfaceLight(Water w, vec3 v, float depth) {
    // Project onto the mean surface. Compute the texture footprint before
    // any early returns or wave displacement so steep facets stay filtered.
    float elevation = max(.14, v.y);
    vec2 slope = v.xz / elevation;
    vec2 p = frame.eye.xz + slope * depth;
    mat2 dp = mat2(dFdx(p), dFdy(p)) / 256.;
    vec3 water = waterColumn(w, v, depth);
    if (v.y < .12)
        return water;

    float t = w.time;
    float sun = max(0., dot(v, w.sunDir));
    float s2 = sun * sun, s4 = s2 * s2, s8 = s4 * s4;
    float glow = s8 * s4 * sun;

    // The larger waves displace the intersection for shorter waves. Two
    // crossing ripple trains break up the long crests into silver fragments.
    vec4 swell = waveBand(p, dp, vec2(3., 1.), .64*t);
    p += slope * (.044*swell.z) + swell.xy * .045;
    vec4 chop = waveBand(p, dp, vec2(6., 6.), .43*t);
    p += slope * (.018*chop.z) + chop.xy * .022;
    vec4 wave = waveBand(p, dp, vec2(12., 3.), .31*t);
    vec4 ripple = waveBand(p + .008*wave.xy, dp, vec2(24., 17.), .24*t);
    vec4 shortWave = waveBand(p, dp, vec2(46., 15.), .155*t);
    vec4 fine = waveBand(p, dp, vec2(76., 64.), .115*t);
    vec4 crossSea = waveBand(p + .009*ripple.xy, dp, vec2(-35., 47.), .21*t);
    vec4 crossFine = waveBand(p + .006*crossSea.xy, dp, vec2(-79., 37.), .11*t);
    vec2 g = .039*swell.xy + .047*chop.xy + .042*wave.xy + .029*ripple.xy
           + .019*shortWave.xy + .018*fine.xy;
    g += .029*crossSea.xy + .018*crossFine.xy;

    // Soften the edge of Snell's window and narrow it away from the sun.
    vec3 n = normalize(vec3(-g.x, 1., -g.y));
    float mu = dot(n, v) - .055 * (1. - s8);
    float sky = smoothstep(.632, .682, mu);
    float skyCos = sqrt(max(0., 1. - 1.777 * (1. - mu*mu)));
    float alignment = max(0., dot(normalize(v + vec3(g.x, 0., g.y)*.52), w.sunDir));
    float a2 = alignment * alignment, a4 = a2 * a2, a8 = a4 * a4;
    float highlight = a8 * a8 * a4;
    vec3 skyColor = vec3(.74, 1., 1.54) + vec3(1.8, 2.15, 2.35) * highlight;
    float crest = .18*swell.w + .28*chop.w + .21*wave.w + .22*ripple.w + .11*fine.w;
    float haze = smoothstep(.25, .83, v.y);
    float transmission = exp(-.15 * max(depth/elevation - 9., 0.));
    vec3 light = (.72 + .30*skyCos + .18*crest + .025*crossSea.w + .035*fine.w) * skyColor * sky;
    light += vec3(.50, .78, 1.15) * exp(-abs(mu - .672)*63.) * (.72 + .36*crest);

    float scatter = .44 + .1*swell.w + .06*chop.w + .10*wave.w;
    water += vec3(.12, .18, .28) * scatter * (.1 + .9*glow) * haze;
    water += vec3(.4, .51, .62) * smoothstep(.71, .9, v.y) * (glow * sun);

    // Sample around the sun axis so the shafts converge on the light as
    // the camera banks. Use a broad mip for the scattered light.
    vec3 side = cross(w.sunDir, vec3(0., 1., 0.));
    float angle = atan(dot(v, normalize(side)), dot(v, normalize(cross(side, w.sunDir))));
    float shaft = textureLod(waves, vec2(angle*.26 + .001*t, .53 - .004*t), 2.).b - .5;
    float beam = textureLod(waves, vec2(angle*.98 - .004*t, .26 + .004*t), 2.).b - .5;
    float volume = (s8 * sun) * smoothstep(.17, .66, v.y);
    water += vec3(.062, .09, .15) * volume * (1. + 1.5*shaft + 1.1*beam + .40*scatter);
    water += vec3(.17, .25, .38) * transmission * max(0., crossSea.w) * max(0., crossFine.w)
           * .5 * smoothstep(.47, .68, mu);
    return water + light * transmission * smoothstep(.30, .55, v.y);
}

void main() {
    vec3 v = normalize(ray);
    Water w = defaultWater(frame.eye.w, frame.origin.xy);
    float depth = max(.01, w.surfaceY - frame.eye.y);
    color = vec4(surfaceLight(w, v, depth) * frame.origin.z, 1.);
}
