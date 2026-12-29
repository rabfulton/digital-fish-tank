// Infinite seabed height field for the Open Voyage biome.
// Mirror of src/voyage_terrain.hpp. Keep constants and hash identical.
#ifndef VOYAGE_TERRAIN_GLSL
#define VOYAGE_TERRAIN_GLSL
const float kPeriod = 4096.0;
const float kBaseCell = 64.0;
const int kOctaves = 5;

uint mixHash(uint h) {
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return h;
}
uint latticeHash(int x, int z, uint octave) {
    uint h = uint(x) * 0x8da6b343u ^ uint(z) * 0xd8163841u ^ (octave + 1u) * 0xcb1ab31fu;
    return mixHash(h);
}
float hashToUnit(uint h) {
    return float(mixHash(h) & 0xffffffu) / float(0xffffff) * 2.0 - 1.0;
}
float latticeValue(int x, int z, uint octave, int period) {
    x = x >= period ? x - period : x;
    z = z >= period ? z - period : z;
    return float(latticeHash(x, z, octave) & 0xffffffu) / float(0xffffff) * 2.0 - 1.0;
}
float valueNoise(vec2 p, float cell, uint octave) {
    float invCell = 1.0 / cell;
    int period = int(kPeriod * invCell);
    vec2 g = p * invCell, f = floor(g);
    ivec2 i = ivec2(f);
    vec2 u = g - f;
    u = u * u * u * (u * (u * 6.0 - 15.0) + 10.0);
    int x0 = i.x >= period ? i.x - period : i.x;
    int x1 = i.x + 1 >= period ? i.x + 1 - period : i.x + 1;
    int z0 = i.y >= period ? i.y - period : i.y;
    int z1 = i.y + 1 >= period ? i.y + 1 - period : i.y + 1;
    uint hx0 = uint(x0) * 0x8da6b343u, hx1 = uint(x1) * 0x8da6b343u;
    uint hz0 = uint(z0) * 0xd8163841u, hz1 = uint(z1) * 0xd8163841u;
    uint s = (octave + 1u) * 0xcb1ab31fu;
    float a = hashToUnit(hx0 ^ hz0 ^ s), b = hashToUnit(hx1 ^ hz0 ^ s);
    float c = hashToUnit(hx0 ^ hz1 ^ s), d = hashToUnit(hx1 ^ hz1 ^ s);
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}
// Material noise for curved surfaces. Interpolate adjacent layers to
// keep the grain continuous even on steep rock faces and across UV seams.
// XZ must be non-negative and already wrapped for world-space samples.
float volumeNoise(vec3 p, float cell, uint seed) {
    float invCell = 1.0 / cell;
    float y = p.y * invCell;
    float yf = floor(y);
    uint slice = seed + uint(int(yf));
    int period = int(kPeriod * invCell);
    vec2 g = p.xz * invCell, f = floor(g);
    ivec2 i = ivec2(f);
    vec2 u = g - f;
    u = u * u * u * (u * (u * 6.0 - 15.0) + 10.0);
    int x0 = i.x >= period ? i.x - period : i.x;
    int x1 = i.x + 1 >= period ? i.x + 1 - period : i.x + 1;
    int z0 = i.y >= period ? i.y - period : i.y;
    int z1 = i.y + 1 >= period ? i.y + 1 - period : i.y + 1;
    uint hx0 = uint(x0) * 0x8da6b343u, hx1 = uint(x1) * 0x8da6b343u;
    uint hz0 = uint(z0) * 0xd8163841u, hz1 = uint(z1) * 0xd8163841u;
    uint h00 = hx0 ^ hz0, h10 = hx1 ^ hz0, h01 = hx0 ^ hz1, h11 = hx1 ^ hz1;
    uint s0 = (slice + 1u) * 0xcb1ab31fu;
    uint s1 = (slice + 2u) * 0xcb1ab31fu;
    float v0 = mix(mix(hashToUnit(h00 ^ s0), hashToUnit(h10 ^ s0), u.x),
                   mix(hashToUnit(h01 ^ s0), hashToUnit(h11 ^ s0), u.x), u.y);
    float v1 = mix(mix(hashToUnit(h00 ^ s1), hashToUnit(h10 ^ s1), u.x),
                   mix(hashToUnit(h01 ^ s1), hashToUnit(h11 ^ s1), u.x), u.y);
    float t = y - yf;
    return mix(v0, v1, t * t * (3.0 - 2.0 * t));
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
