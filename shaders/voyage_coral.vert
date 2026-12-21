#version 450
#include "voyage_frame.glsl"
#include "voyage_terrain.glsl"
layout(location=0) out vec3 pos;
layout(location=1) out vec3 surface;
layout(location=2) out vec3 normal;

// Cull a whole colony before evaluating the height field. The box spans
// the full seabed height range [-4,4] plus room for the tallest fingers.
bool outside(vec4 plane, vec2 centre) {
    float support = dot(abs(plane.xyz), vec3(1.5,5.,1.5));
    return dot(plane.xz, centre) + plane.w < -support;
}

// A colony is a low mound surrounded by an irregular spiral of smaller
// lobes, finger corals or fluted cups. Layer zero anchors the common base.
void main() {
    int width = int(frame.origin.w);
    int id = gl_InstanceIndex % (width*width), layer = gl_InstanceIndex / (width*width);
    vec2 tile = round(frame.eye.xz) + vec2(id % width, id / width) - width/2;
    ivec2 key = ivec2(mod(tile + frame.origin.xy, kPeriod));
    uint seed = latticeHash(key.x, key.y, 11u);
    vec3 r = vec3(seed & 1023u, (seed >> 10) & 1023u, (seed >> 20) & 1023u) / 1024.;
    vec2 centre = tile + r.xy;
    // At 23.5 m even the nearest tip is beyond the 22 m fog limit.
    // Distance only affects visibility, never the colony's dimensions.
    mat4 planes = transpose(frame.viewProj);
    if (distance(centre, frame.eye.xz) > 23.5 ||
        outside(planes[3]+planes[0], centre) || outside(planes[3]-planes[0], centre) ||
        outside(planes[3]+planes[1], centre) || outside(planes[3]-planes[1], centre)) {
        gl_Position = vec4(2,2,2,1);
        return;
    }
    vec2 bed = seabed(centre, frame.origin.xy);
    float cover = smoothstep(.08,.78,bed.y + .45*valueNoise(mod(centre+frame.origin.xy,kPeriod),2.,12u));
    float size = (.29 + .47*r.z) * cover;
    if (size < .03) {
        gl_Position = vec4(2,2,2,1);
        return;
    }
    float l = float(layer);
    float bud = fract(r.x*39.1+l*.618);
    float kind = fract(r.y*31.);
    float a = l*2.39996 + 6.283*r.y;
    vec2 axis = vec2(cos(a),sin(a));
    float angle = float(gl_VertexIndex % 12)*.52359878 + a;
    float t = float(gl_VertexIndex / 12) * .2;
    vec2 dir = vec2(cos(angle),sin(angle));
    float fluting = sin(5.*angle+2.*t) + .72*sin(3.*angle+7.*r.x);
    float radius = cos(1.5707963*t);
    float h = sin(1.5707963*t);
    float y = h*.65 - .13;
    vec2 offset = vec2(0);
    float hue = fract(r.x*7.);
    if (layer != 0) {
        float spread = .34+.64*fract(bud*7.1);
        offset = axis * spread * (.76+.24*t);
        float rise = .36 + .47*bud;
        radius *= .23 + .27*bud;
        y = -.09 + rise*h;
        if (kind < .33) {
            // Narrow fingers open into pale growing tips.
            radius *= .48;
            y = -.08 + rise*(.3*t+.94*h);
            hue = .7 + .22*bud;
        } else if (kind < .68) {
            // Folded cups have a sunlit lip and a recessed centre.
            radius *= .37 + 2.3*t;
            y = .01 + rise*(.78*h+.18*sin(3.141593*t));
            hue = .11+.18*bud;
        }
    }
    vec2 xz = offset + dir*radius*(.94+.11*fluting);
    pos.xz = centre + size*xz;
    pos.y = bed.x + size*(y + radius*.06*fluting);
    normal = vec3(dir.x*(1.-t), t, dir.y*(1.-t));
    surface = vec3(bed.y,hue,t);
    gl_Position = frame.viewProj * vec4(pos,1);
}
