#version 450
layout(location=0) in vec2 uv;
layout(location=0) out vec4 color;
layout(set=0,binding=0) uniform sampler2D scene;
layout(set=0,binding=1) uniform sampler2D bloom;
layout(push_constant) uniform Params {vec4 screen;vec4 camera;vec4 settings;vec4 biome;} p;
float hash(vec2 v){
    vec3 q=fract(vec3(v.xyx)*vec3(.1031,.1030,.0973));
    q+=dot(q,q.yzx+33.33);
    return fract((q.x+q.y)*q.z);
}
void main(){
    vec3 c=texture(scene,uv).rgb+texture(bloom,uv).rgb*p.screen.w;
    c=vec3(1)-exp(-c*1.3);
    // Swapchain uses UNORM; gamma is deliberately applied here.
    c=pow(max(c,0),vec3(1/2.2));
    // Triangular-PDF dither eliminates 8-bit banding in pitch-dark hadal & polar gradients.
    float f=fract(p.screen.z*7.13)*17.3;
    float dither=(hash(gl_FragCoord.xy+f)+hash(gl_FragCoord.xy+f+vec2(41.7,23.1))-1.)/255.;
    c+=dither;
    color=vec4(c,1);
}
