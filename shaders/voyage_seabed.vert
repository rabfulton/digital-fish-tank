#version 450
#include "voyage_frame.glsl"
#include "voyage_terrain.glsl"
layout(location=0) in vec2 chunkOrigin;
layout(set=0,binding=3) uniform sampler2D reliefMap;
layout(location=0) out vec3 pos;
layout(location=1) out vec3 surface; // reef density, ground marker, accumulated silt
layout(location=2) out vec3 normal;

float obstruction(vec2 uv, vec2 delta) {
    return smoothstep(.005,.135,textureLod(reliefMap,uv+delta*frame.reef.z,0.).g);
}

void main() {
    // 32x32-cell chunks on the shared 12.5 cm lattice, frustum-culled on CPU.
    vec2 cell = vec2(gl_VertexIndex % 33, gl_VertexIndex / 33) + chunkOrigin;
    vec2 xz = (round(frame.eye.xz * 8.) + cell) * .125;
    vec2 bed = seabed(xz, frame.origin.xy);
    vec2 delta = xz-frame.eye.xz;
    float silt = 0.;
    if (dot(delta,delta)<64.) {
        vec2 uv = .5 + (xz-frame.reef.xy)*frame.reef.z;
        // Scour the upstream toe and bank a low drift in the lee. The
        // relief samples are in metres and follow the irregular footprint.
        vec2 current = vec2(.18,.06);
        vec2 across = vec2(-current.y,current.x)*.7;
        float drift = obstruction(uv,-current) + .6*obstruction(uv,-2.*current)
                    + .45*(obstruction(uv,-current+across) + obstruction(uv,-current-across));
        float scour = obstruction(uv,current*.68) + .4*obstruction(uv,vec2(0));
        silt = clamp(.58*drift - .79*scour,-1.,1.) * (1.-smoothstep(6.,8.,length(delta)));
    }
    pos = vec3(xz.x,bed.x+.041*silt,xz.y);
    normal = vec3(0,1,0);
    surface = vec3(bed.y,-1,silt);
    gl_Position = frame.viewProj * vec4(pos,1);
}
