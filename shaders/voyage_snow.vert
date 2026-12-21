#version 450
#include "voyage_frame.glsl"
#include "voyage_terrain.glsl"
layout(location=0) out vec2 uv;
layout(location=1) out float opacity;
void main() {
    const vec2 corners[] = vec2[](vec2(-1,-1),vec2(-1,1),vec2(1,-1),vec2(1,-1),vec2(-1,1),vec2(1,1));
    uv = corners[gl_VertexIndex];
    int i = gl_InstanceIndex;
    vec3 a = vec3(latticeHash(i,1,0u),latticeHash(i,2,0u),latticeHash(i,3,0u)) / 4294967296.;
    vec3 p = 16.*a + vec3(.12*sin(a.z*32.+frame.eye.w*.56), -.023*frame.eye.w, .042*frame.eye.w);
    p.xz -= frame.origin.xy;
    vec3 delta = mod(p - frame.eye.xyz + 8.,16.) - 8.;
    float d = length(delta);
    opacity = (.05+.43*a.y*a.y) * smoothstep(.12,.72,d) * (1.-smoothstep(3.,7.9,d));
    gl_Position = frame.viewProj * vec4(frame.eye.xyz + delta,1);
    gl_Position.xy += uv * (.002 + .007*a.x*a.x + .001*d);
}
