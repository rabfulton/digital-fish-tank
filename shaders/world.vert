#version 450
layout(location=0) in vec2 position;
layout(location=1) in vec2 texcoord;
layout(location=2) in vec4 color;
layout(location=0) out vec2 uv;
layout(location=1) out vec4 tint;
layout(location=2) out vec3 plume;
layout(push_constant) uniform Params {vec4 screen;vec4 camera;vec4 settings;} p;
void main(){
    vec2 screenUV=position/p.screen.xy;
    gl_Position=vec4(screenUV*2-1,0,1);
    uv=texcoord;
    tint=color;
    // Derive world position before render scaling, so zoom and low-resolution
    // rendering sample the exact same plume as the full-world smoke quad.
    plume=vec3(p.camera.xy+(screenUV-.5)*p.camera.zw,float(gl_InstanceIndex)*.01);
}
