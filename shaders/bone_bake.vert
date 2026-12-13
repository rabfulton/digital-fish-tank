#version 450
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
layout(location=2) in vec2 aoStain;
layout(location=0) out vec3 world;
layout(location=1) out vec3 n;
layout(location=2) out vec2 material;
layout(push_constant) uniform BonePush { vec4 camera, eye, x, y, z; } p;
void main() {
    vec4 v=vec4(position,1.);
    world=vec3(dot(p.x,v),dot(p.y,v),dot(p.z,v));
    n=vec3(dot(p.x.xyz,normal),-dot(p.y.xyz,normal),dot(p.z.xyz,normal));
    material=aoStain;
    // Invert the grotto camera ray at this Z. Keep the perspective divisor
    // in W for correct interpolation of normals, material and position.
    float w=1.-world.z/p.eye.z;
    vec2 clip=(world.xy-p.eye.xy+(p.eye.xy-p.camera.xy)*w)*2./p.camera.zw;
    gl_Position=vec4(clip,w-.5,w);
}
