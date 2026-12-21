#version 450
#include "voyage_frame.glsl"
#include "voyage_terrain.glsl"
#include "sardine_shape.glsl"
layout(location=2) out vec3 skin;
layout(location=0) out vec3 pos;
layout(location=1) out vec3 tint;

// Four loosely synchronised groups patrol separate patches of the reef.
// The same world cell always sees the same school, including during a cut.
void main() {
    int i = gl_InstanceIndex, group = i/8;
    vec2 tile = floor(frame.eye.xz / 8.) + vec2(group%2,group/2) - step(vec2(.5),1.-fract(frame.eye.xz/8.));
    vec2 centre = tile*8.+4.;
    vec3 r = vec3(latticeHash(i%8,0,1u),latticeHash(i%8,1,1u),latticeHash(i%8,2,1u)) / 4294967296.;
    ivec2 key = ivec2(mod(centre + frame.origin.xy, kPeriod));
    float a = frame.eye.w*.28 + float(latticeHash(key.x,key.y,21u) & 1023u)*.00614 + r.y*.33;
    float size = (.075 + .09*r.x) * (1.-smoothstep(5.,8.,distance(centre, frame.eye.xz)));
    vec2 f = vec2(cos(a),sin(a)), side = vec2(-f.y,f.x);
    vec2 p = centre - side*(2.3+r.x) + (r.xz-.5)*2.;
    float y = seabed(p,frame.origin.xy).x + .9 + r.y*.76 + .15*sin(a*4.);
    int j = gl_VertexIndex;
    vec3 v;
    if (j >= 72) {
        v = vec3(fins[j-72],0.);
        skin = vec3(v.xy,2.);
    } else {
        vec3 station = stations[j/8];
        float theta = float(j%8)*.785398163;
        v = vec3(station.x,station.yz*vec2(cos(theta),sin(theta)));
        skin = vec3(v.xy,cos(theta));
    }
    float flex = max(.29-v.x,0.);
    v.z += .15*flex*flex*sin(18.*frame.eye.w+32.*r.z+v.x*6.);
    size *= smoothstep(.65,1.8,distance(frame.eye.xyz,vec3(p.x,y,p.y)));
    pos = vec3(p.x,y,p.y) + size*(vec3(f.x,0,f.y)*v.x + vec3(side.x,0,side.y)*v.z*1.6 - vec3(0,v.y*1.65,0));
    tint = mix(vec3(1.1,.022,.03),vec3(1.45,.24,.025),r.z);
    gl_Position = frame.viewProj * vec4(pos,1);
}
