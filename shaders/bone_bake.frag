#version 450
layout(location=0) in vec3 world;
layout(location=1) in vec3 n;
layout(location=2) in vec2 material;
layout(location=0) out vec4 geo;
layout(location=1) out vec4 norm;
layout(location=2) out vec4 mat;
layout(push_constant) uniform BonePush { vec4 camera, eye, x, y, z; } p;
vec2 octEncode(vec3 v){
    v/=dot(abs(v),vec3(1));
    return v.z<0. ? (1.-abs(v.yx))*mix(vec2(-1),vec2(1),greaterThanEqual(v.xy,vec2(0))) : v.xy;
}
// Object-space pores and hairline fissures are static. Bake the fine
// relief once at the current zoom, leaving only lighting to the live pass.
float hash(vec2 q){
    vec3 h=fract(q.xyx*vec3(.1031,.103,.0973));
    h+=dot(h,h.yzx+33.33);
    return fract((h.x+h.y)*h.z);
}
float noise(vec2 q){
    vec2 i=floor(q),f=fract(q);
    f=f*f*(3.-2.*f);
    return mix(mix(hash(i),hash(i+vec2(1,0)),f.x),mix(hash(i+vec2(0,1)),hash(i+1.),f.x),f.y);
}
float grain(vec3 q,vec3 w){
    return dot(vec3(noise(q.yz),noise(q.zx),noise(q.xy)),w);
}
void main(){
    float detail=smoothstep(.65,2.2,1./max(.1,length(dFdx(world))));
    bool rear=p.eye.w<0.;
    // Intersect each fragment with the silt in 3D, before the depth test.
    float bed=abs(p.eye.w)+10.*(noise(world.xz*.014)-.5)+3.*(noise(world.xz*.13)-.5);
    if((world.z<0.)!=rear || world.y>bed) discard;
    vec3 N=normalize(n);
    float ao=material.x, stain=material.y;
    vec3 w=N*N;
    w*=w;
    w/=dot(w,vec3(1));
    float pits=grain(world*1.25,w);
    float veins=grain(world*.089,w)+.08*pits;
    float fissure=1.-smoothstep(.004,.026,abs(veins-.47));
    ao*=1.-(.17+.30*detail)*(smoothstep(.60,.92,pits)+.72*fissure);
    stain=clamp(stain+.31*(grain(world*.046,w)-.5)+.12*(pits-.5),0.,1.);
    N=normalize(N+vec3(pits-.5,veins-.55,.1-fissure)*(.07+.19*detail));
    norm=vec4(N,ao);
    mat=vec4(mix(vec3(.13,.145,.155),vec3(.56,.53,.43),stain),stain);
    geo=vec4(world,1.);
    if(rear){
        // Binary16 represents all 10-bit integers exactly. Keep the rear
        // normal and both material terms without a fifth full-screen image.
        geo=vec4(world.z-1.,octEncode(N),dot(round(vec2(ao,stain)*31.),vec2(32,1)));
    }
}
