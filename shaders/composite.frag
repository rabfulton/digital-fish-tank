#version 450
layout(location=0) in vec2 uv;
layout(location=0) out vec4 color;
layout(set=0,binding=0) uniform sampler2D scene;
layout(set=0,binding=1) uniform sampler2D bloom;
layout(push_constant) uniform Params {vec4 screen;vec4 camera;vec4 settings;} p;
float hash(vec2 v){return fract(sin(dot(v,vec2(12.9898,78.233)))*43758.5453);}
void main(){
    vec3 c=texture(scene,uv).rgb+texture(bloom,uv).rgb*p.screen.w;
    c=vec3(1)-exp(-c*1.3);
    // Swapchain uses UNORM; gamma is deliberately applied here.
    c=pow(max(c,0),vec3(1/2.2));
    c+=(hash(gl_FragCoord.xy+fract(p.screen.z)*13)-.5)/255;
    color=vec4(c,1);
}
