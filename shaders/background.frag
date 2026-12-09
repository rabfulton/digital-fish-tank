#version 450
layout(location=0) in vec2 uv;
layout(location=0) out vec4 color;
layout(push_constant) uniform Params {vec4 screen;vec4 camera;vec4 settings;} p;
float hash(vec2 q){return fract(sin(dot(q,vec2(127.1,311.7)))*43758.5453);}
float noise(vec2 q){vec2 i=floor(q),f=fract(q);f=f*f*(3-2*f);return mix(mix(hash(i),hash(i+vec2(1,0)),f.x),mix(hash(i+vec2(0,1)),hash(i+1),f.x),f.y);}
float fbm(vec2 q){return .55*noise(q)+.27*noise(q*2.03)+.13*noise(q*4.09);}
void main(){
    float t=p.screen.z;
    vec2 world=p.camera.xy+(uv-.5)*p.camera.zw;
    vec2 q=world/vec2(p.settings.w,1125);
    float depth=clamp(q.y,0,1);
    vec3 c=mix(vec3(.0005,.002,.004),vec3(.0001,.0003,.001),depth);
    float haze=fbm(q*vec2(5,4)+vec2(t*.014,-t*.009));
    c+=vec3(.0003,.0008,.0015)*haze;
    // Broad shafts refracted by a slowly changing surface far above the scene.
    float beam=0;
    for(int i=0;i<5;i++){
        float x=.12+float(i)*.23+.018*sin(t*.09+float(i)*2);
        float ray=q.x-x-q.y*(.12+.025*sin(t*.07+float(i)));
        beam+=exp(-ray*ray/(.0008+q.y*.003))*exp(-depth*2.7);
    }
    c+=vec3(.004,.012,.017)*beam*(.7+.3*haze);
    float caustic=pow(max(0.,sin(q.x*34+sin(q.y*19+t*.18))+sin(q.y*43-q.x*12-t*.22))*.5,7);
    c+=vec3(.001,.003,.004)*caustic*depth;
    float vignette=clamp(1-dot(uv-.5,uv-.5)*.85,.3,1);
    color=vec4(c*p.settings.xyz*vignette,1);
}
