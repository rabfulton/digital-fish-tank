#version 450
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
layout(set=0,binding=1) uniform BioLights {
    vec4 meta;       // x = light count, y = geometry quality, z = low smoke/lighting, w = rock G-buffer cached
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
float fbm2(vec2 q){
    float v=.64*noise(q);
    q=rotOct*q*2.03+vec2(17.1,9.3);
    return v+.36*noise(q);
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
float ridged2(vec2 q){
    float n0=1.-abs(vnoise2(q)*2.-1.);
    vec2 q1=rotOct*q*2.12+vec2(13.7,-7.3);
    float n1=1.-abs(vnoise2(q1)*2.-1.);
    return n0*n0*.65+n1*n1*.35;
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
    float boundD=max(max(-325.-q.x,q.y-H*1.12),max(-76.-q.z,q.z-175.));
    if(boundD>42.)return boundD;

    // 1. Underlying 2D-heightfield volcanic mountain ridge rising organically from the lower-right abyss
    //    (6x cheaper than 3D noise since mountain elevation depends only on (x, z)).
    float rx=smoothstep(-280.,340.,q.x);
    float ridgeZ=abs(q.z-28.-sin(q.x*.009+seed)*22.);
    float zEnvelope=exp(-pow(max(ridgeZ-26.,0.)/125.,2.));
    float mtnNoise=ridged2(vec2(q.x*.0052+seed*.7,q.z*.0060-seed*.4));
    float mtnH=H*(.14+.62*mix(rx,sqrt(rx),.36))*(.56+.68*mtnNoise)*zEnvelope;
    // Slight climb toward the far-right canyon wall so the massif frames the right edge naturally.
    mtnH+=H*.30*smoothstep(140.,420.,q.x)*(.68+.45*mtnNoise)*zEnvelope;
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
vec3 massifNormal(vec3 q,float H,float seed){
    // 4-tap tetrahedron gradient on the 3D fractal SDF.
    const vec2 e=vec2(2.0,-2.0);
    vec3 n=normalize(
        e.xyy*sdMassif(q+e.xyy,H,seed)+
        e.yyx*sdMassif(q+e.yyx,H,seed)+
        e.yxy*sdMassif(q+e.yxy,H,seed)+
        e.xxx*sdMassif(q+e.xxx,H,seed));
    // Crisp micro-fractured basalt facets evaluated once at the surface hit point.
    vec3 fp=(q+vec3(seed*7.13,0.,seed*3.91))*.078;
    const float fe=.40;
    float n0=1.-abs(noise3(fp)*2.-1.);
    float c0=n0*n0;
    float nx=1.-abs(noise3(fp+vec3(fe,0,0))*2.-1.);
    float ny=1.-abs(noise3(fp+vec3(0,fe,0))*2.-1.);
    float nz=1.-abs(noise3(fp+vec3(0,0,fe))*2.-1.);
    vec3 micro=vec3(nx*nx-c0,ny*ny-c0,nz*nz-c0)/fe;
    return normalize(n-micro*.46);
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
// Keep the terraces readable between passing lights. The rim picks up
// the same cool veil as the open water behind the plume.
vec3 basaltAmbient(vec3 N,vec3 albedo,float ao,float height,float fresnel,float depthAtt){
    float sky=max(dot(N,normalize(vec3(-.25,.88,-.40))),0.);
    vec3 diffuse=albedo*vec3(.050,.077,.092)*(.18+.82*sky);
    vec3 rim=vec3(.0011,.0025,.0037)*fresnel;
    return (diffuse+rim)*ao*(.25+.75*height)*depthAtt;
}
vec4 shadeMassifFromGBuffer(vec2 world){
    ivec2 px=ivec2(gl_FragCoord.xy);
    vec4 geo=texelFetch(rockGeo,px,0);
    if(geo.a<.5)return vec4(0.);
    vec4 nAo=texelFetch(rockNorm,px,0);
    vec4 mat=texelFetch(rockMat,px,0);

    float cx=p.biome.y;
    float H=max(p.biome.z,200.);
    float seed=p.biome.w;
    int qual=int(bio.meta.y+.5);

    vec3 hitQ=geo.rgb;
    vec3 N=normalize(nAo.rgb);
    float ao=nAo.a;
    vec3 rockAlbedo=mat.rgb;
    float crevice=mat.a;

    vec3 eyeQ=vec3(p.camera.x-cx,1125.-p.camera.y,-1550.);
    vec3 V=normalize(eyeQ-hitQ);
    float depthAtt=exp(-max(hitQ.z+32.,0.)*.0068);
    float topFade=pow(clamp(hitQ.y/max(H,1.),0.,1.),1.4);
    float fresnel=pow(1.-max(dot(N,V),0.),3.4);

    vec3 col=basaltAmbient(N,rockAlbedo,ao,topFade,fresnel,depthAtt);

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
        float backRim=fresnel*pow(clamp(dot(-V,Ldir)*.5+.5,0.,1.),2.4)*smoothstep(-.15,.45,dot(N,Ldir)+.22);
        if(ndl<=.005&&backRim<=.02)continue;
        float sh=(bio.meta.z<.5&&att*ndl>.018&&qual>=1)?massifShadow(hitQ+N*5.0,Ldir,dist,H,seed,qual>=2?7:5):1.;
        vec3 Hvec=normalize(Ldir+V);
        float spec=pow(max(dot(N,Hvec),0.),38.)*sh*(.40+.60*crevice);
        float dirDiff=pow(ndl,1.25)*sh*ao*ao;
        bioAccum+=Lcol*att*depthAtt*(
            rockAlbedo*dirDiff*.76+
            vec3(.32,.42,.52)*spec*ao*.24+
            Lcol*backRim*(.35+.65*sh)*ao*.055
        );
    }
    col+=bioAccum/(vec3(1.)+bioAccum*18.);
    col*=tint.rgb*smoothstep(1135.,1025.,world.y);
    return vec4(col,1.);
}
vec4 raymarchMassif(vec2 world){
    float cx=p.biome.y;
    float H=max(p.biome.z,200.);
    float seed=p.biome.w;
    int qual=int(bio.meta.y+.5);
    // Tight screen-world early reject outside the massif's 3D silhouette envelope.
    if(world.x<cx-335.||world.y<1125.-H-65.)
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
    vec3 eyeQ=vec3(eyeW.x-cx,1125.-eyeW.y,eyeW.z);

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
    vec3 N=massifNormal(hitQ,H,seed);
    vec3 V=normalize(eyeQ-hitQ);
    float ao=massifAO(hitQ,N,H,seed,qual>=2?3:2);

    // 3D geological mineral variation (dark fractured volcanic basalt, wet slate, trace sulphur veins).
    vec3 sp=hitQ+vec3(seed*7.13,0.,seed*3.91);
    float strata=ridged3_2(sp*vec3(.025,.064,.025));
    float mineral=smoothstep(.62,.88,noise3(sp*vec3(.036,.022,.036)));
    float crevice=smoothstep(.20,.68,strata);
    vec3 rockAlbedo=vec3(.020,.027,.036)*(.38+.62*crevice);
    rockAlbedo+=vec3(.022,.030,.040)*smoothstep(.60,.86,strata)*.38;
    rockAlbedo+=vec3(.036,.019,.004)*mineral*.24;

    // 3D depth attenuation: rear ridges recede naturally into the dark abyssal water.
    float depthAtt=exp(-max(hitQ.z+32.,0.)*.0068);
    float topFade=pow(clamp(hitQ.y/max(H,1.),0.,1.),1.4);
    float fresnel=pow(1.-max(dot(N,V),0.),3.4);

    vec3 col=basaltAmbient(N,rockAlbedo,ao,topFade,fresnel,depthAtt);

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
        float sh=(bio.meta.z<.5&&att*ndl>.018&&qual>=1)?massifShadow(hitQ+N*5.0,Ldir,dist,H,seed,qual>=2?7:5):1.;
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
float fastSmokeNoise(vec2 q){
    return texture(noiseField,q*(1./16.)).r;
}
float plumeOpacity(float density,float layerFactor){
    // A denser column with feathered edges on both smoke quality settings.
    return .95*pow(density,1.62)*layerFactor;
}
vec4 smokePlume(vec2 world,float layerFactor){
    // Broad, large-featured, brooding near-black smoke dispersing wide across the upper-left abyss,
    // with very subtle, dark, low-dynamic-range bioluminescence sheen.
    float t=p.screen.z;
    vec2 wuv=world/vec2(max(1.,p.settings.w),1125.);
    if(wuv.x<0.||wuv.x>1.||wuv.y<0.||wuv.y>1.)
        return vec4(0.);

    // Safe L1-cached wide envelope pre-check (center + 4 diagonals + 4 cardinals at max warp+feather reach):
    // skips ALL FBM & lighting on ~60% empty screen pixels with zero diagonal edge clipping!
    vec4 simBase=texture(plumeField,wuv);
    vec2 envOff=vec2(.082,.092);
    float envD=max(simBase.z,
                   max(max(texture(plumeField,clamp(wuv+vec2(envOff.x,0.),vec2(.002),vec2(.998))).z,
                           texture(plumeField,clamp(wuv-vec2(envOff.x,0.),vec2(.002),vec2(.998))).z),
                       max(texture(plumeField,clamp(wuv+vec2(0.,envOff.y),vec2(.002),vec2(.998))).z,
                           texture(plumeField,clamp(wuv-vec2(0.,envOff.y),vec2(.002),vec2(.998))).z)));
    envD=max(envD,
             max(max(texture(plumeField,clamp(wuv+envOff*.85,vec2(.002),vec2(.998))).z,
                     texture(plumeField,clamp(wuv-envOff*.85,vec2(.002),vec2(.998))).z),
                 max(texture(plumeField,clamp(wuv+vec2(envOff.x,-envOff.y)*.85,vec2(.002),vec2(.998))).z,
                     texture(plumeField,clamp(wuv+vec2(-envOff.x,envOff.y)*.85,vec2(.002),vec2(.998))).z)));
    if(envD<.0015)
        return vec4(0.);

    float d,puffs,alpha;
    vec3 sNorm;
    if(bio.meta.z>.5){
        vec2 sp=world*.0078+vec2(t*.045,t*.13)-simBase.xy*1.6;
        vec2 warp=vec2(fastSmokeNoise(sp+vec2(4.2,-7.1)),fastSmokeNoise(sp+vec2(-13.4,11.8)))-.5;
        vec2 warpedUv=clamp(wuv+warp*.054,vec2(.002),vec2(.998));
        vec2 fe=vec2(.034,.044);
        float cDens=texture(plumeField,warpedUv).z;
        float crossDens=texture(plumeField,clamp(warpedUv+vec2(fe.x,0.),vec2(.002),vec2(.998))).z+
                        texture(plumeField,clamp(warpedUv-vec2(fe.x,0.),vec2(.002),vec2(.998))).z+
                        texture(plumeField,clamp(warpedUv+vec2(0.,fe.y),vec2(.002),vec2(.998))).z+
                        texture(plumeField,clamp(warpedUv-vec2(0.,fe.y),vec2(.002),vec2(.998))).z;
        float rawDens=cDens*.36+crossDens*.16;
        puffs=fastSmokeNoise(sp*1.25+warp*2.1);
        float cloudShape=.38+.9*puffs;
        d=smoothstep(.010,1.02,rawDens*cloudShape);
        alpha=plumeOpacity(d,layerFactor);
        if(alpha<.004) return vec4(0.);
        vec2 dxUv=clamp(warpedUv+vec2(.016,0.),vec2(.002),vec2(.998));
        vec2 dyUv=clamp(warpedUv+vec2(0.,.024),vec2(.002),vec2(.998));
        float dX=smoothstep(.015,.92,texture(plumeField,dxUv).z*cloudShape);
        float dY=smoothstep(.015,.92,texture(plumeField,dyUv).z*cloudShape);
        sNorm=normalize(vec3((d-dX)*2.4,(d-dY)*2.4,.52));

    }else{
        int qual=int(bio.meta.y+.5);
        // Larger spatial scale (0.0078) produces big, monumental sweeping clouds.
        vec2 sp=world*.0078+vec2(t*.045,t*.13)-simBase.xy*1.6;
        vec2 warp=vec2(fbm(sp+vec2(4.2,-7.1)),fbm(sp+vec2(-13.4,11.8)))-.5;
        vec2 fineWarp=qual>=1?vec2(fbm(sp*2.1+warp*2.0+vec2(0.,t*.07)),
                                   fbm(sp*2.1+warp*2.0+vec2(19.7,-8.3+t*.07)))-.5:vec2(0.);
        vec2 warpedUv=clamp(wuv+(warp*.054+fineWarp*.018),vec2(.002),vec2(.998));

        // Soft feathering of the fluid field (9-tap on High, fast 5-tap cross on Medium/Low).
        vec2 fe=vec2(.034,.044);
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
        // Ultra-feathered density ramp from misty tendrils to dark velvety core.
        d=smoothstep(.010,1.02,rawDens*cloudShape);
        // Apply the final discard threshold before evaluating normals and lighting.
        alpha=plumeOpacity(d,layerFactor);
        if(alpha<.004)
            return vec4(0.);

        // Broad 3D cloud normal for smooth velvety billowing depth.
        vec2 dxUv=clamp(warpedUv+vec2(.016,0.),vec2(.002),vec2(.998));
        vec2 dyUv=clamp(warpedUv+vec2(0.,.024),vec2(.002),vec2(.998));
        float dX=qual>=1?smoothstep(.015,.92,texture(plumeField,dxUv).z*(.42+.48*fbm3((sp+vec2(.22,0.))*1.25+warp*2.1)+.34*puffs+.12*detail))
                        :smoothstep(.015,.92,texture(plumeField,dxUv).z*cloudShape);
        float dY=qual>=1?smoothstep(.015,.92,texture(plumeField,dyUv).z*(.42+.48*fbm3((sp+vec2(0.,.22))*1.25+warp*2.1)+.34*puffs+.12*detail))
                        :smoothstep(.015,.92,texture(plumeField,dyUv).z*cloudShape);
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
    int biomeId=int(p.biome.x+.5);
    vec3 coreInk=biomeId==1?vec3(.0004,.0012,.0034):vec3(.0002,.0004,.0010);
    vec3 rimInk=biomeId==1?vec3(.007,.025,.052):vec3(.008,.015,.026);
    vec3 col=mix(rimInk,coreInk,smoothstep(.14,.76,d));
    float alpha=clamp(pow(d,1.55)*.88*(1.-smoothstep(.38,1.,ageNorm)),0.,.88);
    return vec4(col,alpha);
}
// --- Biome 3: The Kraken's Lair (3D raymarched sunlit rocky sea-cave, arches, nooks & caustics) ---
float sdCap2G(vec2 pt,vec2 a,vec2 b,float r){
    vec2 pa=pt-a,ba=b-a;
    float h=clamp(dot(pa,ba)/max(1e-4,dot(ba,ba)),0.,1.);
    return length(pa-ba*h)-r;
}
float smaxG(float a,float b,float k){return -smin(-a,-b,k);}
float grottoCrag2D(vec2 pt){
    // Exact mirror of C++ Simulation::grottoCrag2D: domain-warped aperiodic macro crags!
    float wx=sin(pt.y*.0071+1.3)*34.+cos(pt.x*.0053-.8)*26.;
    float wy=cos(pt.x*.0067+2.1)*34.+sin(pt.y*.0059+.5)*26.;
    vec2 q1=(pt+vec2(wx,wy))*.0105+vec2(1.4,2.7);
    float c1=abs(sin(q1.x*.91+q1.y*.41)+cos(q1.x*.37-q1.y*.93)*.82);
    vec2 q2=(pt+vec2(-wy*.5,wx*.5))*.0195+vec2(-3.1,1.9);
    float c2=abs(sin(q2.x*.63-q2.y*.78)+cos(q2.x*.79+q2.y*.61)*.76);
    return (c1-.90)*22.+(c2-.88)*9.;
}
float sdGrotto2D(vec2 pt,float W){
    float u=pt.x/max(1.,W);
    float floorLine=995.+28.*cos((u-.46)*6.283185)-22.*sin(u*9.5+.6)+12.*cos(u*19.);
    float d=floorLine-pt.y;
    d=smin(d,length(pt-vec2(.40*W,1022.))-52.,30.);
    d=smin(d,length(pt-vec2(.58*W,1006.))-46.,26.);
    d=smin(d,length(pt-vec2(.64*W,1028.))-42.,24.);

    d=smin(d,sdCap2G(pt,vec2(-65.,280.),vec2(.10*W,110.),116.),58.);
    d=smin(d,sdCap2G(pt,vec2(.06*W,95.),vec2(.26*W,-55.),112.),56.);
    d=smin(d,length(pt-vec2(.18*W,62.))-76.,38.);
    d=smin(d,sdCap2G(pt,vec2(1.065*W,245.),vec2(.91*W,85.),114.),58.);
    d=smin(d,sdCap2G(pt,vec2(.94*W,70.),vec2(.74*W,-65.),110.),56.);
    d=smin(d,length(pt-vec2(.83*W,55.))-74.,38.);

    float leftBluff=sdCap2G(pt,vec2(-55.,520.),vec2(.015*W,1025.),115.);
    leftBluff=smin(leftBluff,sdCap2G(pt,vec2(.02*W,645.),vec2(.155*W,705.),76.),40.);
    leftBluff=smin(leftBluff,sdCap2G(pt,vec2(.01*W,985.),vec2(.185*W,998.),60.),34.);
    float leftBoulder=smin(sdCap2G(pt,vec2(.260*W,1025.),vec2(.240*W,905.),54.),
                           length(pt-vec2(.222*W,955.))-44.,22.);
    d=smin(d,leftBluff,38.);
    d=smin(d,leftBoulder,26.);

    float rightCliff=sdCap2G(pt,vec2(1.045*W,415.),vec2(.98*W,1025.),122.);
    rightCliff=smin(rightCliff,sdCap2G(pt,vec2(.96*W,530.),vec2(.855*W,610.),76.),40.);
    rightCliff=smin(rightCliff,sdCap2G(pt,vec2(.84*W,980.),vec2(.99*W,995.),64.),34.);
    float rightStack=smin(sdCap2G(pt,vec2(.745*W,1025.),vec2(.768*W,825.),58.),
                          length(pt-vec2(.735*W,910.))-48.,24.);
    d=smin(d,rightCliff,38.);
    d=smin(d,rightStack,26.);

    float leftDen=sdCap2G(pt,vec2(.075*W,858.),vec2(.205*W,862.),70.);
    float rightAlcove=sdCap2G(pt,vec2(.815*W,795.),vec2(.925*W,765.),76.);
    float carve=min(leftDen,rightAlcove);
    d=smaxG(d,-carve,18.);

    d-=grottoCrag2D(pt);
    return d*.74;
}
float sdGrottoFgMacro(vec3 q,float W){
    // Lock front silhouette plane EXACTLY at z = 0 (extruding backward into z in [0, 128])
    // so there is ZERO perspective parallax offset between visible rock edges and C++ grottoSDF(xy)!
    float d2=sdGrotto2D(q.xy,W);
    float zHalf=64.+18.*smoothstep(760.,1020.,q.y);
    float dz=abs(q.z-zHalf)-zHalf;
    float bevel=14.;
    vec2 w=vec2(d2+bevel,dz+bevel);
    return min(max(w.x,w.y),0.)+length(max(w,0.))-bevel;
}
float sdGrottoFg(vec3 q,float W,float seed){
    float d=sdGrottoFgMacro(q,W);
    if(d>24.)return d-10.;
    vec3 sp=q+vec3(seed*5.3,0.,seed*3.7);
    // Aperiodic 3D value-noise rock relief (subtle on z~0 edge for pixel-exact leg contact,
    // deeper sculptural relief on recessed z > 10 rock faces — zero repeating weave!).
    float zDepth=smoothstep(0.,30.,q.z);
    float w=(noise3(sp*.009)-.5)*28.;
    vec3 qp=sp+vec3(w,-w*.5,w*.6);
    float crag=ridged3_2(qp*vec3(.011,.013,.011));
    float disp=(crag-.50)*(3.5+11.*zDepth);
    return d-disp;
}
float sdGrottoBg(vec3 q,float W,float seed){
    // Distant monumental jagged twin-arch sunken limestone bridge (kraken_lair2.jpg!):
    // Wild craggy silhouette — NO flat horizontal wall!
    float u=q.x/max(1.,W);
    float zArch=abs(q.z-215.);
    float hump1=175.*exp(-pow((u-.16)/.14,2.));
    float hump2=128.*exp(-pow((u-.49)/.10,2.));
    float hump3=145.*exp(-pow((u-.85)/.16,2.));
    float cragRidge=36.*sin(u*13.5+.8)+22.*cos(u*27.-1.2)+14.*sin(u*43.);
    float bridgeTop=535.-hump1-hump2-hump3+cragRidge;
    float bridgeBot=940.-26.*cos((u-.5)*6.283);
    float archBand=max(bridgeTop-q.y,q.y-bridgeBot);
    float d=max(archBand,zArch-56.);
    // Deep recessed background boulder slope receding into turquoise depth haze.
    float bgFloor=955.-28.*cos((u-.5)*6.283)+24.*sin(u*9.5)-(q.z-120.)*.26;
    d=smin(d,bgFloor-q.y,44.);
    // Carve TWO craggy asymmetric glowing underwater arch windows through the background bridge!
    float win1=sdCap2G(q.xy,vec2(.345*W,830.),vec2(.378*W,675.),138.);
    float win2=sdCap2G(q.xy,vec2(.650*W,840.),vec2(.622*W,705.),118.);
    float holes=min(win1,win2)+grottoCrag2D(q.xy*.85)*.55;
    d=smaxG(d,-holes,28.);
    // Keep the upper sunlit skylight completely open and expansive!
    float skyOpen=length((q.xy-vec2(.51*W,180.))*vec2(.44,1.02))-320.;
    d=smaxG(d,-skyOpen,48.);
    if(d<44.){
        vec3 sp=q+vec3(seed*4.1,0.,seed*2.9);
        float crag=ridged3_2(sp*vec3(.009,.011,.009));
        d-=(crag-.48)*32.;
    }
    return d;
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
        float caust=grottoCaustics(vec2(world.x,215.+world.y*.16),time);
        return vec4(bg.rgb+vec3(.17,.31,.24)*caust*cm*.28,1.);
    }
    vec4 geo=texelFetch(rockGeo,px,0);
    if(geo.a<.5)return vec4(0.);
    vec4 nAo=texelFetch(rockNorm,px,0);
    vec4 mat=texelFetch(rockMat,px,0);

    float W=max(1.,p.settings.w);
    int qual=int(bio.meta.y+.5);
    vec3 hitPos=geo.rgb;
    vec3 n=normalize(nAo.rgb);
    float ao=nAo.a;
    vec3 col=mat.rgb;
    float caustMask=mat.a;

    // Live animated liquid caustics dancing on upward-facing sunlit boulders & floor!
    float caust=grottoCaustics(hitPos.xz+vec2(hitPos.y*.16,0.),time);
    col+=vec3(.17,.31,.24)*caust*caustMask*.95;

    // Live dynamic directional bioluminescent bounce from glowing creatures inside shadowy nooks!
    if(qual>=1){
        int nLights=int(bio.meta.x+.5);
        vec3 bioSum=vec3(0.);
        for(int i=0;i<nLights&&i<10;i++){
            vec4 L=bio.posRad[i];
            vec3 Lcol=bio.colInt[i].rgb;
            vec3 toL=vec3(L.xy-hitPos.xy,bio.colInt[i].a-hitPos.z);
            float dist=length(toL);
            if(dist>=L.z)continue;
            float att=pow(1.-dist/L.z,2.4)*L.w;
            float diff=max(dot(n,toL/max(dist,1.)),0.);
            bioSum+=Lcol*att*diff*.14;
        }
        vec3 caveTint=mix(vec3(.028,.044,.048),vec3(.068,.078,.066),ao);
        col+=caveTint*bioSum*4.5;
    }

    float u=clamp(hitPos.x/W,0.,1.);
    float depthN=clamp(hitPos.y/1125.,0.,1.);
    float oculusZone=exp(-pow(abs(u-.50)/.52,2.2));
    vec3 waterFog=mix(vec3(.004,.032,.064),vec3(.014,.095,.148),oculusZone*smoothstep(.95,.10,depthN));
    float fogAmt=clamp(max(hitPos.z,0.)/260.*.28,0.,.26);
    col=mix(col,waterFog,fogAmt);
    vec3 darkStone=vec3(.007,.016,.025);
    col=mix(darkStone,col,.30+.70*ao);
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
    col+=vec3(.18,.28,.20)*caust*caustMask*.85;

    // Subtle tropical cerulean depth perspective toward the back of the foreground terrace.
    float fogAmt=clamp(max(hitPos.z-15.,0.)/240.*.32,0.,.30);
    vec3 reefFog=vec3(.004,.078,.172);
    col=mix(col,reefFog,fogAmt);
    // Rich dark reef-crevice shadows tucked beneath coral lobes and overhangs.
    vec3 creviceDark=vec3(.003,.011,.022);
    col=mix(creviceDark,col,.18+.82*ao);
    return vec4(col,1.);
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
            vec3 Lcol=bio.colInt[i].rgb;
            vec3 toL=vec3(L.xy-hitPos.xy,bio.colInt[i].a-hitPos.z);
            float dist=length(toL);
            if(dist>=L.z)continue;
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
    for(int i=0; i<int(bio.meta.x); ++i){
        vec4 L=bio.posRad[i];
        vec3 source=vec3(L.xy,bio.colInt[i].w);
        vec2 eye=vec2(p.settings.w*.5,p.biome.y);
        source.xy+=(eye-source.xy)*(source.z/p.biome.z);
        vec3 d=source-pos;
        float d2=dot(d,d);
        float q=d2/(L.z*L.z);
        if(q>=1.) continue;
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
// Small, dark sediment particles pick up only a trace of the passing light.
vec4 disturbedSilt(){
    float r2=dot(uv,uv);
    if(r2>=1.) discard;
    vec2 q=p.camera.xy+(gl_FragCoord.xy/vec2(textureSize(rockGeo,0))-.5)*p.camera.zw;
    vec2 eye=vec2(.5*p.settings.w,p.biome.y);
    float z=(tint.b-.43)*430.;
    vec3 pos=vec3(eye+(q-eye)*(1.-z/p.biome.z),z);
    vec3 spill=boneLight(pos,vec3(0.,.8,.6),.2);
    vec3 silt=vec3(.008,.012,.014)*(1.-.74*tint.g)+.028*spill;
    float alpha=tint.r*exp(-4.*r2)*(1.-smoothstep(.54,1.,r2));
    return vec4(silt,alpha);
}
// Specialize out the expensive terrain raymarchers for the two bone layers.
layout(constant_id=0) const bool whaleFall=false;
void main(){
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
    if(!whaleFall && p.biome.x==5.){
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
    bool smokeLayer=tint.a<=-300. && tint.a>-400.;
    if(!whaleFall && (smokeLayer || plume.z>0.)){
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
    if(!whaleFall && tint.a<0){
        float code=-tint.a;
        if(code<100.){color=vec4(substrate(uv,code-1.),1);return;}
        if(code<200.){color=vec4(iceSheet(uv,code-100.),1);return;}
        if(code<300.){
            vec4 rk=bio.meta.w>.5?shadeMassifFromGBuffer(uv):raymarchMassif(uv);
            if(rk.a<.004)discard;
            color=rk;
            return;
        }
        if(code<500.){
            vec4 ink=inkCloud(uv,clamp((code-400.)/90.,0.,1.),tint.r,tint.g);
            if(ink.a<.004)discard;
            color=ink;
            return;
        }
        if(code<520.){
            vec4 gr=bio.meta.w>.5?shadeGrottoFromGBuffer(uv,code<502.5):raymarchGrotto(uv,code<502.5);
            if(gr.a<.004)discard;
            color=gr;
            return;
        }
        if(code<540.){
            vec4 rf=shadeReefFromGBuffer(uv,code<522.5);
            if(rf.a<.004)discard;
            color=rf;
            return;
        }
    }
    float alpha=tint.a;
    if(uv.x<1.5){float r=dot(uv,uv);if(r>1)discard;alpha*=exp(-5*r)*(1-smoothstep(.6,1,r));}
    else if(uv.x>2.5){
        float halfCore=max(uv.x-3.,0.);
        alpha*=1.-smoothstep(max(0.,halfCore-.45),halfCore+.85,abs(uv.y));
    }
    color=vec4(rgb,alpha);
}
