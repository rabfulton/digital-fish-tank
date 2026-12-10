#version 450
layout(location=0) in vec2 uv;
layout(location=1) in vec4 tint;
layout(location=0) out vec4 color;
layout(set=0,binding=0) uniform sampler2D plumeField;
layout(set=0,binding=1) uniform BioLights {
    vec4 meta;       // x = light count
    vec4 posRad[16]; // x,y = world pos, z = radius, w = intensity
    vec4 colInt[16]; // rgb = bioluminescent colour, w = 3D light Z depth
} bio;
layout(push_constant) uniform Params {vec4 screen;vec4 camera;vec4 settings;vec4 biome;} p;
float hash(vec2 q){q=fract(q*vec2(.1031,.11369));q+=dot(q,q.yx+19.19);return fract(q.x*q.y);}
vec2 grad2(vec2 cell){
    vec3 q=fract(vec3(cell.xyx)*vec3(.1031,.1030,.0973));
    q+=dot(q,q.yzx+33.33);
    float a=fract((q.x+q.y)*q.z)*6.2831853;
    return vec2(cos(a),sin(a));
}
float noise(vec2 q){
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
        v+=a*noise(q);
        q=rotOct*q*2.03+vec2(17.1,9.3);
        a*=.5;
    }
    return v;
}
vec3 stoneCells(vec2 q){
    vec2 cell=floor(q),f=fract(q);float first=8,second=8,identity=0;
    for(int y=-1;y<=1;y++)for(int x=-1;x<=1;x++){
        vec2 offset=vec2(x,y),id=cell+offset;
        vec2 centre=.12+.76*vec2(hash(id),hash(id+vec2(71,39)));
        float d=length(offset+centre-f);
        if(d<first){second=first;first=d;identity=hash(id+83);}
        else second=min(second,d);
    }
    return vec3(first,second,identity);
}
float relief(vec2 q){
    vec2 warp=vec2(noise(q*.013),noise(q*.017+43))*13;
    float broad=noise((q+warp)*.045);
    float layers=sin(q.y*.13+q.x*.021+noise(q*.02)*4);
    return broad*.8+noise(q*.19)*.18+layers*.08;
}
vec3 substrate(vec2 world,float depth){
    int biomeId=int(p.biome.x+.5);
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
vec3 iceSheet(vec2 world,float edgeDist){
    float t=p.screen.z;
    float nx=clamp(world.x/max(1.,p.settings.w),0.,1.);
    float poly[3]=float[3](p.biome.y,p.biome.z,p.biome.w);
    float polyGlow=0.;
    for(int i=0;i<3;i++){
        float d=(nx-poly[i])/(i==1?.14:.10);
        polyGlow=max(polyGlow,exp(-d*d));
    }
    vec2 warp=vec2(fbm(world*.012),fbm(world*.015+vec2(23.1,-14.7)))*26.;
    vec2 wp=world+warp;
    float broadShelf=fbm(wp*vec2(.014,.028));
    float strata=sin(wp.y*.065+broadShelf*4.5)*.5+.5;
    float scallop=fbm(wp*vec2(.032,.048));
    float fineIce=noise(wp*.18);
    float h=broadShelf*.55+scallop*.32+strata*.13;
    float texel=max(length(fwidth(world)),.05);
    vec3 normal=normalize(vec3(-dFdx(h)*9./texel,-dFdy(h)*9./texel,1.));

    float rimThin=exp(-edgeDist*.065);
    float midTrans=exp(-edgeDist*.018);
    float deepBody=smoothstep(8.,68.,edgeDist);
    vec3 darkIce=vec3(.0004,.0022,.0095);
    vec3 cobaltIce=vec3(.0032,.022,.064);
    vec3 cyanSSS=vec3(.042,.30,.46);
    vec3 fissureLight=vec3(.38,.94,1.0);

    float trans=clamp(midTrans*(.14+.98*polyGlow)+rimThin*(.30+.72*polyGlow),0.,1.35);
    vec3 col=mix(cobaltIce,darkIce,deepBody*(1.-.68*polyGlow));
    col=mix(col,cyanSSS,clamp(trans*.74,0.,1.));

    float diff=.34+.66*max(dot(normal,normalize(vec3(-.18,-.82,.54))),0.);
    col*=diff*(.76+.28*strata+.10*fineIce);

    float causticRip=.58+.42*sin(world.x*.058+t*.85+world.y*.032)*sin(world.x*.029-t*.52);
    col+=fissureLight*rimThin*(.10+1.15*polyGlow)*(.66+.34*causticRip);

    float streak=pow(max(0.,1.-abs(sin(wp.x*.024+wp.y*.018+broadShelf*3.))),9.);
    col+=cyanSSS*streak*.35*(.18+.82*midTrans)*(.22+.78*polyGlow);

    float spec=pow(max(dot(normal,normalize(vec3(0.,-.55,.85))),0.),26.);
    col+=vec3(.24,.72,.88)*spec*(.16+.84*rimThin)*(.30+.70*polyGlow);
    return col*tint.rgb;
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
float ridged3(vec3 q){
    float v=0.,a=.54;
    for(int i=0;i<3;i++){
        float n=1.-abs(noise3(q)*2.-1.);
        v+=n*n*a;
        q=rot3*q*2.08+vec3(13.7,-7.3,19.1);
        a*=.48;
    }
    return v;
}
float smin(float a,float b,float k){
    float h=clamp(.5+.5*(b-a)/k,0.,1.);
    return mix(b,a,h)-k*h*(1.-h);
}
float sdSpire(vec3 q,vec3 baseXZ,float h,float rBot,float rTop,vec2 lean){
    float fy=clamp(q.y/max(h,1.),0.,1.);
    vec2 centre=baseXZ.xz+lean*fy;
    // Stepped pagoda-like hydrothermal mineral flanges along the chimney shaft.
    float flange=sin(fy*21.+baseXZ.x*.041)*3.6*(1.-.4*fy)+sin(fy*9.-baseXZ.z*.05)*4.8*(1.-fy);
    float r=mix(rBot,rTop,pow(fy,.66))+flange;
    float dr=length(q.xz-centre)-r;
    float dy=max(-q.y,q.y-h);
    return length(max(vec2(dr,dy),0.))+min(max(dr,dy),0.);
}
float sdMassifMacro(vec3 q,float H,float seed){
    // 1. Underlying 3D fractal volcanic mountain ridge rising organically from the lower-right abyss
    //    (replaces any flat box/shelf with continuous stepped 3D volcanic topography extending off-screen right).
    float rx=smoothstep(-280.,340.,q.x);
    float ridgeZ=abs(q.z-28.-sin(q.x*.009+seed)*22.);
    float zEnvelope=exp(-pow(max(ridgeZ-26.,0.)/125.,2.));
    float mtnNoise=ridged3(vec3(q.x*.0048+seed*.7,0.,q.z*.0056-seed*.4));
    float mtnNoise2=ridged3(vec3(q.x*.0115-seed*.3,0.,q.z*.0125+seed*.6));
    float mtnH=H*(.14+.62*pow(rx,.82))*(.58+.52*mtnNoise+.22*mtnNoise2)*zEnvelope;
    // Slight climb toward the far-right canyon wall so the massif frames the right edge naturally.
    mtnH+=H*.30*smoothstep(140.,420.,q.x)*(.68+.45*mtnNoise)*zEnvelope;
    float d=(q.y-mtnH)*.62;
    // Keep the mountain bounded in Z so it sits as a dramatic 3D ridge in the tank rather than an infinite wall.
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

    // 3. Asymmetric jagged secondary volcanic peaks & lean basalt buttresses (no symmetric bulbs!).
    d=smin(d,sdSpire(q,vec3(215.,0.,-12.),H*.78,86.,18.,vec2(14.,-8.)),36.);
    d=smin(d,sdSpire(q,vec3(315.,0.,24.),H*.94,108.,22.,vec2(-10.,-6.)),40.);
    d=smin(d,sdSpire(q,vec3(-72.,0.,-24.),H*.46,44.,11.,vec2(-12.,8.)),22.);
    d=smin(d,sdSpire(q,vec3(48.,0.,-22.),H*.52,48.,12.,vec2(10.,8.)),24.);

    // 4. Recessed rear 3D cathedral crags looming deeper in the abyss behind the main towers.
    d=smin(d,sdSpire(q,vec3(32.,0.,82.),H*1.02,118.,26.,vec2(8.,0.)),44.);
    d=smin(d,sdSpire(q,vec3(-88.,0.,88.),H*.86,102.,22.,vec2(-8.,0.)),42.);
    return d;
}
float sdMassif(vec3 q,float H,float seed){
    float d=sdMassifMacro(q,H,seed);
    if(d>48.)return d-36.;
    vec3 sp=q+vec3(seed*7.13,0.,seed*3.91);
    // Low-frequency 3D geological warp for cleaved, asymmetric volcanic fractures.
    vec3 w=vec3(noise3(sp*.0085)-.5,noise3(sp*.0085+vec3(11.3,4.7,-6.2))-.5,noise3(sp*.0085+vec3(-5.1,17.4,8.9))-.5)*30.;
    vec3 qp=sp+w;
    // Sharp 3D ridged multifractal vertical basalt columns + stepped hydrothermal mineral shelves.
    float macroRidge=ridged3(qp*vec3(.0145,.0095,.0145));
    float cragShelf=ridged3(qp*vec3(.024,.048,.024));
    float disp=(macroRidge-.50)*34.+(cragShelf-.48)*12.;
    // Keep summit rims coherent right around the 4 vent craters so smoke rises cleanly from them.
    float tipMask=smoothstep(H+18.,H-34.,q.y);
    d-=disp*(.45+.55*tipMask);

    // Subtle hollowed volcanic vent craters at the 4 active summit orifices.
    vec3 v0=vec3(-14.,H,0.),v1=vec3(-135.,H*.76,16.),v2=vec3(108.,H*.86,10.),v3=vec3(-205.,H*.48,-14.);
    float crater=min(min(length((q-v0)*vec3(1.,.7,1.))-16.,length((q-v1)*vec3(1.,.7,1.))-13.),
                     min(length((q-v2)*vec3(1.,.7,1.))-14.,length((q-v3)*vec3(1.,.7,1.))-11.));
    d=max(d,-crater);
    return d;
}
vec3 massifNormal(vec3 q,float H,float seed){
    // 4-tap tetrahedron gradient on the 3D fractal SDF.
    const vec2 e=vec2(2.0,-2.0);
    vec3 n=normalize(
        e.xyy*sdMassif(q+e.xyy,H,seed)+
        e.yyx*sdMassif(q+e.yyx,H,seed)+
        e.yxy*sdMassif(q+e.yxy,H,seed)+
        e.xxx*sdMassif(q+e.xxx,H,seed));
    // Crisp micro-fractured basalt facets evaluated once at the surface hit point.
    vec3 fp=(q+vec3(seed*7.13,0.,seed*3.91))*.072;
    const float fe=.40;
    float c0=ridged3(fp);
    vec3 micro=vec3(ridged3(fp+vec3(fe,0,0))-c0,ridged3(fp+vec3(0,fe,0))-c0,ridged3(fp+vec3(0,0,fe))-c0)/fe;
    return normalize(n-micro*.42);
}
float massifAO(vec3 q,vec3 n,float H,float seed){
    float occ=0.,sca=1.;
    for(int i=1;i<=3;i++){
        float dist=8.+float(i)*14.;
        float d=sdMassif(q+n*dist,H,seed);
        occ+=(dist-d)*sca;
        sca*=.55;
    }
    return clamp(1.-occ*.025,.05,1.);
}
float massifShadow(vec3 ro,vec3 rd,float maxDist,float H,float seed){
    // Fast 7-step 3D raymarched soft shadow along the SDF toward a bioluminescent creature.
    float res=1.;
    float t=8.;
    float endT=min(maxDist-8.,280.);
    for(int i=0;i<7;i++){
        if(t>=endT)break;
        float h=sdMassif(ro+rd*t,H,seed);
        if(h<1.2)return .03;
        res=min(res,3.4*h/t);
        t+=clamp(h*.70,7.,44.);
    }
    return clamp(res,.03,1.);
}
vec4 raymarchMassif(vec2 world){
    float cx=p.biome.y;
    float H=max(p.biome.z,200.);
    float seed=p.biome.w;
    // Tight screen-world early reject outside the massif's 3D silhouette envelope.
    if(world.x<cx-360.||world.y<1125.-H-85.)
        return vec4(0.);

    // Perspective camera ray passing EXACTLY through (world.x, world.y, 0) on the z=0 tank plane,
    // giving genuine 3D parallax & perspective while keeping 3D summits locked to the 2D smoke vents.
    vec3 eyeW=vec3(p.camera.xy,-1550.);
    vec3 targetW=vec3(world.x,world.y,0.);
    vec3 rdW=normalize(targetW-eyeW);
    vec3 roW=targetW-rdW*(190./max(rdW.z,.1));

    // Transform into Y-up local massif coordinates q = (x - cx, 1125 - y, z).
    vec3 ro=vec3(roW.x-cx,1125.-roW.y,roW.z);
    vec3 rd=vec3(rdW.x,-rdW.y,rdW.z);
    vec3 eyeQ=vec3(eyeW.x-cx,1125.-eyeW.y,eyeW.z);

    float t=0.,tMax=450.;
    bool hit=false;
    for(int i=0;i<48;i++){
        vec3 q=ro+rd*t;
        float d=sdMassif(q,H,seed);
        if(d<1.0){hit=true;break;}
        t+=d*.54;
        if(t>tMax)break;
    }
    if(!hit)return vec4(0.);

    vec3 hitQ=ro+rd*t;
    vec3 N=massifNormal(hitQ,H,seed);
    vec3 V=normalize(eyeQ-hitQ);
    float ao=massifAO(hitQ,N,H,seed);

    // 3D geological mineral variation (dark fractured volcanic basalt, wet slate, trace sulphur veins).
    vec3 sp=hitQ+vec3(seed*7.13,0.,seed*3.91);
    float strata=ridged3(sp*vec3(.025,.064,.025));
    float mineral=smoothstep(.62,.88,noise3(sp*vec3(.036,.022,.036)));
    float crevice=smoothstep(.20,.68,strata);
    vec3 rockAlbedo=vec3(.020,.027,.036)*(.38+.62*crevice);
    rockAlbedo+=vec3(.022,.030,.040)*smoothstep(.60,.86,strata)*.38;
    rockAlbedo+=vec3(.036,.019,.004)*mineral*.24;

    // 3D depth attenuation: rear ridges recede naturally into the dark abyssal water.
    float depthAtt=exp(-max(hitQ.z+32.,0.)*.0068);
    float topFade=pow(clamp(hitQ.y/max(H,1.),0.,1.),1.4);
    float fresnel=pow(1.-max(dot(N,V),0.),3.4);

    // Whisper-dark obsidian ambient silhouette (nearly invisible until a creature illuminates it).
    float ambUp=max(dot(N,normalize(vec3(-.25,.88,-.40))),0.);
    vec3 col=vec3(.00004,.00009,.00018)*(.15+.85*ambUp)*ao*(.25+.75*topFade)*depthAtt;
    col+=vec3(.00024,.00058,.00120)*fresnel*ao*topFade*depthAtt;

    // True 3D directional bioluminescent lighting with 3D raymarched self-shadowing!
    vec3 bioAccum=vec3(0.);
    int nLights=int(bio.meta.x+.5);
    for(int i=0;i<nLights&&i<16;i++){
        vec4 L=bio.posRad[i];
        vec3 Lcol=bio.colInt[i].rgb;
        vec3 Lq=vec3(L.x-cx,1125.-L.y,bio.colInt[i].w);
        vec3 Lvec=Lq-hitQ;
        float dist=length(Lvec);
        if(dist>=L.z)continue;
        float att=pow(1.-dist/L.z,2.45)*L.w;
        vec3 Ldir=Lvec/max(dist,1.);
        float ndl=max(dot(N,Ldir),0.);
        // Grazing backlight rim when a creature swims behind a 3D spire silhouette.
        float backRim=fresnel*pow(clamp(dot(-V,Ldir)*.5+.5,0.,1.),2.4)*smoothstep(-.15,.45,dot(N,Ldir)+.22);
        if(ndl<=.005&&backRim<=.02)continue;
        float sh=ndl>.01?massifShadow(hitQ+N*4.5,Ldir,dist,H,seed):1.;
        vec3 Hvec=normalize(Ldir+V);
        float spec=pow(max(dot(N,Hvec),0.),38.)*sh*(.40+.60*crevice);
        // High-contrast directional response: faces turned toward the flash catch wet gleams, crevices stay obsidian.
        float dirDiff=pow(ndl,1.25)*sh*ao*ao;
        bioAccum+=Lcol*att*depthAtt*(
            rockAlbedo*dirDiff*.76+
            vec3(.32,.42,.52)*spec*ao*.24+
            Lcol*backRim*(.35+.65*sh)*ao*.055
        );
    }
    // Restrained soft compression keeps illumination subtle, moody, and low dynamic range.
    col+=bioAccum/(vec3(1.)+bioAccum*18.);
    // Fade rock colour smoothly into pitch black at the bottom edge while keeping alpha=1 to occlude background.
    col*=tint.rgb*smoothstep(1135.,1025.,world.y);
    return vec4(col,1.);
}
vec4 smokePlume(vec2 world,float layerFactor){
    // Broad, large-featured, brooding near-black smoke dispersing wide across the upper-left abyss,
    // with very subtle, dark, low-dynamic-range bioluminescence sheen.
    float t=p.screen.z;
    vec2 wuv=world/vec2(max(1.,p.settings.w),1125.);
    if(wuv.x<0.||wuv.x>1.||wuv.y<0.||wuv.y>1.)
        return vec4(0.);

    vec4 simBase=texture(plumeField,wuv);
    // Larger spatial scale (0.0078 vs 0.015) produces big, monumental sweeping clouds!
    vec2 sp=world*.0078+vec2(t*.045,t*.13)-simBase.xy*1.6;
    vec2 warp=vec2(fbm(sp+vec2(4.2,-7.1)),fbm(sp+vec2(-13.4,11.8)))-.5;
    vec2 fineWarp=vec2(fbm(sp*2.1+warp*2.0+vec2(0.,t*.07)),
                       fbm(sp*2.1+warp*2.0+vec2(19.7,-8.3+t*.07)))-.5;
    vec2 warpedUv=clamp(wuv+(warp*.054+fineWarp*.018),vec2(.002),vec2(.998));

    // Wide 9-tap soft feathering of the fluid field dissolves even the windward flank into misty wisps.
    vec2 fe = vec2(.034,.044);
    float rawDens = texture(plumeField,warpedUv).z * .28 +
                    (texture(plumeField,clamp(warpedUv+vec2(fe.x,0.),vec2(.002),vec2(.998))).z +
                     texture(plumeField,clamp(warpedUv-vec2(fe.x,0.),vec2(.002),vec2(.998))).z +
                     texture(plumeField,clamp(warpedUv+vec2(0.,fe.y),vec2(.002),vec2(.998))).z +
                     texture(plumeField,clamp(warpedUv-vec2(0.,fe.y),vec2(.002),vec2(.998))).z) * .11 +
                    (texture(plumeField,clamp(warpedUv+fe*.75,vec2(.002),vec2(.998))).z +
                     texture(plumeField,clamp(warpedUv-fe*.75,vec2(.002),vec2(.998))).z +
                     texture(plumeField,clamp(warpedUv+vec2(fe.x,-fe.y)*.75,vec2(.002),vec2(.998))).z +
                     texture(plumeField,clamp(warpedUv+vec2(-fe.x,fe.y)*.75,vec2(.002),vec2(.998))).z) * .07;
    if(rawDens<.008)
        return vec4(0.);

    float billow=fbm(sp*1.25+warp*2.1);
    float puffs=fbm(sp*2.45+warp*3.0+vec2(0.,t*.10));
    float detail=noise(sp*5.2+warp*3.4);
    float cloudShape=.32+.54*billow+.38*puffs+.12*detail;
    // Ultra-feathered density ramp from misty tendrils to dark velvety core.
    float d=smoothstep(.010,1.02,rawDens*cloudShape);
    if(d<.004)
        return vec4(0.);

    // Broad 3D cloud normal for subtle billowing depth.
    vec2 dxUv=clamp(warpedUv+vec2(.016,0.),vec2(.002),vec2(.998));
    vec2 dyUv=clamp(warpedUv+vec2(0.,.024),vec2(.002),vec2(.998));
    float dX=smoothstep(.015,.92,texture(plumeField,dxUv).z*(.42+.48*fbm((sp+vec2(.22,0.))*1.25+warp*2.1)+.34*puffs+.12*detail));
    float dY=smoothstep(.015,.92,texture(plumeField,dyUv).z*(.42+.48*fbm((sp+vec2(0.,.22))*1.25+warp*2.1)+.34*puffs+.12*detail));
    vec3 sNorm=normalize(vec3((d-dX)*2.4,(d-dY)*2.4,.52));

    // Very dark, brooding ink-charcoal smoke with whisper-subtle upper-twilight definition.
    float topTwilight=pow(clamp(1.-wuv.y,0.,1.),1.5);
    float thickness=smoothstep(.15,.72,d);
    float upLight=clamp(dot(sNorm,normalize(vec3(-.25,-.92,.30))),0.,1.);
    vec3 deepShadow=vec3(.00005,.00009,.00018);
    vec3 midSmoke=vec3(.00060,.00115,.00210)*(.30+.70*topTwilight);
    vec3 litRidge=vec3(.0021,.0040,.0068)*(.25+.75*topTwilight);
    vec3 smokeCol=mix(deepShadow,midSmoke,smoothstep(.08,.72,upLight*.65+.35*puffs));
    smokeCol=mix(smokeCol,litRidge,smoothstep(.58,1.,upLight)*thickness*.60);

    // Subtle, heavily compressed bioluminescence internal glow — dark and atmospheric, never bright!
    vec3 bioScat=vec3(0.);
    int nLights=int(bio.meta.x+.5);
    for(int i=0;i<nLights&&i<16;i++){
        vec4 L=bio.posRad[i];
        vec3 Lcol=bio.colInt[i].rgb;
        vec3 toL=vec3(L.xy-world,62.);
        float dist=length(toL);
        float rad=L.z*1.05;
        if(dist>=rad)continue;
        float att=pow(1.-dist/rad,2.4)*L.w;
        vec3 Ldir=toL/max(dist,1.);
        float scatter=.16+.84*max(dot(sNorm,Ldir),0.);
        bioScat+=Lcol*att*scatter*.026*(.35+.65*puffs);
    }
    smokeCol+=bioScat/(vec3(1.)+bioScat*26.);

    // Power-curved alpha keeps outer cloud edges velvety, wispy, and completely seamless.
    float alpha=clamp(pow(d,1.85)*.88*layerFactor,0.,.90);
    return vec4(smokeCol*tint.rgb,alpha);
}
void main(){
    if(tint.a<0){
        float code=-tint.a;
        if(code<100.){color=vec4(substrate(uv,code-1.),1);return;}
        if(code<200.){color=vec4(iceSheet(uv,code-100.),1);return;}
        if(code<300.){
            vec4 rk=raymarchMassif(uv);
            if(rk.a<.004)discard;
            color=rk;
            return;
        }
        if(code<400.){
            vec4 sm=smokePlume(uv,clamp((code-300.)/10.,0.,1.));
            if(sm.a<.004)discard;
            color=sm;
            return;
        }
    }
    float alpha=tint.a;
    if(uv.x<1.5){float r=dot(uv,uv);if(r>1)discard;alpha*=exp(-5*r)*(1-smoothstep(.6,1,r));}
    else if(uv.x>2.5){alpha*=1-smoothstep(.2,1,abs(uv.y));}
    color=vec4(tint.rgb,alpha);
}
