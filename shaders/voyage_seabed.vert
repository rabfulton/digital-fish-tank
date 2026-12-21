#version 450
#include "voyage_frame.glsl"
#include "voyage_terrain.glsl"
layout(location=0) out vec3 pos;
layout(location=1) out vec3 surface; // reef density, coral variation, relative height
layout(location=2) out vec3 normal;
void main() {
    vec2 cell = vec2(gl_VertexIndex % 193, gl_VertexIndex / 193) - 96.;
    // Fixed world lattice all the way past the fog limit. Sliding the
    // window adds a row at the edge without retessellating visible rock.
    vec2 xz = (round(frame.eye.xz * 4.) + cell) * .25;
    vec2 floorSample = seabed(xz, frame.origin.xy);
    pos = vec3(xz.x, floorSample.x, xz.y);
    normal = vec3(0,1,0);
    surface = vec3(floorSample.y, -1, 0);
    gl_Position = frame.viewProj * vec4(pos, 1);
}
