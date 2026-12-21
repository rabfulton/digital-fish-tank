// Infinite seabed height field for the Open Voyage biome.
// Mirror of src/voyage_terrain.hpp. Keep constants and hash identical.
#ifndef VOYAGE_TERRAIN_GLSL
#define VOYAGE_TERRAIN_GLSL
const float kPeriod = 4096.0;
const float kBaseCell = 64.0;
const int kOctaves = 5;

uint latticeHash(int x, int z, uint octave) {
    uint h = uint(x) * 0x8da6b343u ^ uint(z) * 0xd8163841u ^ (octave + 1u) * 0xcb1ab31fu;
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return h;
}
float latticeValue(int x, int z, uint octave, int period) {
    x = x >= period ? x - period : x;
    z = z >= period ? z - period : z;
    return float(latticeHash(x, z, octave) & 0xffffffu) / float(0xffffff) * 2.0 - 1.0;
}
float valueNoise(vec2 p, float cell, uint octave) {
    int period = int(kPeriod / cell);
    vec2 g = p / cell, f = floor(g);
    ivec2 i = ivec2(f);
    vec2 u = g - f;
    u = u * u * u * (u * (u * 6.0 - 15.0) + 10.0);
    float a = latticeValue(i.x, i.y, octave, period), b = latticeValue(i.x + 1, i.y, octave, period);
    float c = latticeValue(i.x, i.y + 1, octave, period), d = latticeValue(i.x + 1, i.y + 1, octave, period);
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}
// Material noise for curved surfaces. Interpolate adjacent layers to
// keep the grain continuous even on steep rock faces and across UV seams.
// XZ must be non-negative and already wrapped for world-space samples.
float volumeNoise(vec3 p, float cell, uint seed) {
    float y = p.y / cell;
    uint slice = seed + uint(int(floor(y)));
    return mix(valueNoise(p.xz, cell, slice), valueNoise(p.xz, cell, slice+1u),
               smoothstep(0., 1., fract(y)));
}
// Returns (height, reefMask). `local` is local XZ, `origin` the wrapped origin offset.
vec2 seabed(vec2 local, vec2 origin) {
    vec2 w = mod(local + origin, kPeriod);
    float h = 0.0, amp = 1.0, cell = kBaseCell, total = 0.0;
    for (int o = 0; o < kOctaves; ++o) {
        h += amp * valueNoise(w, cell, uint(o));
        total += amp;
        amp *= 0.5;
        cell *= 0.5;
    }
    h /= total;
    float ridge = 1.0 - abs(valueNoise(w, 32.0, 7u));
    float reef = clamp((ridge - 0.55) * 3.0, 0.0, 1.0) * clamp(h * 1.5 + 0.6, 0.0, 1.0);
    return vec2(-1.5 + 2.5 * h + 3.0 * reef * reef, reef);
}
#endif
