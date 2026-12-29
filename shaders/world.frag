#version 450
#extension GL_GOOGLE_include_directive : require
layout(location=0) in vec2 uv;
layout(location=1) in vec4 tint;
layout(location=2) in vec3 plume;
layout(location=0) out vec4 color;
layout(set=0,binding=0) uniform sampler2D plumeField;
layout(set=0,binding=2) uniform sampler2D noiseField;
layout(set=0,binding=3) uniform sampler2D rockGeo;
layout(set=0,binding=4) uniform sampler2D rockNorm;
layout(set=0,binding=5) uniform sampler2D rockMat;
layout(set=0,binding=6) uniform sampler2D rockBg;
layout(set=0,binding=7) uniform sampler3D sedimentField;
layout(set=0,binding=1) uniform BioLights {
    vec4 meta;       // x = light count, y = geometry quality, z = low smoke/lighting, w = rock G-buffer cached
    vec4 posRad[16]; // x,y = world pos, z = radius, w = intensity
    vec4 colInt[16]; // rgb = bioluminescent colour, w = 3D light Z depth
} bio;
layout(push_constant) uniform Params {vec4 screen;vec4 camera;vec4 settings;vec4 biome;} p;
layout(constant_id=0) const int BIOME_SPEC=-1;
layout(constant_id=1) const bool HAS_ROCK_BAKE=false;
#include "mangrove.glsl"
float hash(vec2 q){q=fract(q*vec2(.1031,.11369));q+=dot(q,q.yx+19.19);return fract(q.x*q.y);}
#include "gradients.glsl"
float noise(vec2 q){return gradientNoise(q,true);}
const mat2 rotOct=mat2(.80,.60,-.60,.80);
float fbm(vec2 q){
    float v=0.,a=.54;
    for(int i=0;i<4;i++){
        v+=a*noise(q);
        q=rotOct*q*2.03+vec2(17.1,9.3);
        a*=.5;
    }
    return v;
}
float fbm2(vec2 q){
    // Keep the ice fracture coordinates on their original arithmetic path.
    bool cached=BIOME_SPEC!=1;
    float v=.64*gradientNoise(q,cached);
    q=rotOct*q*2.03+vec2(17.1,9.3);
    return v+.36*gradientNoise(q,cached);
}
float fbm3(vec2 q){
    float v=0.,a=.56;
    for(int i=0;i<3;i++){
        v+=a*noise(q);
        q=rotOct*q*2.03+vec2(17.1,9.3);
        a*=.48;
    }
    return v;
}
float vnoise2(vec2 q){
    vec2 i=floor(q),f=fract(q);
    vec2 u=f*f*(3.-2.*f);
    return mix(mix(hash(i),hash(i+vec2(1,0)),u.x),
               mix(hash(i+vec2(0,1)),hash(i+vec2(1,1)),u.x),u.y);
}
float fastSmokeNoise(vec2 q){
    return texture(noiseField,q*(1./16.)).r;
}
float fastValNoise(vec2 q){
    return clamp(fastSmokeNoise(q)*1.45-.225,0.,1.);
}
float fastFbm2(vec2 q){
    float n0=fastSmokeNoise(q);
    float n1=fastSmokeNoise(rotOct*q*2.03+vec2(17.1,9.3));
    return .64*n0+.36*n1;
}
float ridged2(vec2 q){
    float n0=1.-abs(vnoise2(q)*2.-1.);
    vec2 q1=rotOct*q*2.12+vec2(13.7,-7.3);
    float n1=1.-abs(vnoise2(q1)*2.-1.);
    return n0*n0*.65+n1*n1*.35;
}
vec3 stoneCells(vec2 q){
    vec2 cell=floor(q),f=fract(q);float first=64.,second=64.,identity=0.;
    for(int y=-1;y<=1;y++)for(int x=-1;x<=1;x++){
        vec2 offset=vec2(x,y),id=cell+offset;
        vec2 centre=.12+.76*vec2(hash(id),hash(id+vec2(71,39)));
        vec2 diff=offset+centre-f;
        float d2=dot(diff,diff);
        if(d2<first){second=first;first=d2;identity=hash(id+83);}
        else second=min(second,d2);
    }
    return vec3(sqrt(first),sqrt(second),identity);
}
float relief(vec2 q){
    vec2 warp=vec2(noise(q*.013),noise(q*.017+43))*13;
    float broad=noise((q+warp)*.045);
    float layers=sin(q.y*.13+q.x*.021+noise(q*.02)*4);
    return broad*.8+noise(q*.19)*.18+layers*.08;
}
vec3 substrate(vec2 world,float depth){
    int biomeId=BIOME_SPEC>=0?BIOME_SPEC:int(p.biome.x+.5);
    float broad=noise(world*.018),fine=noise(world*.72);
    float height=relief(world);
    float texel=max(length(fwidth(world)),.05);
    vec3 normal=normalize(vec3(-dFdx(height)*9/texel,-dFdy(height)*9/texel,1));
    vec3 light=normalize(vec3(-.4,-.65,.8));
    float diffuse=.28+.72*max(dot(normal,light),0);
    float glint=pow(max(dot(normal,normalize(light+vec3(0,0,1))),0),28)*(.025+.05*fine);
    float grain=.58+.62*fine;
    vec2 faultWorld=world+vec2(noise(world*.027+21),noise(world*.019-17))*3;
    vec3 cells=stoneCells(faultWorld*vec2(.036,.058));
    float crack=1-smoothstep(.012,.052,cells.y-cells.x);
    float bedding=abs(sin(world.y*.11+world.x*.012+noise(world*.014)*5));
    float seam=(1-smoothstep(.025,.10,bedding))*(.4+.6*broad);
    float exposure=exp(-depth*.026);
    if(biomeId==2){
        // Dark, craggy volcanic basalt ocean floor with fractured fissures & faint mineral dust.
        vec3 cragCells=stoneCells(world*vec2(.028,.042)+vec2(fbm(world*.02)*2.4));
        float deepCrack=1.-smoothstep(.012,.062,cragCells.y-cragCells.x);
        float cragH=fbm(world*.034)*.75+cragCells.z*.25-deepCrack*.25;
        vec3 cNorm=normalize(vec3(-dFdx(cragH)*13./texel,-dFdy(cragH)*13./texel,1.));
        float cDiff=.16+.84*max(dot(cNorm,normalize(vec3(-.35,-.72,.68))),0.);
        vec3 basalt=tint.rgb*(.42+.58*cragCells.z)*(.35+cDiff)*(.22+.78*exposure);
        basalt*=1.-.68*deepCrack;
        // Subtle cool slate rim along rugged upper basalt ledges, fading rapidly to obsidian shadow.
        basalt+=vec3(.006,.011,.017)*exp(-depth*.20)*(1.-deepCrack)*cDiff;
        float rust=smoothstep(.64,.90,fbm(world*.024+vec2(3.1,-5.4)))*exp(-depth*.08);
        basalt+=vec3(.011,.0055,.0015)*rust;
        return basalt*(.05+.52*exp(-depth*.045));
    }
    vec3 stone=tint.rgb*(.5+.5*broad+.35*cells.z)*grain*(.4+diffuse)*(.3+.7*exposure);
    stone*=1-.55*crack;
    vec3 mineral=mix(vec3(.011,.014,.012),tint.rgb*1.9,.5);
    stone+=mineral*seam*.14*(1-crack)*(.3+.7*exposure);
    float grit=smoothstep(.84,.99,fine)*exp(-depth*.12);
    stone+=vec3(.007,.008,.006)*grit;
    stone+=tint.rgb*glint*(.25+.75*exposure);
    stone+=tint.rgb*.30*exp(-depth*.22)*(1-crack);
    return stone*(.08+.57*exp(-depth*.035));
}
// In the Vault, binding 4 holds this pixel's water colour and shaft intensity.
vec4 vaultLight(){
    return texelFetch(rockNorm,ivec2(gl_FragCoord.xy),0);
}
vec3 iceSheet(vec2 q, float z, float light){
    vec4 water=vaultLight();
    vec3 pos=vec3((q-vec2(.5*p.settings.w,562.5))*(1.-z/1580.),z);
    // Fractures run across the underside and up the sides of the ridges.
    // Mapping them in tank coordinates avoids a screen-aligned print.
    vec2 rock=pos.xz+pos.y*vec2(.32,-.78);
    float detail=1.-smoothstep(6.,26.,length(fwidth(rock)));
    vec3 col=tint.rgb;
    if(detail>.001){
        bool fast=bio.meta.y<1.5;
        vec2 warp=fast?(vec2(fastFbm2(rock*.013),fastFbm2(rock*.019+vec2(4.,11.)))-.5)
                      :(vec2(fbm2(rock*.013),fbm2(rock*.019+vec2(4.,11.)))-.5);
        vec2 face=rock+warp*33.;
        float frost;
        if(fast){
            vec2 fq=face*vec2(.043,.026);
            float n0=1.-abs(fastSmokeNoise(fq)*2.-1.);
            float n1=1.-abs(fastSmokeNoise(rotOct*fq*2.12+vec2(13.7,-7.3))*2.-1.);
            frost=n0*n0*.65+n1*n1*.35;
        }else{
            frost=ridged2(face*vec2(.043,.026));
        }
        float crust=fast?fastFbm2(face*.057):fbm2(face*.057);
        float cellId=.5, crack=0.;
        if(!fast || detail>.04){
            vec3 cells=stoneCells(face*vec2(.014,.012));
            cellId=cells.z;
            crack=1.-smoothstep(.002,.039,cells.y-cells.x);
        }
        col=tint.rgb*(1.+detail*(.66*(frost-.33)+.69*(crust-.5)+.20*(cellId-.5)));
        col+=vec3(.052,.25,.34)*crack*detail*(.1+.48*light)*(.45+frost);
        float g0=max(0.,1.-abs(sin(face.x*.063+face.y*.042+warp.y*5.+p.screen.z*.27)));
        float g2=g0*g0;
        float glint=g2*g2*g2;
        col+=vec3(.09,.49,.65)*glint*detail*(.04+.48*light)*(.25+water.a);
    }
    float path=max(0.,520.-z);
    vec3 transmission=exp(-vec3(.0019,.00115,.00086)*path);
    transmission*=smoothstep(-1035.,-490.,z);
    return mix(water.rgb,col,transmission);
}
float hash3(vec3 q){
    q=fract(q*vec3(.1031,.1030,.0973));
    q+=dot(q,q.yxz+33.33);
    return fract((q.x+q.y)*q.z);
}
float noise3(vec3 x){
    vec3 i=floor(x),f=fract(x);
    vec3 u=f*f*f*(f*(f*6.-15.)+10.);
    return mix(
        mix(mix(hash3(i+vec3(0,0,0)),hash3(i+vec3(1,0,0)),u.x),
            mix(hash3(i+vec3(0,1,0)),hash3(i+vec3(1,1,0)),u.x),u.y),
        mix(mix(hash3(i+vec3(0,0,1)),hash3(i+vec3(1,0,1)),u.x),
            mix(hash3(i+vec3(0,1,1)),hash3(i+vec3(1,1,1)),u.x),u.y),
        u.z);
}
const mat3 rot3=mat3(
     .80, .60, .00,
    -.48, .64, .60,
     .36,-.48, .80
);
float ridged3_2(vec3 q){
    float n0=1.-abs(noise3(q)*2.-1.);
    q=rot3*q*2.08+vec3(13.7,-7.3,19.1);
    float n1=1.-abs(noise3(q)*2.-1.);
    return n0*n0*.66+n1*n1*.34;
}
float smin(float a,float b,float k){
    float h=clamp(.5+.5*(b-a)/k,0.,1.);
    return mix(b,a,h)-k*h*(1.-h);
}
float sdSpire(vec3 q,vec3 baseXZ,float h,float rBot,float rTop,vec2 lean){
    float fy=clamp(q.y/max(h,1.),0.,1.);
    vec2 centre=baseXZ.xz+lean*fy;
    // Stepped pagoda-like hydrothermal mineral flanges along the chimney shaft.
    float flange=sin(fy*21.+baseXZ.x*.041)*4.2*(1.-.45*fy);
    float r=mix(rBot,rTop,mix(fy,sqrt(fy),.68))+flange;
    float dr=length(q.xz-centre)-r;
    float dy=max(-q.y,q.y-h);
    return length(max(vec2(dr,dy),0.))+min(max(dr,dy),0.);
}
float sdMassifMacro(vec3 q,float H,float seed){
    // Cheap empty-space bounding volume early-out before evaluating noise or spire primitives.
    float boundD=max(max(max(-325.-q.x,q.x-840.),q.y-H*1.12),max(-76.-q.z,q.z-175.));
    if(boundD>42.)return boundD;

    // 1. Underlying 2D-heightfield volcanic mountain ridge rising organically from the lower-right abyss
    //    (6x cheaper than 3D noise since mountain elevation depends only on (x, z)).
    float rx=smoothstep(-280.,340.,q.x);
    float ridgeZ=abs(q.z-28.-sin(q.x*.009+seed)*22.);
    float zEnvelope=exp(-pow(max(ridgeZ-26.,0.)/125.,2.));
    float mtnNoise=ridged2(vec2(q.x*.0052+seed*.7,q.z*.0060-seed*.4));
    float leftFoot=smoothstep(-320.,-245.,q.x);
    float rightFoot=smoothstep(820.,430.,q.x);
    float rightRise=smoothstep(140.,340.,q.x)*smoothstep(660.,380.,q.x);
    float mtnH=H*(.14+.56*mix(rx,sqrt(rx),.36))*(.56+.62*mtnNoise)*zEnvelope;
    // Slight shoulder crest around q.x=340 that descends organically into open water on ultrawide.
    mtnH+=H*.22*rightRise*(.65+.40*mtnNoise)*zEnvelope;
    mtnH=min(mtnH,H*.88)*leftFoot*rightFoot;
    float d=(q.y-mtnH)*.62;
    float zWall=max(-46.-q.z,q.z-165.);
    d=max(d,zWall);

    // 2. Four primary 3D volcanic hydrothermal spires aligned directly to the 4 smoking vent orifices:
    //    0: Central cathedral summit (-14, H, z=0)
    //    1: Left terraced shoulder (-135, H*0.76, z=+16)
    //    2: Right ridge pinnacle (+108, H*0.86, z=+10)
    //    3: Lower-left fumarole crag (-205, H*0.48, z=-14)
    d=smin(d,sdSpire(q,vec3(-14.,0.,0.),H,98.,25.,vec2(0.,0.)),34.);
    d=smin(d,sdSpire(q,vec3(-135.,0.,16.),H*.76,84.,21.,vec2(-3.,-4.)),30.);
    d=smin(d,sdSpire(q,vec3(108.,0.,10.),H*.86,92.,24.,vec2(4.,-3.)),32.);
    d=smin(d,sdSpire(q,vec3(-205.,0.,-14.),H*.48,66.,17.,vec2(-4.,0.)),26.);

    // 3. Asymmetric jagged secondary volcanic peaks & lean basalt buttresses.
    d=smin(d,sdSpire(q,vec3(215.,0.,-12.),H*.78,86.,18.,vec2(14.,-8.)),36.);
    d=smin(d,sdSpire(q,vec3(315.,0.,24.),H*.94,108.,22.,vec2(-10.,-6.)),40.);
    d=smin(d,sdSpire(q,vec3(-72.,0.,-24.),H*.46,44.,11.,vec2(-12.,8.)),22.);
    d=smin(d,sdSpire(q,vec3(48.,0.,-22.),H*.52,48.,12.,vec2(10.,8.)),24.);

    // 4. Recessed rear 3D cathedral crags looming deeper in the abyss behind the main towers.
    d=smin(d,sdSpire(q,vec3(32.,0.,82.),H*1.02,118.,26.,vec2(8.,0.)),44.);
    d=smin(d,sdSpire(q,vec3(-88.,0.,88.),H*.86,102.,22.,vec2(-8.,0.)),42.);

    // 5. Descending right-flank crags receding into the abyss on ultrawide displays.
    d=smin(d,sdSpire(q,vec3(435.,0.,46.),H*.74,96.,19.,vec2(12.,4.)),38.);
    d=smin(d,sdSpire(q,vec3(555.,0.,84.),H*.56,86.,17.,vec2(16.,0.)),34.);
    d=smin(d,sdSpire(q,vec3(675.,0.,112.),H*.36,74.,15.,vec2(10.,-4.)),30.);
    return d;
}
float sdMassif(vec3 q,float H,float seed){
    float d=sdMassifMacro(q,H,seed);
    if(d>44.)return d-32.;
    vec3 sp=q+vec3(seed*7.13,0.,seed*3.91);
    // Single-tap 3D geological shear warp + 2-octave vertical basalt ribs + terraced mineral shelf.
    float w=(noise3(sp*.009)-.5)*26.;
    vec3 qp=sp+vec3(w,-w*.5,w*.8);
    float macroRidge=ridged3_2(qp*vec3(.0145,.0095,.0145));
    float shelfN=1.-abs(noise3(qp*vec3(.024,.048,.024))*2.-1.);
    float disp=(macroRidge-.48)*34.+(shelfN*shelfN-.45)*12.;
    float tipMask=smoothstep(H+18.,H-34.,q.y);
    d-=disp*(.45+.55*tipMask);

    // Subtle hollowed volcanic vent craters at the 4 active summit orifices.
    vec3 v0=vec3(-14.,H,0.),v1=vec3(-135.,H*.76,16.),v2=vec3(108.,H*.86,10.),v3=vec3(-205.,H*.48,-14.);
    float crater=min(min(length((q-v0)*vec3(1.,.7,1.))-16.,length((q-v1)*vec3(1.,.7,1.))-13.),
                     min(length((q-v2)*vec3(1.,.7,1.))-14.,length((q-v3)*vec3(1.,.7,1.))-11.));
    d=max(d,-crater);
    return d;
}
vec3 massifNormal(vec3 q,vec3 V,float H,float seed){
    // 4-tap tetrahedron gradient on the 3D fractal SDF.
    const vec2 e=vec2(2.0,-2.0);
    vec3 n=normalize(
        e.xyy*sdMassif(q+e.xyy,H,seed)+
        e.yyx*sdMassif(q+e.yyx,H,seed)+
        e.yxy*sdMassif(q+e.yxy,H,seed)+
        e.xxx*sdMassif(q+e.xxx,H,seed));
    // Attenuate fine fractures with Z-depth and grazing angle so distant spires and
    // silhouettes stay clean volcanic monoliths instead of crumpled foil.
    float zFade=exp(-max(q.z+45.,0.)*.011);
    float grazeFade=smoothstep(.08,.55,max(dot(n,V),0.));
    float microWeight=.23*zFade*grazeFade;
    if(microWeight<.01)return n;
    // Anisotropic volcanic basalt cleavage (vertical columnar fractures over isotropic lumps).
    vec3 fp=(q+vec3(seed*7.13,0.,seed*3.91))*vec3(.086,.052,.086);
    const float fe=.35;
    float n0=1.-abs(noise3(fp)*2.-1.);
    float c0=n0*n0;
    float nx=1.-abs(noise3(fp+vec3(fe,0,0))*2.-1.);
    float ny=1.-abs(noise3(fp+vec3(0,fe,0))*2.-1.);
    float nz=1.-abs(noise3(fp+vec3(0,0,fe))*2.-1.);
    vec3 micro=vec3(nx*nx-c0,ny*ny-c0,nz*nz-c0)/fe;
    micro-=n*dot(micro,n);
    return normalize(n-micro*microWeight);
}
float massifAO(vec3 q,vec3 n,float H,float seed,int steps){
    // Macro-SDF ambient occlusion (~10x faster than marching fine 3D noise with matching crevice depth).
    float occ=0.,sca=1.;
    for(int i=1;i<=steps;i++){
        float dist=10.+float(i)*15.;
        float d=sdMassifMacro(q+n*dist,H,seed);
        occ+=max(0.,dist-d)*sca;
        sca*=.55;
    }
    return clamp(1.-occ*.022,.08,1.);
}
float massifShadow(vec3 ro,vec3 rd,float maxDist,float H,float seed,int steps){
    // Macro-SDF 3D soft shadows: casts accurate directional shadows from all spires, ridges & crags at ~10x speed.
    float res=1.;
    float t=10.;
    float endT=min(maxDist-8.,280.);
    for(int i=0;i<steps;i++){
        if(t>=endT)break;
        float h=sdMassifMacro(ro+rd*t,H,seed);
        if(h<1.5)return .04;
        res=min(res,3.2*h/t);
        t+=clamp(h*.82,9.,52.);
    }
    return clamp(res,.04,1.);
}
// Exact match to background.frag's biome 2 abyssal water & drifting mineral veil,
// so receding spires and silhouettes scatter into the same water column instead of cutting out.
float abyssalHash(vec2 v){
    vec3 h=fract(v.xyx*vec3(.1031,.1030,.0973));
    h+=dot(h,h.yzx+33.33);
    return fract((h.x+h.y)*h.z);
}
float abyssalNoise(vec2 v){
    vec2 i=floor(v),f=fract(v);
    f=f*f*(3.-2.*f);
    return mix(mix(abyssalHash(i),abyssalHash(i+vec2(1,0)),f.x),
               mix(abyssalHash(i+vec2(0,1)),abyssalHash(i+1.),f.x),f.y);
}
vec3 abyssalWater(vec2 world){
    float t=p.screen.z;
    vec2 q=world/vec2(max(1.,p.settings.w),1125.);
    float depth=clamp(q.y,0.,1.);
    vec3 topAbyss=vec3(.00086,.00206,.00370);
    vec3 midAbyss=vec3(.00020,.00049,.00085);
    vec3 botAbyss=vec3(.000012,.00003,.00006);
    vec3 c=mix(topAbyss,midAbyss,smoothstep(0.,.52,depth));
    c=mix(c,botAbyss,smoothstep(.42,.96,depth));
    float haze=abyssalNoise(q*vec2(6.,4.)+vec2(t*.013,t*.008));
    float veil=exp(-15.*(depth-.44)*(depth-.44))*(.38+.82*haze);
    c+=vec3(.00058,.00114,.00168)*veil;
    vec2 screenUv=(world-p.camera.xy)/p.camera.zw+.5;
    float sideVig=clamp(1.-pow((screenUv.x-.5)*1.35,2.)*.45,.55,1.);
    vec3 hadalTint=mix(vec3(1.),clamp(p.settings.xyz,vec3(.78),vec3(1.22)),.12);
    return c*hadalTint*sideVig;
}
// Keep the terraces dark and barely glimpsed between passing lights; underwater
// inscatter carries the cool mineral veil across receding rock faces.
vec3 basaltAmbient(vec3 N,vec3 albedo,float ao,float height,float fresnel){
    float sky=max(dot(N,normalize(vec3(-.25,.88,-.40))),0.);
    vec3 diffuse=albedo*vec3(.036,.056,.070)*(.16+.84*sky);
    vec3 rim=vec3(.00050,.00115,.00175)*fresnel;
    return (diffuse+rim)*ao*(.22+.78*height);
}
float ventHash1(float n){
    n=fract(n*.1031);
    n*=n+33.33;
    n*=n+n;
    return fract(n);
}
float ventNoise1(float x){
    float i=floor(x),f=fract(x);
    float u=f*f*(3.-2.*f);
    return mix(ventHash1(i),ventHash1(i+1.),u);
}
// Continuous, slow, asynchronous intensity cycling per vent: always smoldering
// warmly inside the craters, swelling smoothly between dim ember and deeper surge.
float ventPulse(float t,float seed,int idx){
    float fi=float(idx);
    float phase=seed*.17+fi*2.17;
    float breath=.5+.5*sin(t*(.24+fi*.053)+phase+1.2*sin(t*(.091+fi*.017)+fi*4.3));
    float swell=ventNoise1(t*(.14+fi*.021)+phase*3.1);
    float flicker=ventNoise1(t*(.65+fi*.12)+phase*5.7);
    float level=mix(.38,1.,smoothstep(.10,.92,breath*.68+swell*.32));
    return level*(.88+.12*flicker);
}
float fastSmokeNoise(vec2 q);
vec4 smokePlume(vec2 world,float layerFactor);
vec4 evalSpireMist(vec2 q,float mistZ,float depthBias);
vec4 shadeMassifSurface(vec2 world,vec3 hitQ,vec3 N,float ao,vec3 rockAlbedo,float crevice){
    float cx=p.biome.y;
    float H=max(p.biome.z,200.);
    float seed=p.biome.w;
    int qual=int(bio.meta.y+.5);

    vec3 eyeQ=vec3(p.camera.x-cx,1125.-p.camera.y,-1550.);
    vec3 V=normalize(eyeQ-hitQ);
    float topFade=pow(clamp(hitQ.y/max(H,1.),0.,1.),1.4);
    float fresnel=pow(1.-max(dot(N,V),0.),3.4);

    vec3 rockLit=basaltAmbient(N,rockAlbedo,ao,topFade,fresnel);

    // True 3D directional bioluminescent lighting with 3D raymarched self-shadowing.
    vec3 bioAccum=vec3(0.);
    int nLights=int(bio.meta.x+.5);
    for(int i=0;i<nLights&&i<16;i++){
        vec4 L=bio.posRad[i];
        vec3 Lcol=bio.colInt[i].rgb;
        vec3 Lq=vec3(L.x-cx,1125.-L.y,bio.colInt[i].w);
        vec3 Lvec=Lq-hitQ;
        float dist=length(Lvec);
        if(dist>=L.z)continue;
        float uAtt=1.-dist/L.z;
        float att=(qual<2?(uAtt*uAtt*sqrt(uAtt)):pow(uAtt,2.45))*L.w;
        vec3 Ldir=Lvec/max(dist,1.);
        float ndl=max(dot(N,Ldir),0.);
        // Grazing backlight rim when a creature swims behind a 3D spire silhouette.
        float rimBase=clamp(dot(-V,Ldir)*.5+.5,0.,1.);
        float backRim=fresnel*(qual<2?(rimBase*rimBase*sqrt(rimBase)):pow(rimBase,2.4))*smoothstep(-.15,.45,dot(N,Ldir)+.22);
        if(ndl<=.005&&backRim<=.02)continue;
        float shThresh=qual>=2?.018:.045;
        float sh=(bio.meta.z<.5&&att*ndl>shThresh&&qual>=1)?massifShadow(hitQ+N*5.0,Ldir,dist,H,seed,qual>=2?7:3):1.;
        vec3 Hvec=normalize(Ldir+V);
        float nh=max(dot(N,Hvec),0.);
        float nh2=nh*nh, nh4=nh2*nh2, nh8=nh4*nh4;
        float spec=(nh8*nh8*nh8)*sh*(.35+.65*crevice);
        float dirDiff=(qual<2?(ndl*(.85+.15*ndl)):pow(ndl,1.25))*sh*ao*ao;
        bioAccum+=Lcol*att*(
            rockAlbedo*dirDiff*.82+
            vec3(.28,.36,.44)*spec*ao*.14+
            Lcol*backRim*(.35+.65*sh)*ao*.048
        );
    }
    rockLit+=bioAccum/(vec3(1.)+bioAccum*15.);

    // Subtle, slow-breathing subterranean glow deep inside the 4 hydrothermal craters.
    vec3 ventPos[4]=vec3[4](
        vec3(-14.,H,0.),
        vec3(-135.,H*.76,16.),
        vec3(108.,H*.86,10.),
        vec3(-205.,H*.48,-14.)
    );
    float ventRad[4]=float[4](16.,13.,14.,11.);
    vec3 ventAccum=vec3(0.);
    float tNow=p.screen.z;
    for(int k=0;k<4;k++){
        vec3 vp=ventPos[k];
        float vr=ventRad[k];
        vec3 toV=(vp+vec3(0.,8.,0.))-hitQ;
        float dist=length(toV);
        float reach=vr*9.5;
        if(dist>=reach)continue;
        float pulse=ventPulse(tNow,seed,k);
        // Deep throat smolder tucked inside the carved summit cavity.
        vec3 dThroat=(hitQ-(vp-vec3(0.,4.,0.)))*vec3(1.,.78,1.);
        float throat=exp(-dot(dThroat,dThroat)/(vr*vr*1.25));
        float inward=smoothstep(-.25,.55,dot(N,normalize(vp+vec3(0.,14.,0.)-hitQ)));
        ventAccum+=vec3(.032,.0118,.0021)*throat*inward*pulse;
        // Grazing ember-ochre bounce onto crater rims & leaning spire faces (with 3D shadows).
        float uVent=1.-dist/reach;
        float att=(qual<2?(uVent*uVent*sqrt(uVent)):pow(uVent,2.6))*pulse;
        vec3 Ldir=toV/max(dist,1.);
        float ndl=max(dot(N,Ldir),0.);
        if(ndl>.008){
            float sh=(bio.meta.z<.5&&att*ndl>(qual>=2?.025:.05)&&qual>=1)?massifShadow(hitQ+N*4.5,Ldir,dist,H,seed,qual>=2?6:3):1.;
            vec3 Hvec=normalize(Ldir+V);
            float nh=max(dot(N,Hvec),0.);
            float nh2=nh*nh, nh4=nh2*nh2, nh16=nh4*nh4*nh4*nh4;
            float spec=(nh16*nh4)*sh*(.35+.65*crevice);
            vec3 vCol=vec3(.58,.27,.055);
            ventAccum+=vCol*att*(rockAlbedo*(qual<2?(ndl*(.88+.12*ndl)):pow(ndl,1.2))*sh*ao*1.85+vec3(.24,.12,.03)*spec*ao*.12);
        }
    }
    rockLit+=ventAccum/(vec3(1.)+ventAccum*18.);
    rockLit*=smoothstep(1135.,1025.,world.y);

    // Beer-Lambert underwater scattering: direct rock light attenuates with Z depth
    // while intervening water scatters the ambient abyssal colour & drifting veil in front of it.
    float waterPath=max(hitQ.z+68.,0.);
    float transmit=exp(-waterPath*.0092);
    vec3 waterCol=abyssalWater(world);
    vec3 col=mix(waterCol,rockLit,transmit)*tint.rgb;

    // 3D depth-sorted smoke weaving: the vent plumes rise around z = -14..+16, so smoke
    // tucks behind foreground spurs, curls out of crater rims, and passes in front of rear spires.
    float smokeFrac=smoothstep(-20.,38.,hitQ.z);
    if(smokeFrac>.004){
        vec4 sm=smokePlume(world,1.);
        if(sm.a>.004)
            col=mix(sm.rgb,col,pow(1.-sm.a,smokeFrac));
    }
    // Seamless lower-level abyssal mist curling around the foot of the volcanic massif,
    // using the exact same drifting mist field as the open trench so the massif emerges
    // organically from the haze with zero silhouette cutout along the bottom edge.
    if(world.y>860.){
        vec4 skirt=evalSpireMist(world,min(hitQ.z,40.),0.);
        if(skirt.a>.004){
            // Near foreground rock pokes further down into the mist; deeper massif terraces
            // and the lowest left foot dissolve fully into the rolling mist bank.
            float zWrap=mix(.52,.96,smoothstep(-30.,75.,hitQ.z));
            float lowWrap=smoothstep(930.,1075.,world.y);
            float footFade=smoothstep(cx-240.,cx-325.,world.x)*smoothstep(900.,995.,world.y);
            float w=clamp(max(lowWrap*zWrap,footFade),0.,1.);
            col=mix(col,skirt.rgb,skirt.a*w);
        }
    }
    return vec4(col,1.);
}
vec4 shadeMassifFromGBuffer(vec2 world){
    ivec2 px=ivec2(gl_FragCoord.xy);
    vec4 geo=texelFetch(rockGeo,px,0);
    if(geo.a<.5)return vec4(0.);
    vec4 nAo=texelFetch(rockNorm,px,0);
    vec4 mat=texelFetch(rockMat,px,0);
    return shadeMassifSurface(world,geo.rgb,normalize(nAo.rgb),nAo.a,mat.rgb,mat.a);
}
vec4 raymarchMassif(vec2 world){
    float cx=p.biome.y;
    float H=max(p.biome.z,200.);
    float seed=p.biome.w;
    int qual=int(bio.meta.y+.5);
    // Tight screen-world early reject outside the massif's 3D silhouette envelope.
    if(world.x<cx-335.||world.x>cx+855.||world.y<1125.-H-65.)
        return vec4(0.);

    // Perspective camera ray passing EXACTLY through (world.x, world.y, 0) on the z=0 tank plane.
    // Start marching right in front of the nearest crags (z=-88) instead of empty water at z=-190.
    vec3 eyeW=vec3(p.camera.xy,-1550.);
    vec3 targetW=vec3(world.x,world.y,0.);
    vec3 rdW=normalize(targetW-eyeW);
    vec3 roW=targetW-rdW*(88./max(rdW.z,.1));

    // Transform into Y-up local massif coordinates q = (x - cx, 1125 - y, z).
    vec3 ro=vec3(roW.x-cx,1125.-roW.y,roW.z);
    vec3 rd=vec3(rdW.x,-rdW.y,rdW.z);

    int maxSteps=qual>=2?42:(qual==1?30:22);
    float stepMul=qual>=2?.58:(qual==1?.70:.80);
    float hitEps=qual>=2?1.1:1.7;
    float t=0.,tMax=315.;
    bool hit=false;
    for(int i=0;i<maxSteps;i++){
        vec3 q=ro+rd*t;
        float d=sdMassif(q,H,seed);
        if(d<hitEps){hit=true;break;}
        t+=d*stepMul;
        if(t>tMax)break;
    }
    if(!hit)return vec4(0.);

    vec3 hitQ=ro+rd*t;
    vec3 N=massifNormal(hitQ,-rd,H,seed);
    float ao=massifAO(hitQ,N,H,seed,qual>=2?3:2);

    // 3D geological mineral variation (dark fractured volcanic basalt, wet slate, trace sulphur veins).
    vec3 sp=hitQ+vec3(seed*7.13,0.,seed*3.91);
    float strata=ridged3_2(sp*vec3(.025,.064,.025));
    float mineral=smoothstep(.62,.88,noise3(sp*vec3(.036,.022,.036)));
    float crevice=smoothstep(.20,.68,strata);
    vec3 rockAlbedo=vec3(.020,.027,.036)*(.38+.62*crevice);
    rockAlbedo+=vec3(.022,.030,.040)*smoothstep(.60,.86,strata)*.38;
    rockAlbedo+=vec3(.036,.019,.004)*mineral*.24;
    vec3 v0=vec3(-14.,H,0.),v1=vec3(-135.,H*.76,16.),v2=vec3(108.,H*.86,10.),v3=vec3(-205.,H*.48,-14.);
    float dVent=min(min(length(hitQ-v0),length(hitQ-v1)),min(length(hitQ-v2),length(hitQ-v3)));
    float crust=exp(-dVent*.018)*smoothstep(.34,.78,mineral*.70+crevice*.30);
    rockAlbedo+=vec3(.052,.036,.007)*crust;

    return shadeMassifSurface(world,hitQ,N,ao,rockAlbedo,crevice);
}
vec3 octDecode(vec2 f){
    vec3 n=vec3(f.x,f.y,1.-abs(f.x)-abs(f.y));
    if(n.z<0.){
        vec2 s=vec2(n.x>=0.?1.:-1.,n.y>=0.?1.:-1.);
        n.xy=(1.-abs(n.yx))*s;
    }
    return normalize(n);
}
float sdDistantSpireMacro(vec3 q,float worldW,float H,float seed){
    if(q.y<-125.||q.y>H*.88||q.z<235.||q.z>575.)
        return max(max(q.y-H*.86,245.-q.z),max(q.z-565.,-125.-q.y));
    float d=1e5;
    float s0=sin(seed*.73+1.1);
    float s1=cos(seed*.51+2.4);
    // 1. Left-flank volcanic ridge & single tall broken chimney (z ~ 315)
    {
        float bx=worldW*(.205+.030*s0);
        vec3 pA=vec3(q.x-bx,q.y,q.z-315.);
        float bA=max(max(max(-390.-pA.x,pA.x-270.),pA.y-H*.86),max(-88.-pA.z,pA.z-102.));
        if(bA<42.){
            float footMask=smoothstep(-370.,-180.,pA.x)*smoothstep(235.,45.,pA.x);
            float zEnv=exp(-pow(max(abs(pA.z-14.)-22.,0.)/74.,2.));
            float mtnNoise=ridged2(vec2(pA.x*.0056-seed*.5,pA.z*.0070+seed*.8));
            float ridgeSlope=.18+.16*smoothstep(140.,-220.,pA.x);
            float ridgeH=H*ridgeSlope*(.52+.62*mtnNoise)*zEnv;
            ridgeH=ridgeH*footMask-165.*(1.-footMask);
            float dA=max((pA.y-ridgeH)*.66,max(-74.-pA.z,pA.z-92.));
            float mainShaft=sdSpire(pA,vec3(22.,0.,-4.),H*.80,56.,17.,vec2(22.,-6.));
            float shN=(noise3((pA+vec3(seed*4.3,0.,seed*2.1))*.032)-.5)*26.;
            float shP=dot(pA-vec3(34.,H*.66,-4.),normalize(vec3(.56,.80,-.22)))+shN;
            mainShaft=-smin(-mainShaft,-shP,8.);
            dA=smin(dA,mainShaft,30.);
            float tooth=sdSpire(pA,vec3(-165.,0.,28.),H*.34,48.,14.,vec2(-18.,6.));
            tooth=-smin(-tooth,-(dot(pA-vec3(-175.,H*.28,28.),normalize(vec3(-.52,.83,-.18)))+shN*.6),7.);
            dA=smin(dA,tooth,28.);
            d=min(d,dA);
        }else{d=min(d,bA);}
    }
    // 2. Far deeper, smaller jagged rift crag & sloping spine across the open chasm (z ~ 485)
    {
        float bx=worldW*(.535+.035*s1);
        vec3 pB=vec3(q.x-bx,q.y,q.z-485.);
        float bB=max(max(max(-230.-pB.x,pB.x-240.),pB.y-H*.56),max(-78.-pB.z,pB.z-88.));
        if(bB<42.){
            float footMask=smoothstep(-205.,-80.,pB.x)*smoothstep(215.,75.,pB.x);
            float zEnv=exp(-pow(max(abs(pB.z)-16.,0.)/58.,2.));
            float mtnNoise=ridged2(vec2(pB.x*.0075+seed*.6,pB.z*.0085-seed*.4));
            float ridgeH=H*(.11+.15*exp(-pow((pB.x-15.)/125.,2.)))*(.52+.58*mtnNoise)*zEnv;
            ridgeH=ridgeH*footMask-165.*(1.-footMask);
            float dB=max((pB.y-ridgeH)*.68,max(-64.-pB.z,pB.z-78.));
            float needle=sdSpire(pB,vec3(-18.,0.,-4.),H*.47,40.,11.,vec2(-18.,4.));
            float shN=(noise3((pB+vec3(seed*3.1,0.,seed*5.7))*.038)-.5)*18.;
            needle=-smin(-needle,-(dot(pB-vec3(-26.,H*.40,-4.),normalize(vec3(-.50,.85,-.16)))+shN),6.);
            dB=smin(dB,needle,24.);
            float fin=sdSpire(pB,vec3(74.,0.,18.),H*.29,44.,14.,vec2(20.,-4.));
            fin=-smin(-fin,-(dot(pB-vec3(84.,H*.23,18.),normalize(vec3(.58,.79,-.18)))+shN*.7),6.);
            dB=smin(dB,fin,26.);
            d=min(d,dB);
        }else{d=min(d,bB);}
    }
    // 3. Low recessed basalt shoulder trailing into the abyss behind the foreground massif's left edge (z ~ 410)
    {
        float bx=worldW*(.705-.020*s0);
        vec3 pD=vec3(q.x-bx,q.y,q.z-410.);
        float bD=max(max(max(-210.-pD.x,pD.x-180.),pD.y-H*.42),max(-72.-pD.z,pD.z-80.));
        if(bD<42.){
            float footMask=smoothstep(-185.,-45.,pD.x)*smoothstep(160.,40.,pD.x);
            float zEnv=exp(-pow(max(abs(pD.z)-18.,0.)/62.,2.));
            float mtnNoise=ridged2(vec2(pD.x*.0068+seed*.4,pD.z*.0078+seed*.7));
            float ridgeH=H*(.16+.16*smoothstep(-150.,90.,pD.x))*(.55+.58*mtnNoise)*zEnv;
            ridgeH=ridgeH*footMask-165.*(1.-footMask);
            float dD=max((pD.y-ridgeH)*.68,max(-62.-pD.z,pD.z-72.));
            d=min(d,dD);
        }else{d=min(d,bD);}
    }
    return d;
}
float sdDistantSpire(vec3 q,float worldW,float H,float seed){
    float d=sdDistantSpireMacro(q,worldW,H,seed);
    if(d>38.)return d-22.;
    vec3 sp=q+vec3(seed*5.71,0.,seed*2.83);
    float w=(noise3(sp*.0095)-.5)*18.;
    vec3 qp=sp+vec3(w,-w*.45,w*.7);
    float macroRidge=ridged3_2(qp*vec3(.0135,.0090,.0135));
    float shelfN=1.-abs(noise3(qp*vec3(.022,.042,.022))*2.-1.);
    float disp=(macroRidge-.48)*24.+(shelfN*shelfN-.45)*8.;
    float bedFade=smoothstep(-110.,-15.,q.y);
    return d-disp*.74*bedFade;
}
vec4 shadeDistantSpireSurface(vec2 world,vec3 hitW,vec3 N,float ao){
    float H=max(p.biome.z,200.);
    float seed=p.biome.w;
    const float bedY=1095.;
    vec3 eyeW=vec3(p.camera.xy,-1550.);
    vec3 hitQ=vec3(hitW.x,bedY-hitW.y,hitW.z);
    vec3 eyeQ=vec3(eyeW.x,bedY-eyeW.y,eyeW.z);
    vec3 V=normalize(eyeQ-hitQ);
    float topFade=pow(clamp(hitQ.y/max(H*.74,1.),0.,1.),1.35);
    float fresnel=pow(1.-max(dot(N,V),0.),3.0);

    vec3 sp=hitQ+vec3(seed*5.71,0.,seed*2.83);
    float strata=ridged3_2(sp*vec3(.022,.054,.022));
    float crevice=smoothstep(.22,.70,strata);
    vec3 rockAlbedo=vec3(.022,.030,.040)*(.40+.60*crevice);
    rockAlbedo+=vec3(.020,.028,.038)*smoothstep(.60,.86,strata)*.34;

    // Keep the distant formations faintly readable as looming cold-twilight silhouettes in dark
    // intervals (with real atmospheric falloff between z=315 and z=490), while preserving huge
    // dynamic contrast when a far-Z fish or deep-gliding squid briefly lights them up.
    float waterPath=max(hitW.z+68.,0.);
    vec3 waterCol=abyssalWater(world);
    float upSky=max(dot(N,normalize(vec3(-.22,.90,-.36))),0.);
    float twilightMask=smoothstep(1105.,925.,world.y)*(.35+.65*topFade);
    vec3 faintTwilight=(rockAlbedo*vec3(.085,.135,.185)*(.28+.72*upSky)
                       +vec3(.0016,.0034,.0052)*fresnel*(.35+.65*upSky))*ao*twilightMask;
    vec3 darkCore=basaltAmbient(N,rockAlbedo,ao,topFade,fresnel)*smoothstep(1105.,965.,world.y);
    float silTransmit=exp(-waterPath*.0024);
    vec3 col=mix(waterCol,darkCore,silTransmit)+faintTwilight*exp(-waterPath*.0027);

    vec3 bioAccum=vec3(0.);
    int nLights=int(bio.meta.x+.5);
    for(int i=0;i<nLights&&i<16;i++){
        vec4 L=bio.posRad[i];
        vec3 Lcol=bio.colInt[i].rgb;
        vec3 Lq=vec3(L.x,bedY-L.y,bio.colInt[i].w);
        vec3 Lvec=Lq-hitQ;
        float dist=length(Lvec);
        float reach=L.z*1.52;
        if(dist>=reach)continue;
        float att=pow(1.-dist/reach,2.15)*L.w;
        vec3 Ldir=Lvec/max(dist,1.);
        float ndl=max(dot(N,Ldir),0.);
        float backRim=fresnel*pow(clamp(dot(-V,Ldir)*.5+.5,0.,1.),2.0)*smoothstep(-.22,.48,dot(N,Ldir)+.26);
        if(ndl<=.005&&backRim<=.015)continue;
        vec3 Hvec=normalize(Ldir+V);
        float spec=pow(max(dot(N,Hvec),0.),20.)*(.38+.62*crevice);
        float dirDiff=pow(ndl,1.15)*ao*ao;
        bioAccum+=Lcol*att*(
            rockAlbedo*dirDiff*1.65+
            vec3(.30,.40,.50)*spec*ao*.24+
            Lcol*backRim*ao*.13
        );
    }
    vec3 bioLit=bioAccum/(vec3(1.)+bioAccum*10.);
    vec3 bioTransmit=exp(-waterPath*vec3(.0052,.0033,.0025));
    col+=bioLit*bioTransmit;
    return vec4(col*tint.rgb,1.);
}
vec4 shadeDistantSpireFromGBuffer(vec2 world){
    ivec2 px=ivec2(gl_FragCoord.xy);
    vec4 bg=texelFetch(rockBg,px,0);
    if(bg.a<=.01)return vec4(0.);
    vec3 eyeW=vec3(p.camera.xy,-1550.);
    vec3 targetW=vec3(world.x,world.y,0.);
    vec3 rdW=normalize(targetW-eyeW);
    float tHit=(bg.r-eyeW.z)/max(rdW.z,.001);
    vec3 hitW=eyeW+rdW*tHit;
    return shadeDistantSpireSurface(world,hitW,octDecode(bg.gb),bg.a);
}
vec4 raymarchDistantSpire(vec2 world){
    float worldW=max(1.,p.settings.w);
    float H=max(p.biome.z,200.);
    float seed=p.biome.w;
    int qual=int(bio.meta.y+.5);
    const float bedY=1095.;
    if(world.y<bedY-H*.86||world.y>1132.)
        return vec4(0.);
    vec3 eyeW=vec3(p.camera.xy,-1550.);
    vec3 targetW=vec3(world.x,world.y,0.);
    vec3 rdW=normalize(targetW-eyeW);
    float tStart=(235.-eyeW.z)/max(rdW.z,.1);
    vec3 roW=eyeW+rdW*tStart;
    vec3 ro=vec3(roW.x,bedY-roW.y,roW.z);
    vec3 rd=vec3(rdW.x,-rdW.y,rdW.z);
    int maxSteps=qual>=2?44:(qual==1?34:24);
    float stepMul=qual>=2?.62:(qual==1?.72:.82);
    float hitEps=qual>=2?1.3:1.9;
    float t=0.,tMax=370.;
    bool hit=false;
    for(int i=0;i<maxSteps;i++){
        vec3 q=ro+rd*t;
        if(q.y<-120.)break;
        float d=sdDistantSpire(q,worldW,H,seed);
        if(d<hitEps){hit=true;break;}
        t+=d*stepMul;
        if(t>tMax)break;
    }
    if(!hit)return vec4(0.);
    vec3 hitQ=ro+rd*t;
    const vec2 e=vec2(2.4,-2.4);
    vec3 N=normalize(
        e.xyy*sdDistantSpire(hitQ+e.xyy,worldW,H,seed)+
        e.yyx*sdDistantSpire(hitQ+e.yyx,worldW,H,seed)+
        e.yxy*sdDistantSpire(hitQ+e.yxy,worldW,H,seed)+
        e.xxx*sdDistantSpire(hitQ+e.xxx,worldW,H,seed));
    float occ=0.,sca=1.;
    for(int i=1;i<=2;i++){
        float dist=12.+float(i)*16.;
        occ+=max(0.,dist-sdDistantSpireMacro(hitQ+N*dist,worldW,H,seed))*sca;
        sca*=.56;
    }
    float ao=clamp(1.-occ*.020,.10,1.);
    vec3 hitW=vec3(hitQ.x,bedY-hitQ.y,hitQ.z);
    return shadeDistantSpireSurface(world,hitW,N,ao);
}
float plumeOpacity(float density,float layerFactor){
    // Physically-inspired Beer-Lambert ash extinction: soft feathered outer wisps,
    // quickly thickening into a near-opaque black-smoker core that genuinely hides
    // swimmers passing behind the column.
    return .988*(1.-exp(-6.8*pow(density,1.58)))*layerFactor;
}
vec4 smokePlume(vec2 world,float layerFactor){
    // Broad, billowing near-black smoke emerging from the vents and spreading wide
    // horizontally across the abyss, revealed softly when bioluminescent creatures pass.
    float t=p.screen.z;
    vec2 wuv=world/vec2(max(1.,p.settings.w),1125.);
    if(wuv.x<0.||wuv.x>1.||wuv.y<0.||wuv.y>1.)
        return vec4(0.);

    // Keep world-space horizontal billowing consistent across 16:10, 21:9 and 32:9.
    float xScale=1800./max(1.,p.settings.w);
    vec2 uvScale=vec2(xScale,1.);

    // Nonlinear flare with height above the spire summits: cohesive rising jets at first,
    // accelerating outward into a broad horizontal canopy higher up.
    float summitY=1125.-max(p.biome.z,200.);
    float aloft=clamp((summitY+10.-world.y)/max(summitY-40.,1.),0.,1.);
    float flare=pow(aloft,2.3);

    // Safe L1-cached envelope pre-check scaled to the height-dependent warp+feather reach:
    // skips ALL FBM & lighting on ~60% empty screen pixels with zero diagonal edge clipping!
    vec4 simBase=texture(plumeField,wuv);
    if(simBase.z<.0015){
        vec2 envOff=mix(vec2(.062,.072),vec2(.122,.096),flare)*uvScale;
        float envD=max(max(texture(plumeField,clamp(wuv+vec2(envOff.x,0.),vec2(.002),vec2(.998))).z,
                           texture(plumeField,clamp(wuv-vec2(envOff.x,0.),vec2(.002),vec2(.998))).z),
                       max(texture(plumeField,clamp(wuv+vec2(0.,envOff.y),vec2(.002),vec2(.998))).z,
                           texture(plumeField,clamp(wuv-vec2(0.,envOff.y),vec2(.002),vec2(.998))).z));
        if(envD<.0015){
            envD=max(max(texture(plumeField,clamp(wuv+envOff*.85,vec2(.002),vec2(.998))).z,
                         texture(plumeField,clamp(wuv-envOff*.85,vec2(.002),vec2(.998))).z),
                     max(texture(plumeField,clamp(wuv+vec2(envOff.x,-envOff.y)*.85,vec2(.002),vec2(.998))).z,
                         texture(plumeField,clamp(wuv+vec2(-envOff.x,envOff.y)*.85,vec2(.002),vec2(.998))).z));
            if(envD<.0015)
                return vec4(0.);
        }
    }

    vec2 warpAmp=mix(vec2(.032,.036),vec2(.092,.052),flare)*uvScale;
    vec2 fineAmp=mix(vec2(.012,.012),vec2(.026,.018),flare)*uvScale;
    vec2 fe=mix(vec2(.024,.032),vec2(.056,.044),flare)*uvScale;

    float d,puffs,alpha;
    vec3 sNorm;
    if(bio.meta.z>.5){
        vec2 sp=world*vec2(.0068,.0084)+vec2(t*.045,t*.13)-simBase.xy*1.6;
        vec2 warp=vec2(fastSmokeNoise(sp+vec2(4.2,-7.1)),fastSmokeNoise(sp+vec2(-13.4,11.8)))-.5;
        vec2 warpedUv=clamp(wuv+warp*warpAmp,vec2(.002),vec2(.998));
        float cDens=texture(plumeField,warpedUv).z;
        float crossDens=texture(plumeField,clamp(warpedUv+vec2(fe.x,0.),vec2(.002),vec2(.998))).z+
                        texture(plumeField,clamp(warpedUv-vec2(fe.x,0.),vec2(.002),vec2(.998))).z+
                        texture(plumeField,clamp(warpedUv+vec2(0.,fe.y),vec2(.002),vec2(.998))).z+
                        texture(plumeField,clamp(warpedUv-vec2(0.,fe.y),vec2(.002),vec2(.998))).z;
        float rawDens=cDens*.36+crossDens*.16;
        puffs=fastSmokeNoise(sp*1.25+warp*2.1);
        float cloudShape=.38+.90*puffs;
        d=smoothstep(.010,1.02,rawDens*cloudShape);
        alpha=plumeOpacity(d,layerFactor);
        if(alpha<.004) return vec4(0.);
        vec2 dxUv=clamp(warpedUv+vec2(.016*xScale,0.),vec2(.002),vec2(.998));
        vec2 dyUv=clamp(warpedUv+vec2(0.,.024),vec2(.002),vec2(.998));
        float dX=smoothstep(.015,.92,texture(plumeField,dxUv).z*cloudShape);
        float dY=smoothstep(.015,.92,texture(plumeField,dyUv).z*cloudShape);
        sNorm=normalize(vec3((d-dX)*2.4,(d-dY)*2.4,.52));

    }else if(bio.meta.y<1.5){
        // Medium smoke path: pre-baked seamless 2-octave texture noise keeps rich rolling
        // billows and full 3D bioluminescent scattering while avoiding 31 procedural octaves.
        vec2 sp=world*vec2(.0068,.0084)+vec2(t*.045,t*.13)-simBase.xy*1.6;
        vec2 warp=vec2(fastFbm2(sp+vec2(4.2,-7.1)),fastFbm2(sp+vec2(-13.4,11.8)))-.5;
        vec2 warpedUv=clamp(wuv+warp*warpAmp,vec2(.002),vec2(.998));
        float cDens=texture(plumeField,warpedUv).z;
        float crossDens=texture(plumeField,clamp(warpedUv+vec2(fe.x,0.),vec2(.002),vec2(.998))).z+
                        texture(plumeField,clamp(warpedUv-vec2(fe.x,0.),vec2(.002),vec2(.998))).z+
                        texture(plumeField,clamp(warpedUv+vec2(0.,fe.y),vec2(.002),vec2(.998))).z+
                        texture(plumeField,clamp(warpedUv-vec2(0.,fe.y),vec2(.002),vec2(.998))).z;
        float rawDens=cDens*.36+crossDens*.16;
        if(rawDens<.008)
            return vec4(0.);
        float billow=fastFbm2(sp*1.25+warp*2.1);
        puffs=fastSmokeNoise(sp*2.45+warp*3.0+vec2(0.,t*.10));
        float cloudShape=.38+.54*billow+.38*puffs;
        d=smoothstep(.010,1.02,rawDens*cloudShape);
        alpha=plumeOpacity(d,layerFactor);
        if(alpha<.004)
            return vec4(0.);
        vec2 dxUv=clamp(warpedUv+vec2(.016*xScale,0.),vec2(.002),vec2(.998));
        vec2 dyUv=clamp(warpedUv+vec2(0.,.024),vec2(.002),vec2(.998));
        float dX=smoothstep(.015,.92,texture(plumeField,dxUv).z*cloudShape);
        float dY=smoothstep(.015,.92,texture(plumeField,dyUv).z*cloudShape);
        sNorm=normalize(vec3((d-dX)*2.4,(d-dY)*2.4,.52));
    }else{
        int qual=int(bio.meta.y+.5);
        // Slightly broader horizontal noise scale encourages rolling horizontal billows.
        vec2 sp=world*vec2(.0068,.0084)+vec2(t*.045,t*.13)-simBase.xy*1.6;
        vec2 warp=vec2(fbm(sp+vec2(4.2,-7.1)),fbm(sp+vec2(-13.4,11.8)))-.5;
        vec2 fineWarp=qual>=1?vec2(fbm(sp*2.1+warp*2.0+vec2(0.,t*.07)),
                                   fbm(sp*2.1+warp*2.0+vec2(19.7,-8.3+t*.07)))-.5:vec2(0.);
        vec2 warpedUv=clamp(wuv+warp*warpAmp+fineWarp*fineAmp,vec2(.002),vec2(.998));

        // Soft feathering of the fluid field (9-tap on High, fast 5-tap cross on Medium/Low).
        float cDens=texture(plumeField,warpedUv).z;
        float crossDens=texture(plumeField,clamp(warpedUv+vec2(fe.x,0.),vec2(.002),vec2(.998))).z+
                        texture(plumeField,clamp(warpedUv-vec2(fe.x,0.),vec2(.002),vec2(.998))).z+
                        texture(plumeField,clamp(warpedUv+vec2(0.,fe.y),vec2(.002),vec2(.998))).z+
                        texture(plumeField,clamp(warpedUv-vec2(0.,fe.y),vec2(.002),vec2(.998))).z;
        float rawDens;
        if(qual>=2){
            float diagDens=texture(plumeField,clamp(warpedUv+fe*.75,vec2(.002),vec2(.998))).z+
                           texture(plumeField,clamp(warpedUv-fe*.75,vec2(.002),vec2(.998))).z+
                           texture(plumeField,clamp(warpedUv+vec2(fe.x,-fe.y)*.75,vec2(.002),vec2(.998))).z+
                           texture(plumeField,clamp(warpedUv+vec2(-fe.x,fe.y)*.75,vec2(.002),vec2(.998))).z;
            rawDens=cDens*.28+crossDens*.11+diagDens*.07;
        }else{
            rawDens=cDens*.36+crossDens*.16;
        }
        if(rawDens<.008)
            return vec4(0.);

        float billow=fbm(sp*1.25+warp*2.1);
        puffs=qual>=1?fbm(sp*2.45+warp*3.0+vec2(0.,t*.10)):billow;
        float detail=noise(sp*5.2+warp*3.4);
        float cloudShape=.32+.54*billow+.38*puffs+.12*detail;
        d=smoothstep(.010,1.02,rawDens*cloudShape);
        // Apply the final discard threshold before evaluating normals and lighting.
        alpha=plumeOpacity(d,layerFactor);
        if(alpha<.004)
            return vec4(0.);

        // Broad 3D cloud normal for smooth velvety billowing depth.
        vec2 dxUv=clamp(warpedUv+vec2(.016*xScale,0.),vec2(.002),vec2(.998));
        vec2 dyUv=clamp(warpedUv+vec2(0.,.024),vec2(.002),vec2(.998));
        float pDx=texture(plumeField,dxUv).z;
        float pDy=texture(plumeField,dyUv).z;
        float dX=pDx<=.005?0.:(qual>=1?smoothstep(.015,.92,pDx*(.42+.48*fbm3((sp+vec2(.22,0.))*1.25+warp*2.1)+.34*puffs+.12*detail))
                                      :smoothstep(.015,.92,pDx*cloudShape));
        float dY=pDy<=.005?0.:(qual>=1?smoothstep(.015,.92,pDy*(.42+.48*fbm3((sp+vec2(0.,.22))*1.25+warp*2.1)+.34*puffs+.12*detail))
                                      :smoothstep(.015,.92,pDy*cloudShape));
        sNorm=normalize(vec3((d-dX)*2.4,(d-dY)*2.4,.52));
    }

    // Very dark, brooding ink-charcoal smoke with whisper-subtle upper-twilight definition.
    float topTwilight=pow(clamp(1.-wuv.y,0.,1.),1.5);
    float thickness=smoothstep(.15,.72,d);
    float upLight=clamp(dot(sNorm,normalize(vec3(-.25,-.92,.30))),0.,1.);
    vec3 deepShadow=vec3(.00005,.00009,.00018);
    vec3 midSmoke=vec3(.00060,.00115,.00210)*(.30+.70*topTwilight);
    vec3 litRidge=vec3(.0021,.0040,.0068)*(.25+.75*topTwilight);
    vec3 smokeCol=mix(deepShadow,midSmoke,smoothstep(.08,.72,upLight*.65+.35*puffs));
    smokeCol=mix(smokeCol,litRidge,smoothstep(.58,1.,upLight)*thickness*.60);

    // 3D Z-aware volumetric bioluminescence scattering: foreground swimmers graze the
    // front folds lightly, in-plume swimmers scatter inside, and swimmers circling behind
    // the plume backlight thinner smoke margins like storm clouds.
    vec3 bioScat=vec3(0.);
    int nLights=int(bio.meta.x+.5);
    float plumeZ=mix(6.,24.,aloft);
    for(int i=0;i<nLights&&i<16;i++){
        vec4 L=bio.posRad[i];
        float dz=plumeZ-bio.colInt[i].w;
        vec3 toL=vec3(L.xy-world,dz*.82);
        float rad=L.z*1.15;
        float d2=dot(toL,toL);
        if(d2>=rad*rad)continue;
        float dist=sqrt(d2);
        vec3 Lcol=bio.colInt[i].rgb;
        float uL=1.-dist/rad;
        float att=uL*uL*sqrt(sqrt(uL))*L.w;
        vec3 Ldir=toL/max(dist,1.);
        float behind=smoothstep(16.,-64.,dz);
        float frontScatter=(.14+.86*max(dot(sNorm,Ldir),0.))*(1.-behind*.66);
        float edgeTrans=(1.-thickness*.64)*(.42+.58*(1.-abs(sNorm.z)));
        float backScatter=behind*edgeTrans*1.35;
        bioScat+=Lcol*att*(frontScatter+backScatter)*.024*(.35+.65*puffs);
    }
    smokeCol+=bioScat/(vec3(1.)+bioScat*26.);

    // Faint ember-ochre under-lighting on the undersides of smoke folds just above breathing vents.
    if(world.y>summitY-230.){
        float cx=p.biome.y;
        float H=max(p.biome.z,200.);
        float seed=p.biome.w;
        vec2 vPos[4]=vec2[4](
            vec2(cx-14.,1125.-H+6.),
            vec2(cx-135.,1125.-H*.76+6.),
            vec2(cx+108.,1125.-H*.86+6.),
            vec2(cx-205.,1125.-H*.48+6.)
        );
        float vScale[4]=float[4](1.,.85,.88,.72);
        vec3 ventScat=vec3(0.);
        for(int k=0;k<4;k++){
            float dx=world.x-vPos[k].x;
            float dy=vPos[k].y-world.y;
            if(dy<-24.||dy>210.||abs(dx)>150.)continue;
            float hFade=exp(-max(dy,0.)/(72.*vScale[k]))*smoothstep(-24.,12.,dy);
            float rSpread=26.+max(dy,0.)*.44;
            float xFade=exp(-(dx*dx)/(rSpread*rSpread));
            float pulse=ventPulse(t,seed,k);
            vec3 toVent=normalize(vec3(-dx,max(dy,10.),34.));
            float underLit=.22+.78*max(dot(sNorm,toVent),0.);
            ventScat+=vec3(.026,.0102,.0019)*hFade*xFade*pulse*underLit*(.38+.62*puffs);
        }
        smokeCol+=ventScat/(vec3(1.)+ventScat*22.);
    }

    return vec4(smokeCol,alpha);
}
vec4 inkCloud(vec2 local,float density,float seed,float ageNorm){
    float r=length(local);
    if(r>=1.)return vec4(0.);
    float t=p.screen.z;
    vec2 sp=local*2.15+vec2(seed,seed*.67)+vec2(t*.12,-t*.15);
    vec2 warp=vec2(fbm2(sp+vec2(3.1,-5.4)),fbm2(sp+vec2(-8.2,6.7)))-.5;
    float billow=fbm3(sp*1.25+warp*1.85);
    float radial=smoothstep(1.,.10,r+dot(warp,vec2(.32,.32)));
    float d=clamp(radial*(.44+.78*billow)*density,0.,1.);
    if(d<.006)return vec4(0.);
    int biomeId=BIOME_SPEC>=0?BIOME_SPEC:int(p.biome.x+.5);
    vec3 coreInk=biomeId==1?vec3(.0004,.0012,.0034):vec3(.0002,.0004,.0010);
    vec3 rimInk=biomeId==1?vec3(.007,.025,.052):vec3(.008,.015,.026);
    vec3 col=mix(rimInk,coreInk,smoothstep(.14,.76,d));
    float alpha=clamp(pow(d,1.55)*.88*(1.-smoothstep(.38,1.,ageNorm)),0.,.88);
    return vec4(col,alpha);
}
// --- Biome 3: The Kraken's Lair (3D raymarched sunlit rocky sea-cave, arches, nooks & caustics) ---
float smaxG(float a,float b,float k){return -smin(-a,-b,k);}
#include "grotto.glsl"
vec4 grottoBubble(){
    vec2 q=uv*2.4;
    float pixel=abs(dFdx(q.x));
    float wobble=tint.b;
    float large=smoothstep(2.,8.,tint.r);
    // Larger bubbles flatten and tilt as they change direction.
    q.y+=large*(.24*wobble*q.x+.24*q.x*q.x);
    q.y*=1.+large*(.36+.16*wobble);
    q.x+=large*.09*sin(5.*q.y+3.*wobble);
    float r=length(q);
    float aa=.6*pixel;
    float cover=1.-smoothstep(1.-aa,1.+aa,r);
    // Clear centre, dark reflected cavern and a broken silver crescent
    // where the curved top and lower rim catch the skylight.
    float rim=smoothstep(.56,.92,r);
    float arch=q.y+.72-.53*q.x*q.x;
    float sky=exp(-abs(arch)/(.10+.23*pixel))*(1.-smoothstep(.35,.83,abs(q.x+.21*wobble)));
    vec2 spot=q-vec2(-.36+.24*wobble,-.62);
    float glint=exp(-dot(spot,spot)/(.012+.20*pixel*pixel));
    float edge=rim*(.12+.68*max(0.,q.y)+.32*max(0.,-q.y));
    float silver=(sky+.86*glint+edge)*tint.g;
    vec3 glass=vec3(.002,.014,.022)+vec3(.60,.91,1.)*silver;
    float opacity=cover*(.15+.39*rim+.37*sky+.23*glint);
    // Below a few pixels the reflections merge into a single soft glint.
    float fine=smoothstep(.31,.85,pixel);
    float width=1.+.55*pixel*pixel;
    float bead=.74*exp(-2.*r*r/width)/width;
    return vec4(mix(glass,vec3(.39,.79,.95)*tint.g,fine),
                mix(opacity,bead,fine)*smoothstep(0.,110.,plume.y));
}
float grottoCaustics(vec2 xz,float t){
    // Liquid rotated dual-wave refractive caustics (no hex/grid artifacts!).
    vec2 p1=xz*.022+vec2(t*.22,-t*.15);
    vec2 p2=(rotOct*xz)*.029+vec2(-t*.19,t*.21);
    float w1=sin(p1.x+sin(p1.y*1.3+t*.42))+sin(p1.y*1.15-cos(p1.x*1.1-t*.36));
    float w2=sin(p2.x*1.2-cos(p2.y+t*.38))+cos(p2.y*1.1+sin(p2.x*1.15+t*.31));
    float f1=pow(clamp(1.-abs(w1)*.52,0.,1.),4.2);
    float f2=pow(clamp(1.-abs(w2)*.52,0.,1.),4.2);
    return clamp((f1+f2)*.68,0.,1.);
}
vec3 grottoNormal(vec3 q,float W,float seed,bool bgPass){
    const vec2 e=vec2(2.4,-2.4);
    vec3 n;
    if(bgPass){
        n=normalize(
            e.xyy*sdGrottoBg(q+e.xyy,W,seed)+
            e.yyx*sdGrottoBg(q+e.yyx,W,seed)+
            e.yxy*sdGrottoBg(q+e.yxy,W,seed)+
            e.xxx*sdGrottoBg(q+e.xxx,W,seed));
    }else{
        n=normalize(
            e.xyy*sdGrottoFg(q+e.xyy,W,seed)+
            e.yyx*sdGrottoFg(q+e.yyx,W,seed)+
            e.yxy*sdGrottoFg(q+e.yxy,W,seed)+
            e.xxx*sdGrottoFg(q+e.xxx,W,seed));
        // Natural multi-octave weathered coastal limestone grain (genuine stone facets, zero brain-coral folds!).
        vec3 sp=(q+vec3(seed*5.3,0.,seed*3.7));
        vec2 fp2=(rotOct*sp.xy)*.024+vec2(sp.z*.015,-sp.z*.011);
        const float fe=.35;
        float h0=fbm3(fp2)+.45*noise3(sp*.055);
        float hx=fbm3(fp2+vec2(fe,0.))+ .45*noise3(sp*.055+vec3(fe,0.,0.));
        float hy=fbm3(fp2+vec2(0.,fe))+ .45*noise3(sp*.055+vec3(0.,fe,0.));
        vec3 micro=vec3(hx-h0,hy-h0,0.)/fe;
        n=normalize(n-micro*.52);
    }
    return n;
}
float grottoSunShadow(vec3 ro,vec3 rd,float W,int steps){
    float res=1.;
    float t=12.;
    for(int i=0;i<steps;i++){
        if(t>340.)break;
        float h=sdGrottoFgMacro(ro+rd*t,W);
        if(h<1.8)return .06;
        res=min(res,3.0*h/t);
        t+=clamp(h*.85,12.,58.);
    }
    return clamp(res,.06,1.);
}
vec4 shadeGrottoFromGBuffer(vec2 world,bool bgPass){
    ivec2 px=ivec2(gl_FragCoord.xy);
    float time=p.screen.z;
    if(bgPass){
        vec4 bg=texelFetch(rockBg,px,0);
        if(bg.a<=.001)return vec4(0.);
        float cm=max(0.,(bg.a-.01)/.99);
        if(cm<.001)return vec4(bg.rgb,1.);
        float caust=grottoCaustics(vec2(world.x,215.+world.y*.16),time);
        return vec4(bg.rgb+vec3(.17,.31,.24)*caust*cm*.28,1.);
    }
    vec4 geo=texelFetch(rockGeo,px,0);
    if(geo.a<.5)return vec4(0.);
    vec4 mat=texelFetch(rockMat,px,0);

    int qual=int(bio.meta.y+.5);
    vec3 hitPos=geo.rgb;
    vec3 col=mat.rgb;
    float caustMask=mat.a;

    // Live animated liquid caustics dancing on upward-facing sunlit boulders & floor!
    float caust=caustMask<.001?0.:grottoCaustics(hitPos.xz+vec2(hitPos.y*.16,0.),time);
    col+=vec3(.17,.31,.24)*caust*caustMask*.95;

    // Live dynamic directional bioluminescent bounce from glowing creatures inside shadowy nooks!
    if(qual>=1 && bio.meta.x>.5){
        vec4 nAo=texelFetch(rockNorm,px,0);
        vec3 n=nAo.xyz;
        float ao=nAo.a;
        int nLights=int(bio.meta.x+.5);
        vec3 bioSum=vec3(0.);
        for(int i=0;i<nLights&&i<10;i++){
            vec4 L=bio.posRad[i];
            vec3 toL=vec3(L.xy-hitPos.xy,bio.colInt[i].a-hitPos.z);
            float d2=dot(toL,toL);
            if(d2>=L.z*L.z)continue;
            float dist=sqrt(d2);
            vec3 Lcol=bio.colInt[i].rgb;
            float att=pow(1.-dist/L.z,2.4)*L.w;
            float diff=max(dot(n,toL/max(dist,1.)),0.);
            bioSum+=Lcol*att*diff*.14;
        }
        vec3 caveTint=mix(vec3(.028,.044,.048),vec3(.068,.078,.066),ao);
        col+=caveTint*bioSum*4.5;
    }

    return vec4(col,1.);
}
vec4 shadeReefFromGBuffer(vec2 world,bool bgPass){
    ivec2 px=ivec2(gl_FragCoord.xy);
    float time=p.screen.z;
    if(bgPass){
        vec4 bg=texelFetch(rockBg,px,0);
        if(bg.a<=.001)return vec4(0.);
        float cm=max(0.,(bg.a-.01)/.99);
        float caust=grottoCaustics(vec2(world.x,220.+world.y*.22),time*1.15);
        return vec4(bg.rgb+vec3(.20,.34,.28)*caust*cm*.35,1.);
    }
    vec4 geo=texelFetch(rockGeo,px,0);
    if(geo.a<.5)return vec4(0.);
    vec4 nAo=texelFetch(rockNorm,px,0);
    vec4 mat=texelFetch(rockMat,px,0);

    vec3 hitPos=geo.rgb;
    float ao=nAo.a;
    vec3 col=mat.rgb;
    float caustMask=mat.a;

    // Bright shallow-water tropical caustics dancing crisply across coral boulders & terraces!
    float caust=grottoCaustics(hitPos.xz+vec2(hitPos.y*.18,0.),time*1.18);
    col+=vec3(.18,.28,.20)*caust*caustMask*.54;

    // Only the stone is shadowed. Water between the eye and the crest
    // still scatters light, even in the darkest crevices on the far side.
    col=mix(vec3(.003,.011,.022),col,.26+.74*ao);
    col*=mix(vec3(.88,.92,.95),vec3(.24,.30,.36),smoothstep(810.,1125.,world.y));
    float path=smoothstep(12.,215.,hitPos.z);
    col*=exp(-vec3(1.05,.38,.21)*path);
    col=mix(col,vec3(.004,.078,.172),.68*path);
    return vec4(col,1.);
}
// The colony skirts are drawn over the stalk ends. Bring the actual shelf
// back through the gaps, with a band of encrusting growth at the contact.
vec4 reefFoot(vec2 world,vec2 local,vec3 pigment){
    vec4 rock=shadeReefFromGBuffer(world,false);
    if(rock.a==0.)return rock;
    float ridges=fastSmokeNoise(world*vec2(.087,.12));
    float grains=fastSmokeNoise(world*.39);
    float relief=.7*ridges+.3*grains-.5;
    float x2=local.x*local.x;
    float lip=local.y+.40-.43*x2+relief*1.08;
    float radius=length(local);
    float mask=1.-smoothstep(.53,.99,radius);
    float cover=smoothstep(-.06,.08,lip)*mask;
    float crust=1.-smoothstep(.04,.44,abs(lip-.08));
    vec3 foot=rock.rgb*(.46+.54*smoothstep(.06,.83,radius));
    foot+=crust*(pigment*.15+vec3(.022,.020,.013))*(.16+2.8*ridges*grains*grains);
    return vec4(foot,cover);
}
vec4 raymarchGrotto(vec2 world,bool bgPass){
    float W=max(1.,p.settings.w);
    float seed=p.biome.y;
    float time=p.screen.z;
    int qual=int(bio.meta.y+.5);

    // Subtle 3D perspective camera centered on the cavern oculus.
    vec3 camPos=vec3(W*.50,520.,-1650.);
    vec3 rd=normalize(vec3(world.x-camPos.x,world.y-camPos.y,1650.));

    if(!bgPass){
        // Fast analytical empty-space early-out for the wide open sunlit center water!
        float dCheck=sdGrotto2D(world,W);
        if(dCheck>42.)return vec4(0.);
    }

    float zStart=bgPass?115.:-14.;
    float zEnd=bgPass?305.:145.;
    float tStart=(zStart-camPos.z)/rd.z;
    float tEnd=(zEnd-camPos.z)/rd.z;
    float t=tStart;
    bool hit=false;
    int maxSteps=bgPass?(qual==0?24:qual==1?32:40):(qual==0?28:qual==1?38:48);
    float stepMul=bgPass?.86:.82;
    for(int i=0;i<maxSteps;i++){
        vec3 pos=camPos+rd*t;
        float d=bgPass?sdGrottoBg(pos,W,seed):sdGrottoFg(pos,W,seed);
        if(d<1.6){hit=true;break;}
        t+=max(d*stepMul,2.6);
        if(t>tEnd)break;
    }
    if(!hit)return vec4(0.);

    vec3 hitPos=camPos+rd*t;
    vec3 n=grottoNormal(hitPos,W,seed,bgPass);
    float u=clamp(hitPos.x/W,0.,1.);
    float depthN=clamp(hitPos.y/1125.,0.,1.);

    // Sun direction streaming down from the top-center skylight oculus (in screen coords -Y is UP!).
    vec3 sunDir=normalize(vec3((W*.50-hitPos.x)*.28,-560.,-150.));
    float ndl=max(dot(n,sunDir),0.);
    float upFace=smoothstep(-.15,.85,-n.y);
    float oculusZone=exp(-pow(abs(u-.50)/.52,2.2));

    // Macro ambient occlusion for dark rocky crevices, overhangs, and hiding nooks.
    float ao=1.;
    if(!bgPass){
        int aoSteps=qual==0?2:3;
        float occ=0.,sca=1.;
        for(int i=1;i<=aoSteps;i++){
            float dist=12.+float(i)*18.;
            float d=sdGrottoFgMacro(hitPos+n*dist,W);
            occ+=max(0.,dist-d)*sca;
            sca*=.55;
        }
        ao=clamp(1.-occ*.018,.12,1.);
    }

    float shad=bgPass?(.28+.72*upFace):grottoSunShadow(hitPos+n*6.,sunDir,W,qual==0?5:qual==1?7:9);

    // Coastal limestone + warm sunlit golden-sandstone + subtle mossy olive-teal top growth.
    float rockVar=fbm2(hitPos.xy*.014+vec2(seed*.3,seed*.7));
    float mossMask=upFace*smoothstep(.35,.78,fbm2(hitPos.xy*.024+vec2(14.2,-9.1)))*(.35+.65*shad);
    vec3 darkStone=vec3(.009,.019,.028);
    vec3 wetLimestone=mix(vec3(.024,.040,.048),vec3(.056,.070,.060),rockVar);
    vec3 sunlitSandstone=vec3(.165,.168,.112);
    vec3 mossCol=vec3(.024,.068,.044);
    vec3 albedo=mix(wetLimestone,sunlitSandstone,upFace*shad*(.35+.65*oculusZone)*.78);
    albedo=mix(albedo,mossCol,mossMask*.48);

    // Direct skylight illumination + deep turquoise cavern bounce ambient.
    vec3 skyBounce=mix(vec3(.004,.018,.034),vec3(.016,.076,.110),upFace*.65+oculusZone*.35);
    vec3 sunCol=mix(vec3(.16,.44,.52),vec3(.56,.64,.50),upFace*oculusZone*.68);
    vec3 col=albedo*(skyBounce*(.42+.58*ao)+sunCol*ndl*shad*(.65+.55*oculusZone));

    // Crisp animated liquid water-surface caustics dancing on upward-facing sunlit boulders & floor!
    float caust=grottoCaustics(hitPos.xz+vec2(hitPos.y*.16,0.),time);
    float caustMask=upFace*shad*(.24+.76*oculusZone)*smoothstep(.08,.35,depthN);
    col+=vec3(.17,.31,.24)*caust*caustMask*(bgPass?.28:.95);

    // Subtle rim sheen from skylight grazing the upper cave overhang edges!
    float rim=pow(1.-max(dot(n,-rd),0.),2.8)*oculusZone*(.35+.65*shad);
    col+=vec3(.045,.165,.205)*rim*(bgPass?.28:.55);

    // Dynamic directional bioluminescent bounce from glowing creatures inside shadowy nooks!
    if(!bgPass&&qual>=1){
        int nLights=int(bio.meta.x+.5);
        vec3 bioSum=vec3(0.);
        for(int i=0;i<nLights&&i<10;i++){
            vec4 L=bio.posRad[i];
            vec3 toL=vec3(L.xy-hitPos.xy,bio.colInt[i].a-hitPos.z);
            float d2=dot(toL,toL);
            if(d2>=L.z*L.z)continue;
            float dist=sqrt(d2);
            vec3 Lcol=bio.colInt[i].rgb;
            float att=pow(1.-dist/L.z,2.4)*L.w;
            float diff=max(dot(n,toL/max(dist,1.)),0.);
            bioSum+=Lcol*att*diff*.14;
        }
        col+=albedo*bioSum*4.5;
    }

    // Rich turquoise underwater atmospheric depth perspective (stronger on background twin arches!).
    vec3 waterFog=mix(vec3(.004,.032,.064),vec3(.014,.095,.148),oculusZone*smoothstep(.95,.10,depthN));
    float fogAmt=bgPass?clamp(.46+(hitPos.z-105.)/240.*.34,.46,.82)
                       :clamp(max(hitPos.z,0.)/260.*.28,0.,.26);
    col=mix(col,waterFog,fogAmt);

    // Subtle dark vignette at extreme rock borders so overhangs frame the glowing center dramatically.
    col=mix(darkStone,col,.35+.65*ao);
    return vec4(col,1.);
}
// The mesh lives in Y-down tank space, with Y-up lighting normals.
vec3 boneLight(vec3 pos,vec3 N,float rim){
    vec3 light=vec3(0);
    int count=int(bio.meta.x);
    vec2 eye=vec2(p.settings.w*.5,p.biome.y);
    float invEyeZ=1./p.biome.z;
    for(int i=0; i<count; ++i){
        vec4 L=bio.posRad[i];
        float rad2=L.z*L.z;
        vec3 source=vec3(L.xy,bio.colInt[i].w);
        source.xy+=(eye-source.xy)*(source.z*invEyeZ);
        vec3 d=source-pos;
        float d2=dot(d,d);
        if(d2>=rad2) continue;
        float q=d2/rad2;
        d.y=-d.y;
        float incidence=dot(N,d*inversesqrt(max(1.,d2)));
        float wrap=max(0.,(incidence+.24)/1.24);
        float attenuation=(1.-q)*(1.-q)/(.048+q);
        light+=bio.colInt[i].rgb*(L.w*.192*attenuation)*(.035+wrap+.18*rim*wrap);
    }
    return light;
}
vec3 shadeBone(bool rear) {
    ivec2 px=ivec2(gl_FragCoord.xy);
    vec3 N, pos, albedo;
    float ao, stain;
    if(rear){
        vec4 g=texelFetch(rockBg,px,0);
        if(g.x>=0.) discard;
        N=vec3(g.yz,1.-abs(g.y)-abs(g.z));
        N.xy+=mix(vec2(1),vec2(-1),greaterThanEqual(N.xy,vec2(0)))*max(0.,-N.z);
        N=normalize(N);
        ao=floor(g.a/32.)/31.;
        stain=mod(g.a,32.)/31.;
        albedo=mix(vec3(.13,.145,.155),vec3(.56,.53,.43),stain);
        float z=g.x+1.;
        vec2 eye=vec2(p.settings.w*.5,p.biome.y);
        pos=vec3(uv+(eye-uv)*(z/p.biome.z),z);
    }else{
        vec4 g=texelFetch(rockGeo,px,0);
        if(g.a<.5) discard;
        vec4 n=texelFetch(rockNorm,px,0),m=texelFetch(rockMat,px,0);
        pos=g.xyz;
        N=normalize(n.xyz);
        ao=n.w;
        albedo=m.rgb;
        stain=m.a;
    }
    float dust=smoothstep(.35,.85,N.y)*(.32+.34*stain);
    albedo=mix(albedo,vec3(.45,.485,.49),dust);
    vec3 V=normalize(vec3(.5*p.settings.w-pos.x,pos.y-p.biome.y,p.biome.z-pos.z));
    float rim=pow(1.-clamp(dot(V,N),0.,1.),3.);
    float sky=max(0.,dot(N,normalize(vec3(-.38,1.,.24))));
    vec3 ambient=vec3(.46,.68,.91)*(.003+.031*sky+.012*rim);
    vec3 lit=albedo*ao*(ambient+boneLight(pos,N,rim));
    float aboveBed=p.biome.w-pos.y;
    lit*=mix(.27,1.,smoothstep(-4.,30.,aboveBed));
    float transmission=.87*exp(-.0046*max(0.,80.-pos.z));
    return mix(vec3(.0015,.0036,.0047),lit,transmission);
}
// Nearby fragments just above the bed cast short, soft shadows. Only
// sample the baked layer nearest this part of the plane.
float boneContact(vec2 q,float z){
    vec2 st=(q-p.camera.xy)/p.camera.zw+.5;
    if(any(lessThan(st,vec2(0)))||any(greaterThan(st,vec2(1)))) return 0.;
    if(z<0.){
        float rear=textureLod(rockBg,st,0.).x;
        return rear<0.?1.-smoothstep(12.,68.,abs(rear+1.-z)):0.;
    }
    vec4 g=textureLod(rockGeo,st,0.);
    return g.w*(1.-smoothstep(12.,68.,abs(g.z-z)));
}
// Intersect the same off-axis eye ray used for the ribs with the XZ plane.
// The progressively foreshortened ripples dissolve into suspended sediment.
vec4 whaleSilt(vec2 q){
    vec2 eye=vec2(.5*p.settings.w,p.biome.y);
    float w=(p.biome.w-eye.y)/(q.y-eye.y);
    vec2 bed=vec2((q.x-eye.x)*w,p.biome.z*(1.-w));
    float visibility=smoothstep(-1340.,-300.,bed.y);
    if(visibility<=0.) discard;
    float distant=1.-smoothstep(-950.,70.,bed.y);
    float dunes=fastSmokeNoise(bed*vec2(.0022,.0038));
    float rolling=fastSmokeNoise(bed*vec2(.004,.009));
    float swell=fastSmokeNoise(bed*vec2(.013,.031));
    float phase=.134*bed.y+.008*bed.x+rolling*12.+swell*4.+22.*dunes;
    float crest=sin(phase+.57*sin(phase));
    float flecks=fastSmokeNoise(bed*.125);
    float grain=hash(floor(bed*1.25));
    float relief=.19+.62*rolling+.32*swell+.43*(dunes-.25)+.21*crest*swell;
    relief+=.27*(grain-.5)+.45*(flecks-.5);
    relief+=smoothstep(.72,.91,flecks)*(.2+.8*grain);
    vec3 spill=vec3(0.);
    if(abs(bed.y)<650.){
        vec3 N=normalize(vec3(.23*(flecks-.5),1.,.30*cos(phase)+.25*(grain-.5)));
        spill=boneLight(vec3(bed.x+eye.x,p.biome.w,bed.y),N,0.);
    }
    // Diffuse shadow beneath the carcass, softening out into the open plain.
    float s=min(1.19,p.settings.w/1490.);
    vec2 d=bed/s;
    float axis=(d.y+.12*d.x)/152.;
    float shadow=0.;
    if(bio.meta.w>.5 && abs(bed.y)<480.){
        shadow=.64*exp(-axis*axis)*(1.-smoothstep(405.,695.,abs(d.x)));
        float contact=.42*boneContact(q-vec2(0,3),bed.y)
                     +.26*boneContact(q-vec2(3,9),bed.y)
                     +.19*boneContact(q-vec2(-4,15),bed.y);
        shadow=mix(shadow,1.,contact);
    }
    vec3 col=(vec3(.0041,.0078,.010)+vec3(.068,.080,.084)*spill)*relief;
    col*=1.-shadow;
    col*=1.-.79*smoothstep(160.,480.,bed.y);
    return vec4(mix(col,vec3(.0014,.0034,.005),distant*.82),visibility);
}
// Henyey-Greenstein phase function normalized so isotropic average = 1.
float hgPhase(float cosTheta, float g){
    float g2 = g * g;
    float denom = max(0.05, 1.0 + g2 - 2.0 * g * cosTheta);
    return (1.0 - g2) / (denom * sqrt(denom));
}

// Uncorrelated hash offset per Z-slice for true isotropic 3D texture noise.
vec2 sliceOffset(float iz){
    vec2 h = fract(vec2(iz * 0.1031, iz * 0.1030) + vec2(0.137, 0.293));
    h += dot(h, h.yx + 33.33);
    return fract((h.x + h.y) * h.yx);
}

// True isotropic 3D smooth noise using the seamless 16-period 2D noiseField.
float noise3D(vec3 p){
    float iz = floor(p.z);
    float fz = fract(p.z);
    fz = fz * fz * (3.0 - 2.0 * fz);
    vec2 uvBase = p.xy * (1.0 / 16.0);
    float n0 = textureLod(noiseField, uvBase + sliceOffset(iz), 0.0).r;
    float n1 = textureLod(noiseField, uvBase + sliceOffset(iz + 1.0), 0.0).r;
    return mix(n0, n1, fz);
}

// Raymarch the 3D volumetric Whale Fall sediment field along the exact off-axis camera ray.
vec4 raymarchSediment(vec2 q, float zMinBand, float zMaxBand){
    const float SED_H = 130.0;
    const float SED_ZMIN = -200.0;
    const float SED_ZMAX = 320.0;
    const float SED_ZDEPTH = SED_ZMAX - SED_ZMIN;

    vec2 eye2 = vec2(0.5 * p.settings.w, p.biome.y);
    float eyeZ = p.biome.z;
    float bedY = p.biome.w;
    float dy = q.y - eye2.y;
    if(dy <= 1.0) discard;

    float tNear = 1.0 - zMaxBand / eyeZ;
    float tFar  = 1.0 - zMinBand / eyeZ;
    float tBed  = (bedY - eye2.y) / dy;
    float tTop  = (bedY - SED_H - eye2.y) / dy;
    tNear = max(tNear, max(0.05, tTop));
    tFar  = min(tFar, tBed);

    // Clip ray cleanly against X slab boundaries [0, width].
    float dx = q.x - eye2.x;
    if(abs(dx) > 1e-3){
        float tx0 = (0.0 - eye2.x) / dx;
        float tx1 = (p.settings.w - eye2.x) / dx;
        tNear = max(tNear, min(tx0, tx1));
        tFar  = min(tFar, max(tx0, tx1));
    }

    // Exact 3D occlusion against baked whale bones.
    if(bio.meta.w > 0.5){
        ivec2 px = ivec2(gl_FragCoord.xy);
        vec4 front = texelFetch(rockGeo, px, 0);
        if(front.w > 0.5 && front.z >= zMinBand)
            tFar = min(tFar, 1.0 - front.z / eyeZ);
        if(zMaxBand <= 0.5){
            float rear = texelFetch(rockBg, px, 0).x;
            if(rear < 0.0)
                tFar = min(tFar, 1.0 - (rear + 1.0) / eyeZ);
        }
    }
    if(tFar <= tNear + 1e-4) discard;

    vec3 rayOrg = vec3(eye2, eyeZ);
    vec3 rayVec = vec3(q - eye2, -eyeZ);
    float rayLenPerT = length(rayVec);
    vec3 rayDir = rayVec / rayLenPerT;
    // Y-up view direction for lighting and Henyey-Greenstein phase alignment.
    vec3 rayDirUp = vec3(rayDir.x, -rayDir.y, rayDir.z);

    int qual = int(bio.meta.y + 0.5);
    float targetDs = qual >= 2 ? 6.5 : qual == 1 ? 10.5 : 16.0;
    float spanWorld = (tFar - tNear) * rayLenPerT;
    int maxSteps = qual >= 2 ? 32 : qual == 1 ? 20 : 12;
    int steps = clamp(int(ceil(spanWorld / targetDs)), 4, maxSteps);
    float dt = (tFar - tNear) / float(steps);
    float ds = dt * rayLenPerT;

    // Stable interleaved gradient noise ray-start jitter avoids slicing without dark-water sparkle.
    float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    vec3 lSkyUp = normalize(vec3(-0.38, 1.0, 0.24));
    float skyPhase = mix(0.32, hgPhase(dot(rayDirUp, lSkyUp), 0.64), 0.62);
    int lightSteps = qual >= 2 ? 3 : qual == 1 ? 2 : 1;
    int nLights = int(bio.meta.x);
    float tAnim = p.screen.z;

    vec3 scattered = vec3(0.0);
    float transmittance = 1.0;

    for(int i = 0; i < steps; ++i){
        float t = tNear + (float(i) + jitter) * dt;
        vec3 pos = rayOrg + rayVec * t;
        vec3 uvw = vec3(pos.x / p.settings.w, (bedY - pos.y) / SED_H, (pos.z - SED_ZMIN) / SED_ZDEPTH);
        if(any(lessThan(uvw, vec3(0.0))) || any(greaterThan(uvw, vec3(1.0))))
            continue;

        vec4 sedSample = textureLod(sedimentField, uvw, 0.0);
        float rawDens = sedSample.w;
        if(rawDens < 0.004)
            continue;

        // True isotropic 3D velocity-warped wispy silt carve (zero 2D projection striping).
        vec3 warp = pos - sedSample.xyz * 0.14;
        const mat3 rotOct2 = mat3(
             0.80, -0.60,  0.00,
             0.36,  0.48, -0.80,
             0.48,  0.64,  0.60
        );
        float w1 = noise3D(warp * 0.036 + vec3(0.0, tAnim * 0.11, -tAnim * 0.07));
        float w2 = noise3D((rotOct2 * warp) * 0.078 + vec3(17.3, -tAnim * 0.18, tAnim * 0.12));
        float wisp = w1 * 0.62 + w2 * 0.38;
        // Erode outer margins more aggressively than dense cores so edges feather into wispy curls.
        float erode = mix(0.28, 0.04, clamp(rawDens * 1.15, 0.0, 1.0));
        float carve = smoothstep(erode, 0.78, wisp);
        float dens = min(rawDens, 1.25) * mix(0.20, 1.75, carve);
        // Smooth fade right at the seabed plane prevents a hard crease line.
        dens *= smoothstep(0.0, 2.5, bedY - pos.y);
        if(dens < 0.003)
            continue;

        // Coarse light march toward abyssal downwelling skylight for sculptural 3D self-shadowing.
        float optSky = 0.0;
        const float lDs = 12.0;
        for(int ls = 1; ls <= lightSteps; ++ls){
            vec3 lp = pos + vec3(lSkyUp.x, -lSkyUp.y, lSkyUp.z) * (float(ls) * lDs);
            vec3 lUvw = vec3(lp.x / p.settings.w, (bedY - lp.y) / SED_H, (lp.z - SED_ZMIN) / SED_ZDEPTH);
            if(lUvw.y >= 1.0) break;
            optSky += textureLod(sedimentField, clamp(lUvw, 0.0, 1.0), 0.0).w * lDs;
        }
        // Powder/silver-lining term brightens curled upper edges while undersides drop into deep shadow.
        float skyTrans = exp(-optSky * 0.055);
        float powder = 1.0 - 0.50 * exp(-dens * 3.8);
        float floorAO = mix(0.38, 1.0, smoothstep(0.0, 26.0, bedY - pos.y));
        vec3 ambLight = vec3(0.017, 0.034, 0.044) * (0.16 + 1.95 * skyTrans * skyPhase * powder) * floorAO;

        // Dynamic 3D bioluminescent scattering (Henyey-Greenstein forward glow + 1-tap shadow).
        vec3 bioScatter = vec3(0.0);
        for(int li = 0; li < nLights; ++li){
            vec4 L = bio.posRad[li];
            vec3 src = vec3(L.xy, bio.colInt[li].w);
            src.xy += (eye2 - src.xy) * (src.z / eyeZ);
            vec3 d = src - pos;
            float d2 = dot(d, d);
            float q2 = d2 / (L.z * L.z);
            if(q2 >= 1.0) continue;
            float invD = inversesqrt(max(16.0, d2));
            vec3 toLightUp = vec3(d.x, -d.y, d.z) * invD;
            float phase = mix(0.24, hgPhase(dot(rayDirUp, toLightUp), 0.72), 0.76);
            float atten = (1.0 - q2) * (1.0 - q2) / (0.052 + q2);
            float bioShadow = 1.0;
            if(qual >= 1 && d2 < 240.0 * 240.0){
                vec3 mp = pos + d * 0.35;
                vec3 mUvw = vec3(mp.x / p.settings.w, (bedY - mp.y) / SED_H, (mp.z - SED_ZMIN) / SED_ZDEPTH);
                if(all(greaterThanEqual(mUvw, vec3(0.0))) && all(lessThanEqual(mUvw, vec3(1.0)))){
                    float md = textureLod(sedimentField, mUvw, 0.0).w;
                    bioShadow = exp(-md * min(65.0, sqrt(d2) * 0.5) * 0.044);
                }
            }
            bioScatter += bio.colInt[li].rgb * (L.w * 0.165 * atten * phase * bioShadow);
        }

        // Abyssal water-tinted silt albedo: cool deep teal in shadowed hollows, pale mineral silt on lit crests.
        vec3 siltAlbedo = mix(vec3(0.24, 0.38, 0.44), vec3(0.58, 0.66, 0.62), smoothstep(0.05, 0.75, carve * skyTrans + rawDens * 0.35));
        vec3 inScatter = siltAlbedo * (ambLight + bioScatter);
        float distVis = exp(-0.0020 * max(0.0, 120.0 - pos.z));
        inScatter = mix(vec3(0.0016, 0.0038, 0.0052), inScatter, distVis);

        float stepTrans = exp(-dens * 0.042 * ds);
        scattered += transmittance * inScatter * (1.0 - stepTrans);
        transmittance *= stepTrans;
        if(transmittance < 0.18) break;
    }

    float alpha = 1.0 - transmittance;
    if(alpha < 0.002) discard;
    return vec4(scattered / alpha, alpha);
}

// Tiny crisp glinting sand grains launched ballistically from bed disturbances.
vec4 disturbedSilt(){
    float r2 = dot(uv, uv);
    if(r2 >= 1.0) discard;
    float core = 1.0 - smoothstep(0.10, 0.90, r2);
    float alpha = tint.r * core;
    if(alpha < 0.004) discard;
    float z = tint.b - 512.0;
    if(bio.meta.w > 0.5){
        ivec2 px = ivec2(gl_FragCoord.xy);
        vec4 front = texelFetch(rockGeo, px, 0);
        if(front.w > 0.5 && front.z > z) discard;
        if(z < 0.0){
            float rear = texelFetch(rockBg, px, 0).x;
            if(rear < 0.0 && rear + 1.0 > z) discard;
        }
    }
    vec2 q = plume.xy;
    vec2 eye = vec2(0.5 * p.settings.w, p.biome.y);
    vec3 pos = vec3(eye + (q - eye) * (1.0 - z / p.biome.z), z);
    // Faceted grain normal catches directional glints from bioluminescence and downwelling light.
    vec3 grainN = normalize(vec3(uv.x * 0.55, 0.76 - 0.35 * uv.y, 0.52));
    vec3 spill = boneLight(pos, grainN, 1.15);
    float coarse = tint.g;
    float glint = pow(max(0.0, 1.0 - r2), 2.4) * (0.45 + 1.25 * coarse);
    vec3 baseCol = mix(vec3(0.012, 0.020, 0.026), vec3(0.028, 0.039, 0.042), coarse);
    vec3 silt = baseCol + (vec3(0.068, 0.092, 0.098) + vec3(0.115, 0.140, 0.145) * glint) * spill;
    float distVis = exp(-0.0024 * max(0.0, 100.0 - z));
    silt = mix(vec3(0.0018, 0.0040, 0.0054), silt, distVis);
    return vec4(silt, alpha);
}
// Both the silt and the rocks lose warm light along the same path to the eye.
vec3 deepBedLight(vec3 ambient,vec3 spill,float relief,float z){
    float path=max(0.,110.-z)*.0018;
    vec3 transmission=exp(-vec3(1.55,1.22,.85)*path);
    vec3 fog=vec3(.00036,.00112,.0036);
    // Preserve the texture in bright pools under low bells.
    vec3 bounce=vec3(.126,.118,.15)*spill/(1.+.38*spill);
    vec3 col=(ambient+bounce)*relief;
    col*=1.-.52*smoothstep(180.,460.,z);
    return mix(fog,col,transmission)*p.settings.xyz;
}
// Biome 0: The Luminous Deep — off-axis receding 3D living abyssal seafloor.
// Smooth rippled silt basin opens across the center (foraging ground for shrimp & future crustaceans)
// flanked by fractured dark volcanic basalt shelves, dynamically lit by passing bioluminescent life.
vec4 deepSeabed(vec2 q){
    vec2 eye=vec2(.5*p.settings.w,p.biome.y);
    float dy=q.y-eye.y;
    if(dy<=1.) discard;
    float w=(p.biome.w-eye.y)/dy;
    vec2 bed=vec2((q.x-eye.x)*w,p.biome.z*(1.-w));
    float visibility=smoothstep(-1480.,-210.,bed.y);
    if(visibility<=0.) discard;
    float dunes=fastSmokeNoise(bed*vec2(.0017,.0028));
    float rolling=fastSmokeNoise(bed*vec2(.0042,.0082));
    float swell=fastSmokeNoise(bed*vec2(.012,.025));
    // Open central silt clearing widening gently toward the viewer; rocky basalt shelves on both flanks.
    float flank=smoothstep(260.,580.,abs(bed.x)+130.*(dunes-.5)-.16*bed.y);
    // Multi-scale sculpted abyssal silt ripples & micro-grain.
    float phase=.092*bed.y+.011*bed.x+rolling*9.2+swell*3.4+16.*dunes;
    float ripple=sin(phase+.44*sin(phase));
    float flecks=fastSmokeNoise(bed*.09);
    float grain=hash(floor(bed*.95));
    // Occasional smooth dark pebbles scattered lightly across the basin margins.
    vec3 peb=stoneCells(bed*vec2(.022,.026)+vec2(dunes*2.1,-rolling*1.7));
    float pebble=smoothstep(.24,.07,peb.x)*smoothstep(.54,.88,peb.z)*(.35+.65*flank);
    float siltRelief=.24+.48*rolling+.24*swell+.34*(dunes-.25)+.19*ripple*(.45+.55*swell)
                     +.18*(grain-.5)+.30*(flecks-.5)+.22*pebble;
    float relief=siltRelief;
    float crag=.5;
    float dustCover=0.;
    if(flank>0.){
        // Fractured dark abyssal basalt rock shelves on the left & right flanks,
        // softly dusted with drifting abyssal sediment (organic crags, not flat mud tiles).
        vec2 rockWarp=vec2(fastSmokeNoise(bed*.016+vec2(4.1,-2.3)),fastSmokeNoise(bed*.016+vec2(-3.7,6.2)))-.5;
        vec3 plates=stoneCells((bed+rockWarp*42.)*vec2(.0062,.0084)+vec2(rolling,swell)*1.6);
        crag=fastSmokeNoise(bed*.032+rockWarp*1.8);
        float fissure=(1.-smoothstep(.022,.11,plates.y-plates.x))*(.45+.55*crag);
        dustCover=smoothstep(.35,.82,dunes*.55+rolling*.45);
        float shelfRelief=(.30+.48*plates.z+.32*crag)*(1.-.46*fissure*(1.-.55*dustCover));
        relief=mix(siltRelief,mix(shelfRelief,siltRelief*.85,dustCover*.52),flank);
    }
    // Perturbed 3D surface normal catches both faint twilight downwelling and passing creature light.
    float rippleSlope=cos(phase)*(1.+.44*cos(phase))*(1.-.55*flank);
    float nx=.26*(flecks-.5)+.38*(crag-.5)*flank+.18*(dunes-.5);
    float nz=.32*rippleSlope+.22*(grain-.5)+.28*(rolling-.5);
    vec3 N=normalize(vec3(nx,1.,nz));
    vec3 spill=vec3(0.);
    if(bed.y>-1160.)
        spill=boneLight(vec3(bed.x+eye.x,p.biome.w,bed.y),N,.28)*smoothstep(-1160.,-780.,bed.y);
    // Faint ambient twilight gradient pooling softly across the open central basin.
    float bx=bed.x/640.;
    float basinGlow=exp(-(bx*bx))*smoothstep(-960.,180.,bed.y);
    vec3 siltBase=vec3(.0038,.0092,.0165)*(1.+.35*basinGlow);
    vec3 rockBase=vec3(.0026,.0060,.0115);
    vec3 albedo=mix(siltBase,rockBase,flank*(1.-.35*dustCover));
    // Subtle cool mineral sheen on basalt ridges and tiny luminous benthic specks in the silt.
    float sp0=max(0.,dot(N,normalize(vec3(-.22,.92,.32))));
    float sp2=sp0*sp0; float sp4=sp2*sp2; float sp8=sp4*sp4;
    float spec=sp8*sp8*(.25+.75*flank);
    vec3 ambient=albedo*(.85+.35*N.y)+vec3(.0020,.0050,.0088)*spec;
    return vec4(deepBedLight(ambient,spill,relief,bed.y),visibility);
}
// Biome 2: The Sulphur Spires — brooding, slow-drifting lower-level abyssal mist pooling
// across the rift valley floor, shrouding the bases of the distant volcanic ridges and softly
// blooming where passing bioluminescent creatures sweep low near the haze.
vec4 evalSpireMist(vec2 q,float mistZ,float depthBias){
    if(q.y<780.) return vec4(0.);

    float t=p.screen.z;
    float seed=p.biome.w;
    // Two slowly shearing, wispy abyssal mist strata (broad rolling valley banks + curling tendrils).
    vec2 pA=q*vec2(.0023,.0062)+vec2(-t*.019+seed*.17,t*.004);
    vec2 wVec=vec2(fastSmokeNoise(pA+vec2(3.4,-2.1)),fastSmokeNoise(pA+vec2(-4.7,5.3)))-.5;
    float bankA=fastSmokeNoise(pA*1.45+wVec*1.35);
    vec2 pB=q*vec2(.0055,.0135)+vec2(t*.031-seed*.23,-t*.008);
    float wispB=fastSmokeNoise(pB+wVec*1.75);
    float fineC=fastSmokeNoise(q*vec2(.014,.028)+vec2(-t*.045,t*.011)+wVec*1.1);

    // Undulating organic mist horizon that rolls softly between y ~ 865 and 975 before thickening
    // into dark brooding valley haze around y = 1020..1125 so distant spire feet dissolve into it.
    float topWave=sin(q.x*.0027+seed*.7+t*.055)*24.+cos(q.x*.0064-seed*.4-t*.038)*13.;
    float topY=928.+topWave+(bankA-.5)*84.+(wispB-.5)*42.;
    float vertical=smoothstep(topY-32.,1116.,q.y);
    if(vertical<=.002) return vec4(0.);

    float deepPocket=smoothstep(1018.,1124.,q.y);
    float wisps=smoothstep(.16,.88,bankA*.48+wispB*.38+fineC*.14);
    float density=clamp(vertical*(.28+.86*wisps)+deepPocket*.52*(.65+.35*bankA),0.,1.);
    float alpha=clamp(1.-exp(-2.35*pow(density,1.38)),0.,.95);
    if(alpha<.004) return vec4(0.);

    // Whisper-dark abyssal palette matched to smokePlume and abyssalWater: keeps the lower
    // valley brooding and ominous in dark intervals while still shrouding the spire bases.
    float crest=smoothstep(.24,.84,wispB*.58+fineC*.42)*(1.-deepPocket*.68);
    vec3 waterCol=abyssalWater(q);
    vec3 mistCrest=vec3(.00072,.00125,.00195);
    vec3 mistCore=vec3(.00016,.00030,.00052);
    vec3 baseCol=mix(waterCol*1.08,mix(mistCore,mistCrest,crest),smoothstep(0.,.60,vertical));
    // Deepen the very bottom pocket slightly so the lower edge feels bottomless rather than bright.
    baseCol*=mix(1.,.58,smoothstep(1045.,1125.,q.y));

    // Dynamic 3D bioluminescent volumetric scatter when fish, hunters, or squid pass near the mist,
    // calibrated to the same restrained scattering range as smokePlume.
    int nLights=int(bio.meta.x+.5);
    vec3 bioScat=vec3(0.);
    vec3 mistN=normalize(vec3(wVec.x*.75,-.55-.35*crest,-.45));
    for(int i=0;i<nLights&&i<16;i++){
        vec4 L=bio.posRad[i];
        float reach=L.z*1.38;
        vec3 toL=vec3(L.x-q.x,L.y-q.y,bio.colInt[i].w-mistZ);
        float d2=dot(toL,toL);
        if(d2>=reach*reach)continue;
        float dist=sqrt(d2);
        float uM=1.-dist/reach;
        float att=uM*uM*sqrt(sqrt(uM))*L.w;
        vec3 Ldir=toL/max(dist,1.);
        float fwd=.34+.66*max(dot(mistN,Ldir),0.);
        float cloudCatch=.32+.68*wisps+.22*fineC;
        bioScat+=bio.colInt[i].rgb*att*fwd*cloudCatch*.038;
    }
    vec3 bioTransmit=exp(-max(mistZ+68.,0.)*vec3(.0042,.0028,.0022));
    vec3 col=baseCol+(bioScat/(vec3(1.)+bioScat*22.))*bioTransmit;
    return vec4(col,alpha*(1.-depthBias));
}
vec4 spireMist(vec2 q){
    if(q.y<780.) return vec4(0.);
    if(bio.meta.w>.5 && texelFetch(rockGeo,ivec2(gl_FragCoord.xy),0).a>=.5)
        return vec4(0.);
    float mistZ=mix(255.,35.,smoothstep(880.,1110.,q.y));
    return evalSpireMist(q,mistZ,0.);
}
// Shader-matched 3D-lit foreground silt burrow lips & volcanic basalt hummocks
// anchored around Biome 0 benthic colonies. Shares deepSeabed's exact noise,
// dynamic creature lighting (boneLight), and horizon fog so bases bury seamlessly.
vec4 deepMound(vec2 q,vec2 local,vec3 params){
    float rockiness=params.r;
    float depth=params.g;
    float opacity=params.b;
    // Cheap geometric reject before touching any noise textures.
    float sideFade=rockiness>.5 ? (1.-smoothstep(.76,1.,abs(local.x)))
                                : (1.-smoothstep(.62,1.,abs(local.x)));
    float bottomFade=rockiness>.5 ? (1.-smoothstep(.12,.98,local.y))
                                  : (1.-smoothstep(.05,.96,local.y));
    float baseAlpha=sideFade*bottomFade*opacity;
    if(baseAlpha<.004) discard;

    vec2 eye=vec2(.5*p.settings.w,p.biome.y);
    float z=-540.+820.*depth;
    float w=1.-z/p.biome.z;
    vec2 bed=vec2((q.x-eye.x)*w,z+local.y*26.);
    float cragNoise=fastSmokeNoise(bed*.048+vec2(3.1,-5.7));

    float alpha=0.;
    vec3 N=vec3(0.,1.,0.);
    float relief=1.;
    vec3 albedo=vec3(.0038,.0092,.0165);
    float specAmt=.25;

    if(rockiness>.5){
        // Sculpted dark volcanic basalt hummock with organic craggy ridge & silt-dusted buried skirt.
        float arch=1.-local.x*local.x;
        float topEdge=-.92*pow(max(0.,arch),.62)*(.78+.36*cragNoise+.16*sin(local.x*5.2+bed.x*.03));
        float topMask=smoothstep(topEdge-.06,topEdge+.12,local.y);
        alpha=baseAlpha*topMask;
        if(alpha<.004) discard;
        // Defer remaining texture fetches until after discard!
        float rolling=fastSmokeNoise(bed*vec2(.0042,.0082));
        float swell=fastSmokeNoise(bed*vec2(.012,.025));
        float flecks=fastSmokeNoise(bed*.09);
        float grain=hash(floor(bed*.95));
        // Subtle 3D rock dome + craggy basalt facet normals.
        vec2 warp=vec2(cragNoise-.5,rolling-.5)*18.;
        vec3 cells=stoneCells((bed+warp)*vec2(.018,.024));
        float fissure=1.-smoothstep(.02,.10,cells.y-cells.x);
        float domeY=clamp((local.y-topEdge)/max(.15,.85-topEdge),0.,1.);
        float siltDust=smoothstep(.45,.95,domeY);
        N=normalize(vec3(local.x*.72+.45*(cragNoise-.5),max(.35,1.-.55*domeY)+.25*(cells.z-.5),
                         -.45+.65*domeY+.32*(flecks-.5)));
        float rockRel=(.26+.50*cells.z+.34*cragNoise)*(1.-.42*fissure);
        float siltRel=.26+.46*rolling+.24*swell+.28*(flecks-.5)+.16*(grain-.5);
        relief=mix(rockRel,siltRel,siltDust*.75);
        // Darken very bottom contact crease slightly while keeping upper basalt shoulder readable.
        relief*=mix(.74,1.12,1.-domeY*.65);
        albedo=mix(vec3(.0025,.0058,.0112),vec3(.0038,.0092,.0165),siltDust*.72);
        specAmt=.85*(1.-.6*siltDust);
    }else{
        // Soft foreground silt burrow lip / crescent sand ridge overlapping the bottom of stems.
        float crest=-.58*(1.-local.x*local.x)*(.86+.28*cragNoise);
        float topMask=smoothstep(crest-.14,crest+.22,local.y);
        alpha=baseAlpha*topMask;
        if(alpha<.004) discard;
        // Defer remaining texture fetches until after discard!
        float dunes=fastSmokeNoise(bed*vec2(.0017,.0028));
        float rolling=fastSmokeNoise(bed*vec2(.0042,.0082));
        float swell=fastSmokeNoise(bed*vec2(.012,.025));
        float flecks=fastSmokeNoise(bed*.09);
        float grain=hash(floor(bed*.95));
        float flank=smoothstep(260.,580.,abs(bed.x)+130.*(dunes-.5)-.16*z);
        float phase=.092*bed.y+.011*bed.x+rolling*9.2+swell*3.4+16.*dunes;
        float ripple=sin(phase+.44*sin(phase));
        relief=.24+.48*rolling+.24*swell+.34*(dunes-.25)+.19*ripple*(.45+.55*swell)
               +.18*(grain-.5)+.30*(flecks-.5);
        float lipShade=.88+.22*(1.-clamp((local.y-crest)/.9,0.,1.));
        relief*=lipShade;
        N=normalize(vec3(local.x*.40+.24*(flecks-.5),1.,-.26+.48*local.y+.22*(rolling-.5)));
        float bx=bed.x/640.;
        float basinGlow=exp(-(bx*bx))*smoothstep(-960.,180.,z);
        vec3 siltBase=vec3(.0038,.0092,.0165)*(1.+.35*basinGlow);
        vec3 rockBase=vec3(.0028,.0065,.0124);
        albedo=mix(siltBase,rockBase,flank*.55);
        specAmt=.30;
    }

    vec3 spill=vec3(0.);
    if(z>-940. && z<460.){
        float lift=max(0.,-local.y)*(rockiness>.5?18.:6.);
        spill=boneLight(vec3(bed.x+eye.x,p.biome.w-lift,z),N,.28);
    }
    float sp0=max(0.,dot(N,normalize(vec3(-.22,.92,.32))));
    float sp2=sp0*sp0; float sp4=sp2*sp2; float sp8=sp4*sp4;
    float spec=sp8*sp8*specAmt;
    vec3 ambient=albedo*(.85+.35*N.y)+vec3(.0020,.0050,.0088)*spec;
    return vec4(deepBedLight(ambient,spill,relief,z),alpha);
}
#include "kelp.glsl"
void main(){
    int activeBiome=BIOME_SPEC>=0?BIOME_SPEC:int(p.biome.x+.5);
    bool whaleFall=(activeBiome==6);
    bool useRockGbuf=HAS_ROCK_BAKE||(bio.meta.w>.5);
    // Light the shell with the same changing gaps in the canopy as the water.
    if(activeBiome==5 && tint.a>=0. && uv.x>1.5 && uv.x<2.5 && uv.y>256.){
        vec2 q=plume.xy/vec2(p.settings.w,1125.);
        float sun;
        vec3 water=kelpWater(q,p.screen.z,sun);
        float depth=.5+(uv.y-1024.)/1100.;
        vec3 transmission=exp(-vec3(4.2,2.7,3.5)*max(.0,.55-depth));
        // Keep dark scutes distinct in the clearing, with more veiling
        // light as the turtle recedes into the stands at either end.
        float haze=mix(.58,.19,smoothstep(.15,.38,depth));
        vec3 light=vec3(.56,.42,.22)*(1.5-q.y)+vec3(2.7,2.3,1.2)*sun/(1.+3.*sun);
        color=vec4(mix(haze*water,tint.rgb*light,transmission),1.);
        return;
    }
    // The seal stores coat reflectance in RGB and tank Z + 1024 in V.
    // Absorb warm tones first. Scatter the local shaft colour into the
    // line of sight without letting fish behind the seal show through.
    if(activeBiome==1 && tint.a>=0. && uv.x>1.5 && uv.x<2.5 && uv.y>256.){
        vec2 q=plume.xy/vec2(p.settings.w,1125.);
        vec4 water=vaultLight();
        float z=uv.y-1024.;
        float path=max(0.,470.-z)*.00092;
        vec3 transmission=exp(-vec3(3.6,2.35,1.85)*path);
        float light=.23+.71*exp(-1.6*max(0.,q.y))+1.65*water.a;
        color=vec4(mix(.78*water.rgb,tint.rgb*light,transmission),1.);
        return;
    }
    // The eelpout's body spans several depth layers. Compare the interpolated
    // tank Z of the skin with the nearest bone on this exact camera ray.
    if(whaleFall && tint.a>=0. && uv.x>1.5 && uv.x<2.5 && uv.y>256. && bio.meta.w>.5){
        float z=uv.y-512.;
        ivec2 px=ivec2(gl_FragCoord.xy);
        vec4 front=texelFetch(rockGeo,px,0);
        if(front.w>.5 && front.z>z) discard;
        if(z<0.){
            float rear=texelFetch(rockBg,px,0).x;
            if(rear<0. && rear+1.>z) discard;
        }
    }
    if(whaleFall && tint.a < -539.){
        if(tint.a < -690.) color=whaleSilt(uv);
        else color=vec4(shadeBone(tint.a > -542.5),1.);
        return;
    }
    if(tint.a>=0. && uv.x>1.5 && uv.x<2.5 && uv.y>46. && uv.y<50.){
        // Snook flank. Skin coordinates follow the spine through a turn.
        float s=(uv.x-1.6)*(239./.8);
        float y=(uv.y-48.)*40.;
        float back=y+1.5+2.2*sin(s*.014);
        float flank=smoothstep(53.,71.,s);
        float line=abs(back);
        float aa=clamp(fwidth(back)*.48,.25,2.);
        float stripe=1.-smoothstep(1.15-aa,1.15+aa,line);
        vec2 cell=vec2(s*.41,back*.53);
        float detail=1.-smoothstep(.35,1.4,length(fwidth(cell)));
        cell.x+=.5*mod(floor(cell.y),2.);
        float scale=hash(floor(cell));
        vec2 f=fract(cell)-.5;
        float rim=smoothstep(.26,.47,length(f+vec2(.18,0)));
        float grain=vnoise2(vec2(s,y)*.53);
        float mottling=vnoise2(vec2(.061*s,.13*y));
        float flecks=(.42-rim+scale)*detail;
        vec3 skin=tint.rgb*(.49+.48*mottling+.34*grain+.23*flank*flecks);
        float shade=vnoise2(plume.xy*.022+vec2(.19,-.12)*p.screen.z);
        skin*=.43+1.12*shade;
        skin*=1.-.86*flank*stripe;
        skin+=tint.rgb*vec3(.87,.95,.72)*flank*exp(-1.2*abs(back+2.2));
        // The cheek plate lifts at its rear edge with each breath.
        float breath=sin(p.screen.z*5.4);
        float gill=s-60.-breath+(y+1.)*(y+1.)*.036+.18*y;
        float cheek=smoothstep(25.,40.,s)*(1.-smoothstep(15.,23.,abs(y-2.)));
        skin*=1.-cheek*(.75*exp(-abs(gill)/1.6)+.44*exp(-abs(gill-3.)/5.));
        skin+=cheek*tint.rgb*(.72*exp(-abs(gill+2.4)/2.)+.3*exp(-abs(gill+11.)/3.));
        float jaw=y-(1.5+.009*s*s+.32*breath);
        float mouth=1.-smoothstep(29.,36.,s);
        skin*=1.-.94*mouth*exp(-abs(jaw)*1.18);
        skin+=tint.rgb*mouth*(.78*exp(-abs(jaw-2.3)*.72)+.55*exp(-abs(jaw+1.9)));
        skin+=vec3(.001,.003,.002);
        // Apply per-channel spectral water absorption & veiling AFTER the dark
        // lateral stripe, gill, and jaw markings so distant snook recede smoothly.
        if(plume.z>1.15){
            float d=clamp(plume.z-1.20,0.,1.);
            if(activeBiome==7){
                // Use the exact same distance haze curve and local sunlit water
                // colour as the mangrove roots so a distant snook matches roots
                // at the same depth instead of reading as a dark cutout.
                float vis=d<.3?(.03+.69*d):clamp(.32+(d-.34)*3.6,0.,1.);
                if(vis<.999){
                    vec3 water=vaultLight().rgb;
                    skin=mix(water,skin,vec3(vis*.95,vis,vis*vis));
                }
            }else if(activeBiome==0){
                float path=max(0.,.84-d);
                vec3 trans=exp(-vec3(3.3,2.15,1.7)*path);
                skin=mix(vec3(.008,.026,.052),skin,trans);
            }else if(activeBiome==1){
                float path=max(0.,.88-d);
                vec3 trans=exp(-vec3(3.5,1.85,1.18)*path);
                skin=mix(vec3(.008,.026,.052),skin,trans);
            }else if(activeBiome==6){
                float path=max(0.,.95-d);
                vec3 trans=exp(-vec3(2.65,1.80,1.35)*path);
                skin=mix(vec3(.0015,.0036,.0047),skin,trans);
            }
        }
        color=vec4(skin,tint.a);
        return;
    }
    if(activeBiome==7 && tint.a>=0. && uv.x>1.5 && uv.x<2.5){
        float u=(uv.x-2.)*2.5;
        vec4 mw=vaultLight();
        if(uv.y>55.){
            bool fast=bio.meta.y<1.5;
            float warp=fast?fastValNoise(vec2(u*3.,uv.y*.031)):vnoise2(vec2(u*3.,uv.y*.031));
            vec2 grain=vec2(u*24.+warp*2.,uv.y*.073);
            float bark=fast?(fastValNoise(grain)+.54*fastValNoise(grain*2.7))
                           :(vnoise2(grain)+.54*vnoise2(grain*2.7));
            float grit=fast?fastValNoise(plume.xy*.44):vnoise2(plume.xy*.44);
            float moss=(fast?fastValNoise(plume.xy*.031):vnoise2(plume.xy*.031))+.39*grit;
            float side=smoothstep(.40,.99,abs(u));
            float rim=smoothstep(.78,.99,abs(u)+.12*(bark-.8));
            float sun=.21+.23*(fast?fastValNoise(plume.xy*.013):vnoise2(plume.xy*.013))+1.64*mw.a;
            vec3 wood=tint.rgb*mix(vec3(1.),vec3(.62,1.33,.72),smoothstep(.65,.92,moss));
            wood*=.17+.25*bark*bark+.22*grit+side*.55+rim*1.75;
            wood*=.25+.7*sun*sun+.52*grit;
            float scar=smoothstep(.83,.98,fast?fastValNoise(plume.xy*vec2(.27,.68)):vnoise2(plume.xy*vec2(.27,.68)));
            float patchLight=fast?fastValNoise(plume.xy*.044+warp):vnoise2(plume.xy*.044+warp);
            float sunlit=smoothstep(.63,.89,.53*sun+.47*patchLight);
            wood+=tint.rgb*(scar*2.3*bark+sunlit*(.9+9.5*rim)*grit);
            wood+=vec3(.001,.003,.002)*smoothstep(.005,.017,tint.g);
            // Veil distant roots into the exact cached local water colour while keeping
            // their trunk solid opaque, so crossing roots and fish behind them
            // never show translucent overlap seams or bleed through solid timber.
            if(plume.z>.005 && plume.z<1.15){
                float d=clamp(plume.z-.01,0.,1.);
                float vis=d<.3?(.03+.69*d):clamp(.32+(d-.34)*3.6,0.,1.);
                if(vis<.999)
                    wood=mix(mw.rgb,wood,vis);
            }
            color=vec4(wood,tint.a);
            return;
        }
        if(uv.y< -1.5){
            float t=-uv.y-2.;
            float veins=abs(sin(25.*t-abs(u)*2.3));
            float spots=bio.meta.y<1.5?fastValNoise(vec2(u*4.,t*21.)):vnoise2(vec2(u*4.,t*21.));
            float rib=1.-smoothstep(.018,.06+fwidth(u)*.36,abs(u));
            float tone=.35+.51*spots+.16*veins+.22*u+.46*rib;
            tone*=mix(.78,.39,smoothstep(660.,850.,plume.y))+2.5*mw.a;
            color=vec4(tint.rgb*tone,tint.a*(1.-smoothstep(.82,.93,spots)));
            return;
        }
    }
    if(activeBiome==5){
        bool distant=tint.a<=-600.;
        if(distant || (tint.a<0. && tint.a>-400.)){
            float d=-tint.a-(distant?600.:1.);
            vec3 rock=substrate(uv,d);
            float moss=vnoise2(uv*.035)+.35*vnoise2(uv*.29);
            rock+=mix(vec3(.003,.011,.012),vec3(.045,.041,.009),smoothstep(.53,.96,moss))
                 *exp(-.029*d)*(.32+.68*vnoise2(uv*.73));
            if(distant)
                rock=mix(rock,vec3(.0008,.015,.018),.72);
            color=vec4(rock,1.);
            return;
        }
        // Leaf strips use the interval between glow UVs and line coverage.
        if(tint.a>=0. && uv.x>1.5 && uv.x<2.5 && uv.y<1.5){
            float u=(uv.x-1.6)*1.25,v=uv.y;
            float fold=sin(31.*u+v*2.2+p.screen.z*.75);
            float ribs=sin(117.*u-abs(v)*3.2);
            float edge=.88+.064*fold+.045*ribs;
            float aa=clamp(fwidth(v),.035,.65);
            float alpha=1.-smoothstep(edge-aa,edge+.05,abs(v));
            float midrib=1.-smoothstep(.01,.07+aa*.4,abs(v));
            float rim=smoothstep(.64,.94,abs(v));
            vec3 leaf=tint.rgb*(.82+.29*fold+.09*ribs+.18*v+.29*midrib);
            leaf+=tint.rgb*vec3(1.2,1.05,.61)*rim*.68;
            color=vec4(leaf,tint.a*alpha);
            return;
        }
    }
    if(whaleFall && tint.a<0.){
        if(tint.a < -520.){
            color=raymarchSediment(plume.xy,tint.r,tint.g);
            return;
        }
        if(tint.a < -500.){
            color=disturbedSilt();
            return;
        }
        vec4 ink=inkCloud(uv,clamp((-tint.a-400.)/90.,0.,1.),tint.r,tint.g);
        if(ink.a<.004)discard;
        color=ink;
        return;
    }
    vec3 rgb=tint.rgb;
    if(activeBiome==2){
        bool smokeLayer=tint.a<=-300. && tint.a>-400.;
        if(smokeLayer || plume.z>0.){
            // Foreground volcanic massif draws opaque on top of both smokeLayer and in-plume eels.
            if(useRockGbuf && texelFetch(rockGeo,ivec2(gl_FragCoord.xy),0).a>=.5)
                discard;
            vec4 sm=smokePlume(smokeLayer?uv:plume.xy,smokeLayer?clamp((-tint.a-300.)/10.,0.,1.):1.);
            if(smokeLayer){
                if(sm.a<.004)discard;
                color=vec4(sm.rgb*tint.rgb,sm.a);
                return;
            }
            // Transmit through only the part of the column nearer than the eel.
            // Keep mesh coverage intact so fins, eyes and glows share the same veil.
            rgb=mix(sm.rgb,rgb,pow(1.-sm.a,plume.z));
        }
    }
    if(!whaleFall && tint.a<0){
        float code=-tint.a;
        if(activeBiome==2 && tint.a<-750. && tint.a>-760.){
            vec4 mist=spireMist(uv);
            if(mist.a<.004)discard;
            color=mist;
            return;
        }
        if((activeBiome==2 || activeBiome==5 || activeBiome==7) && code<100.){color=vec4(substrate(uv,code-1.),1);return;}
        if(activeBiome==1 && code<200.){color=vec4(iceSheet(plume.xy,uv.x,uv.y),1);return;}
        if(activeBiome==2 && code<300.){
            vec4 rk=code>=255.?(useRockGbuf?shadeDistantSpireFromGBuffer(uv):raymarchDistantSpire(uv))
                              :(useRockGbuf?shadeMassifFromGBuffer(uv):raymarchMassif(uv));
            if(rk.a<.004)discard;
            color=rk;
            return;
        }
        if(code>=400. && code<500.){
            vec4 ink=inkCloud(uv,clamp((code-400.)/90.,0.,1.),tint.r,tint.g);
            if(ink.a<.004)discard;
            color=ink;
            return;
        }
        if(activeBiome==3 && code>514. && code<516.){
            color=grottoBubble();
            return;
        }
        if(activeBiome==3 && code>511. && code<513.){
            if(!useRockGbuf || texelFetch(rockGeo,ivec2(gl_FragCoord.xy),0).a<.5)discard;
            float shade=max(0.,1.-dot(uv,uv));
            // Keep contact shadows below the ambient light under the cave roof.
            color=vec4(.00015,.00035,.0006,tint.r*shade*shade);
            return;
        }
        if(activeBiome==3 && code<520.){
            vec4 gr=useRockGbuf?shadeGrottoFromGBuffer(uv,code<502.5):raymarchGrotto(uv,code<502.5);
            if(gr.a<.004)discard;
            color=gr;
            return;
        }
        if(activeBiome==4 && code<535.){
            if(code>529.){
                color=reefFoot(plume.xy,uv,tint.rgb);
                return;
            }
            vec4 rf=shadeReefFromGBuffer(uv,code<522.5);
            if(rf.a<.004)discard;
            color=rf;
            return;
        }
        if(activeBiome==0 && code>755.){
            color=deepMound(plume.xy,uv,tint.rgb);
            return;
        }
        if(activeBiome==0 && code>740.){
            color=deepSeabed(uv);
            return;
        }
    }
    float alpha=tint.a;
    if(activeBiome==0 && plume.z>.005 && plume.z<1.15 && uv.x>1.5){
        // The colony is rooted on a plane of constant Z. Invert perspective
        // at each frond so a passing light can travel from base to tip.
        float depth=plume.z-.01;
        float z=-540.+820.*depth;
        vec2 eye=vec2(p.settings.w*.5,p.biome.y);
        vec3 pos=vec3(eye+(plume.xy-eye)*(1.-z/p.biome.z),z);
        float height=smoothstep(0.,85.,p.biome.w-pos.y);
        vec3 spill=boneLight(pos,vec3(0.,.96,.28),.65);
        float tissue=smoothstep(.003,.055,max(rgb.g,rgb.b));
        vec3 response=(vec3(.32,.36,.52)+1.9*rgb)*smoothstep(-.18,.86,depth);
        rgb+=response*(.05+.38*height)*tissue*spill/(1.+.65*spill);
    }
    // Leave headroom around the encoded zero at -540. Interpolating the
    // transparent rims of the polyps can land a fraction above that value.
    if(activeBiome==4 && tint.a<=-535.){
        alpha=clamp(-540.-tint.a,0.,1.);
        vec4 rock=texelFetch(rockGeo,ivec2(gl_FragCoord.xy),0);
        vec2 xz=rock.a>.5?rock.xz+vec2(rock.y*.18,0.):plume.xy;
        float light=grottoCaustics(xz,p.screen.z*1.18);
        float pores=fastSmokeNoise(plume.xy*.46);
        float patches=fastSmokeNoise(plume.xy*.064);
        rgb*=.48+.42*pores+.29*patches+.52*light;
        if(uv.x>3.){
            // Shade the cylinder across its width, fading the highlight
            // on twigs narrower than a pixel.
            float radius=uv.x-3.;
            float side=clamp(uv.y/max(radius,.5),-1.,1.);
            float diffuse=sqrt(max(0.,1.-side*side));
            float ridge=max(0.,1.-abs(side+.32)*1.65);
            rgb*=mix(1.,.32+.69*diffuse+.50*ridge*ridge,smoothstep(.45,1.45,radius));
        }
    }
    if(uv.x<1.5){float r=dot(uv,uv);if(r>1)discard;alpha*=exp(-5*r)*(1-smoothstep(.6,1,r));}
    else if(uv.x>2.5){
        float halfCore=max(uv.x-3.,0.);
        alpha*=1.-smoothstep(max(0.,halfCore-.45),halfCore+.85,abs(uv.y));
    }
    else if(uv.y>20. && uv.y<44.){
        // Octopus mantle. Broad marbling and smaller chromatophore clusters
        // share the seamless noise field. Fade each scale before it aliases.
        vec2 q=vec2((uv.x-1.6)*14.,uv.y);
        float footprint=max(length(dFdx(q)),length(dFdy(q)));
        float marbling=fastSmokeNoise(q)-.5;
        float fleck=fastSmokeNoise(rotOct*q*3.3+marbling*.45);
        float marks=smoothstep(.61,.84,fleck)-.65*(1.-smoothstep(.18,.40,fleck));
        rgb*=1.+vec3(.56,.50,.43)*marbling*(1.-smoothstep(.28,.85,footprint))
                +vec3(.27,.24,.21)*marks*(1.-smoothstep(.10,.36,footprint));
    }
    if(activeBiome==7 && plume.z>1.15){
        // Veil the snook's fins, fin rays, and eye identically to its flank and
        // the mangrove roots at the same depth so no dark outline floats out of the haze.
        float d=clamp(plume.z-1.20,0.,1.);
        float vis=d<.3?(.03+.69*d):clamp(.32+(d-.34)*3.6,0.,1.);
        if(vis<.999){
            vec3 water=vaultLight().rgb;
            rgb=mix(water,rgb,vec3(vis*.95,vis,vis*vis));
        }
    }
    color=vec4(rgb,alpha);
}
