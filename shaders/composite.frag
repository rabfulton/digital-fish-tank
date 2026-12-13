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
    vec3 c=texture(scene,uv).rgb;
    vec3 scatter=texture(bloom,uv).rgb;
    if(p.biome.x==6.){
        // Suspended silt drifts across the animals as well as the bones.
        vec2 q=p.camera.xy+(uv-.5)*p.camera.zw;
        float t=p.screen.z;
        float veil=sin(.005*q.x+.061*t+1.4*sin(.013*q.y-.048*t));
        float dust=sin(.011*q.x+.082*t+2.2*sin(.027*q.y+.008*q.x+.07*t));
        float y=(q.y-775.-45.*veil-17.*dust)/182.;
        float fog=exp(-y*y)*(.52+.22*veil+.16*dust);
        if(p.screen.w>0.)
            c=mix(c,scatter,.22+.26*fog);
        c=mix(c,vec3(.0032,.0078,.0102),.040+.27*fog);
    }
    c+=scatter*p.screen.w;
    if(p.biome.x==6.) c*=.83;
    c=vec3(1)-exp(-c*1.3);
    // Swapchain uses UNORM; gamma is deliberately applied here.
    c=pow(max(c,0),vec3(1/2.2));
    // Triangular-PDF dither eliminates 8-bit banding in pitch-dark hadal & polar gradients.
    // Stable grain keeps the quiet expanses of abyssal water from sparkling.
    float f=p.biome.x==6.?0.:fract(p.screen.z*7.13)*17.3;
    float dither=(hash(gl_FragCoord.xy+f)+hash(gl_FragCoord.xy+f+vec2(41.7,23.1))-1.)/255.;
    c+=dither;
    color=vec4(c,1);
}
