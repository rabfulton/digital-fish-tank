#version 450
layout(location=0) in vec2 uv;
layout(location=0) out vec4 color;
layout(push_constant) uniform Params {vec4 screen;vec4 camera;vec4 settings;vec4 biome;} p;
// Precision-safe 2D gradient noise with quintic C2 fade + rotated octaves (zero grid seams or blocking).
vec2 grad2(vec2 cell){
    vec3 q=fract(vec3(cell.xyx)*vec3(.1031,.1030,.0973));
    q+=dot(q,q.yzx+33.33);
    float a=fract((q.x+q.y)*q.z)*6.2831853;
    return vec2(cos(a),sin(a));
}
float gnoise(vec2 q){
    vec2 i=floor(q),f=fract(q);
    vec2 u=f*f*f*(f*(f*6.-15.)+10.);
    float a=dot(grad2(i+vec2(0,0)),f-vec2(0,0));
    float b=dot(grad2(i+vec2(1,0)),f-vec2(1,0));
    float c=dot(grad2(i+vec2(0,1)),f-vec2(0,1));
    float d=dot(grad2(i+vec2(1,1)),f-vec2(1,1));
    return .5+.5*mix(mix(a,b,u.x),mix(c,d,u.x),u.y);
}
const mat2 rotOct=mat2(.80,.60,-.60,.80);
float fbm(vec2 q){
    float v=0.,a=.54;
    for(int i=0;i<4;i++){
        v+=a*gnoise(q);
        q=rotOct*q*2.03+vec2(17.1,31.7);
        a*=.5;
    }
    return v;
}
void main(){
    float t=p.screen.z;
    int biomeId=int(p.biome.x+.5);
    vec2 world=p.camera.xy+(uv-.5)*p.camera.zw;
    vec2 q=world/vec2(p.settings.w,1125);
    float depth=clamp(q.y,0,1);
    float vignette=clamp(1-dot(uv-.5,uv-.5)*.85,.3,1);

    if(biomeId==1){
        // The Subglacial Vault: bottomless polar ocean fading from glistening sunlit turquoise
        // beneath the ice sheet down through royal cobalt into pitch midnight-blue abyss.
        vec3 deepFloor=vec3(.00005,.00025,.0016);
        vec3 lowerNavy=vec3(.0007,.0058,.0255);
        vec3 midCobalt=vec3(.0028,.0240,.0850);
        vec3 upperCyan=vec3(.0240,.1680,.2820);
        vec3 c=mix(upperCyan,midCobalt,smoothstep(0.,.38,depth));
        c=mix(c,lowerNavy,smoothstep(.34,.74,depth));
        c=mix(c,deepFloor,smoothstep(.68,1.,depth));

        float haze=fbm(q*vec2(4.5,3.6)+vec2(t*.010,-t*.006));
        float fineRipple=fbm(q*vec2(13.,9.)+vec2(-t*.038,t*.020));
        c+=vec3(.0011,.0095,.023)*haze*smoothstep(1.,.12,depth);

        // Volumetric sunlit shafts streaming specifically through the 3 polynya fissures in the ice ceiling.
        float poly[3]=float[3](p.biome.y,p.biome.z,p.biome.w);
        float beam=0.;
        float broadGlow=0.;
        for(int i=0;i<3;i++){
            float px=poly[i];
            float tilt=(i==1?.07:i==0?.14:-.10)+.02*sin(t*.09+float(i)*2.1);
            float ray=q.x-px-q.y*tilt;
            float spread=(i==1?.0026:.0014)+q.y*(i==1?.015:.010);
            float shaft=exp(-ray*ray/spread)*exp(-depth*2.25);
            float stria=.58+.42*sin(ray*68.+t*.42+float(i)*1.7)*(.6+.4*sin(ray*29.-t*.24));
            beam+=shaft*stria*(i==1?1.28:.96);
            broadGlow+=exp(-ray*ray/(spread*5.2))*exp(-depth*2.9);
        }
        c+=vec3(.055,.268,.368)*beam*(.76+.24*fineRipple);
        c+=vec3(.011,.068,.135)*broadGlow*(.8+.2*haze);

        // Glistening turquoise light bounce along the ice-water boundary.
        float iceBounce=exp(-depth*8.5);
        float glisten=pow(max(0.,sin(q.x*42.+sin(q.y*18.+t*.45))+sin(q.x*67.-t*.34))*.5,3.5);
        c+=vec3(.042,.228,.318)*iceBounce*(.40+.60*glisten)*(.25+.75*clamp(broadGlow*1.8,0.,1.));

        float caustic=pow(max(0.,sin(q.x*36.+sin(q.y*20.+t*.28))+sin(q.y*44.-q.x*15.-t*.32))*.5,6.5);
        c+=vec3(.003,.020,.038)*caustic*(.15+.85*beam)*smoothstep(1.,.22,depth);

        vec3 polarTint=mix(vec3(1.),clamp(p.settings.xyz,vec3(.78),vec3(1.22)),.14);
        float polarVig=clamp(1.-dot((uv-vec2(.5,.34))*vec2(1.05,1.18),(uv-vec2(.5,.34))*vec2(1.05,1.18))*.96,.12,1.);
        color=vec4(c*polarTint*polarVig,1);
        return;
    }

    if(biomeId==2){
        // The Sulphur Spires: faint cold abyssal twilight at the top fading monotonically
        // into near-pure pitch black by the bottom of the tank.
        vec3 topAbyss=vec3(.00058,.00145,.00305);
        vec3 midAbyss=vec3(.00010,.00026,.00062);
        vec3 botAbyss=vec3(.00001,.00002,.00004);
        vec3 c=mix(topAbyss,midAbyss,smoothstep(0.,.52,depth));
        c=mix(c,botAbyss,smoothstep(.42,.96,depth));
        float haze=depth<.88?fbm(q*vec2(3.6,3.0)+vec2(-t*.008,t*.006)):0.;
        c+=vec3(.00028,.00068,.00130)*haze*pow(1.-depth,2.2);
        // Gentle lateral vignette only (never darkens the top relative to the bottom).
        float sideVig=clamp(1.-pow((uv.x-.5)*1.35,2.)*.45,.55,1.);
        vec3 hadalTint=mix(vec3(1.),clamp(p.settings.xyz,vec3(.78),vec3(1.22)),.12);
        color=vec4(c*hadalTint*sideVig,1);
        return;
    }

    // Biome 0: The Luminous Deep (seamless rotated quintic FBM haze).
    vec3 c=mix(vec3(.0005,.002,.004),vec3(.0001,.0003,.001),depth);
    float haze=fbm(q*vec2(5,4)+vec2(t*.014,-t*.009));
    c+=vec3(.0003,.0008,.0015)*haze;
    float beam=0;
    for(int i=0;i<5;i++){
        float x=.12+float(i)*.23+.018*sin(t*.09+float(i)*2);
        float ray=q.x-x-q.y*(.12+.025*sin(t*.07+float(i)));
        beam+=exp(-ray*ray/(.0008+q.y*.003))*exp(-depth*2.7);
    }
    c+=vec3(.004,.012,.017)*beam*(.7+.3*haze);
    float caustic=pow(max(0.,sin(q.x*34+sin(q.y*19+t*.18))+sin(q.y*43-q.x*12-t*.22))*.5,7);
    c+=vec3(.001,.003,.004)*caustic*depth;
    color=vec4(c*p.settings.xyz*vignette,1);
}
