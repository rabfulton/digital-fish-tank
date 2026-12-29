#version 450
#include "voyage_frame.glsl"
layout(location=0) in vec3 inPos;
layout(location=1) in vec3 inSurface;
layout(location=2) in vec3 inNormal;
layout(location=0) out vec3 pos;
layout(location=1) out vec3 surface; // metres above ground, colour seed, layer type
layout(location=2) out vec3 normal;
layout(push_constant) uniform Pass {
    float overhead, vertsPerRock, tableSize;
} pass;
layout(std430,set=0,binding=8) readonly buffer DenseMap { uint indices[]; };
layout(std430,set=0,binding=9) readonly buffer CoralVerts { float verts[]; };

vec3 read3(uint i) {
    return vec3(verts[i],verts[i+1],verts[i+2]);
}

void main() {
    pos = inPos;
    surface = inSurface;
    normal = inNormal;
    if (gl_InstanceIndex != 0) {
        uint instance = uint(gl_InstanceIndex);
        uint base = (instance & 4095u) * uint(pass.vertsPerRock);
        uint edges = (1u + ((instance >> 12) & 1u)) * uint(pass.tableSize);
        float morph = float(instance >> 13) / 65535.;
        uint edge = indices[edges + uint(gl_VertexIndex) - base];
        if (edge != 0xffffffffu) {
            // Collapse onto the coarse triangle, including its interpolated
            // attributes. Colour seed and material are constant per layer.
            uint a = (base + (edge & 65535u)) * 9u;
            uint b = (base + (edge >> 16)) * 9u;
            pos = mix(pos, .5*(read3(a)+read3(b)), morph);
            surface.x = mix(surface.x, .5*(verts[a+3]+verts[b+3]), morph);
            normal = mix(normal, .5*(read3(a+6)+read3(b+6)), morph);
        }
    }
    if (pass.overhead > .5)
        gl_Position = vec4((pos.xz-frame.reef.xy)*frame.reef.z*2., .5-pos.y*.08, 1.);
    else
        gl_Position = frame.viewProj * vec4(pos,1.);
}
