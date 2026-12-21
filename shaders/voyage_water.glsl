// Shared underwater light transport for the Open Voyage biome.
// Used by voyage_creature.frag, voyage_seabed.frag and the backdrop pass so the
// hero animal, the floor and the open water agree on colour at every distance.
// All lengths in metres, world space (+Y up). Surface plane at y = surfaceY.
#ifndef VOYAGE_WATER_GLSL
#define VOYAGE_WATER_GLSL

struct Water {
    vec3 sigmaT;      // extinction per metre (absorption + scattering), red >> blue
    vec3 inscatter;   // colour of the water column at infinity, looking horizontally
    vec3 sunDir;      // direction TOWARD the sun after refraction (mostly +Y)
    vec3 sunColor;    // irradiance just under the surface
    float surfaceY;   // world Y of the sea surface
    float time;
    vec2 origin;      // wrapped floating origin (voyage_terrain), keeps caustics continuous
};

// Concept footage is ~8-15 m deep, clear tropical water.
Water defaultWater(float time, vec2 origin) {
    Water w;
    w.sigmaT = vec3(0.178, 0.095, 0.080);
    w.inscatter = vec3(.001,.114,.38);
    w.sunDir = normalize(vec3(0.39, 1.0, 0.27));
    w.sunColor = vec3(4.72, 3.34, 2.91);
    w.surfaceY = 12.0;
    w.time = time;
    w.origin = origin;
    return w;
}

// Light reaching depth y from the sun (Beer-Lambert along the refracted ray).
vec3 sunAt(Water w, float y) {
    float path = max(w.surfaceY - y, 0.0) / max(w.sunDir.y, 0.2);
    return w.sunColor * exp(-w.sigmaT * path);
}

// The gap between the nearest two wave centres narrows at a caustic.
// Wrap lattice keys too, so a floating-origin shift cannot move the light.
float causticLayer(vec2 p, float t) {
    vec2 i = floor(p), f = fract(p);
    vec2 nearest = vec2(8.);
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            vec2 g = vec2(x,y);
            vec2 cell = mod(i+g,4096.);
            vec2 h = fract(sin(vec2(dot(cell,vec2(127.1,311.7)),dot(cell,vec2(269.5,183.3)))) * 43758.5453);
            vec2 o = g + .5 + .38*sin(t + 6.2831*h) - f;
            float d = dot(o,o);
            nearest = vec2(min(nearest.x,d),min(nearest.y,max(nearest.x,d)));
        }
    return nearest.y - nearest.x;
}
float caustics(Water w, vec3 worldPos) {
    vec2 p = mod(worldPos.xz + w.origin + w.sunDir.xz/w.sunDir.y*(w.surfaceY-worldPos.y),4096.);
    vec2 q = p + .12*sin(p.yx*3.14159265 + w.time*.63)
               + .042*cos(p*6.2831853 + p.yx*9.424778 - w.time*.85);
    float edge = causticLayer(q,w.time*.84);
    float pool = sin(p.x*1.570796 + sin(p.y*3.141593+w.time*.45) - w.time*.57);
    float fade = exp(-.083*max(w.surfaceY-worldPos.y,0.));
    return (.95*exp(-12.*edge) + .49*pool - .15)*fade;
}

// Colour of the open water seen along direction `v` from depth y (no geometry hit).
vec3 waterBackdrop(Water w, vec3 v, float y) {
    float up = clamp(v.y, -1.0, 1.0);
    vec3 down = w.inscatter * 0.25;
    vec3 horizon = w.inscatter;
    vec3 overhead = w.inscatter * 2.2 + vec3(0.024, 0.22, 0.20);
    vec3 c = mix(down,horizon,smoothstep(-.92,.16,up));
    c = mix(c,overhead,smoothstep(-.11,1.,up));
    // Snell's window: bright disc looking straight up (half-angle ~48.6 deg).
    float shimmer = sin(v.x*42.+w.time*.7)*sin(v.z*66.-w.time*.5);
    float window = smoothstep(.59,.74,up + .018*shimmer);
    c *= 1. + .11*window*shimmer;
    c += window * sunAt(w, y) * 0.35;
    // Integrate broad shafts in a pair of slanted planes through the water.
    vec2 slope = v.xz - v.y*w.sunDir.xz/w.sunDir.y;
    float wave = dot(slope,vec2(.8,.6));
    float shafts = sin(wave*22.+sin(37.*slope.x + w.time*.22)+w.time*.16)
                 + .5*sin(53.*wave + sin(16.*slope.y) - w.time*.33);
    c *= 1. + (.045 + .05*max(up,0.))*shafts;
    c += window * vec3(.11,.34,.36) * pow(max(0.,dot(v,w.sunDir)),12.);
    return c * exp(-0.045 * max(w.surfaceY - y, 0.0));
}

// Apply view-path attenuation and in-scattering to a lit surface colour.
vec3 underwaterFog(Water w, vec3 surface, vec3 eye, vec3 worldPos) {
    vec3 d = worldPos - eye;
    float dist = length(d);
    vec3 T = exp(-w.sigmaT * dist) * (1. - smoothstep(13.,22.,dist));
    return surface * T + waterBackdrop(w, d / max(dist, 1e-4), eye.y) * (1.0 - T);
}

// Ambient: hemisphere between surface-lit water above and sand bounce below.
vec3 ambientAt(Water w, vec3 n, float y) {
    vec3 sky = w.inscatter * .51 + 0.12 * sunAt(w, y);
    vec3 ground = vec3(0.30, 0.34, 0.30) * 0.25 * sunAt(w, y);
    return mix(ground, sky, 0.5 + 0.5 * n.y);
}
#endif
