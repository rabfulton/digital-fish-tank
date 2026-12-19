#version 450
#extension GL_GOOGLE_include_directive : require
layout(location=0) in vec2 uv;
layout(location=0) out vec4 color;
layout(set=0,binding=1) uniform BioLights {
    vec4 meta;       // x = light count, y = geometry quality (0/1/2), z = low smoke/lighting, w = rock G-buffer cached
    vec4 posRad[16];
    vec4 colInt[16];
} bio;
layout(set=0,binding=2) uniform sampler2D noiseField;
layout(set=0,binding=3) uniform sampler2D rockGeo;
layout(set=0,binding=6) uniform sampler2D rockBg;
layout(push_constant) uniform Params {vec4 screen;vec4 camera;vec4 settings;vec4 biome;} p;
layout(constant_id=0) const int BIOME_SPEC=-1;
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
// Exact analytical 2D Perlin noise + gradient (val, d/dx, d/dy) from the same 4 grad2 evaluations.
vec3 gnoiseD(vec2 q){
    vec2 i=floor(q),f=fract(q);
    vec2 u=f*f*f*(f*(f*6.-15.)+10.);
    vec2 du=30.*f*f*(f*(f-2.)+1.);
    vec2 ga=grad2(i+vec2(0,0));
    vec2 gb=grad2(i+vec2(1,0));
    vec2 gc=grad2(i+vec2(0,1));
    vec2 gd=grad2(i+vec2(1,1));
    float a=dot(ga,f-vec2(0,0));
    float b=dot(gb,f-vec2(1,0));
    float c=dot(gc,f-vec2(0,1));
    float d=dot(gd,f-vec2(1,1));
    float k0=a, k1=b-a, k2=c-a, k3=a-b-c+d;
    float val=.5+.5*(k0+k1*u.x+k2*u.y+k3*u.x*u.y);
    vec2 grad=.5*(ga+(gb-ga)*u.x+(gc-ga)*u.y+(ga-gb-gc+gd)*u.x*u.y
                  +du*vec2(k1+k3*u.y,k2+k3*u.x));
    return vec3(val,grad);
}
const mat2 rotOct=mat2(.80,.60,-.60,.80);
float fbm(vec2 q){
    if(bio.meta.y<.5){
        // Low quality preset: 2-octave pre-baked seamless noise texture (massive iGPU ALU/SFU win).
        float n0=texture(noiseField,q*(1./16.)).r;
        float n1=texture(noiseField,(rotOct*q*2.03+vec2(17.1,31.7))*(1./16.)).r;
        return .64*n0+.36*n1;
    }
    float v=0.,a=.54;
    for(int i=0;i<4;i++){
        v+=a*gnoise(q);
        q=rotOct*q*2.03+vec2(17.1,31.7);
        a*=.5;
    }
    return v;
}
// The projected surface gets very compressed near the horizon. Retire
// ripples as they approach a pixel, preserving the mean wave height.
// Returns (height, d/dx, d/dy) analytically in a single pass.
vec3 reefSwellD(vec2 q,float footprint){
    float v=0.,a=.54;
    vec2 g=vec2(0.);
    mat2 J=mat2(1.,0.,0.,1.);
    int maxOct=bio.meta.y<.5?2:4;
    for(int i=0;i<maxOct;i++){
        if(footprint>=.66)break;
        float weight=1.-smoothstep(.19,.66,footprint);
        vec3 n=gnoiseD(q);
        float aw=a*weight;
        v+=aw*(n.x-.5);
        g+=aw*(transpose(J)*n.yz);
        q=rotOct*q*2.03+vec2(17.1,31.7);
        J=(rotOct*2.03)*J;
        footprint*=2.03;
        a*=.5;
    }
    return vec3(.50625+v,g);
}
void reefWavesD(vec2 sp,float t,float footprint,float fine,out vec3 waves,out vec2 gradH){
    const vec3 weights=vec3(.54,.32,.14);
    const mat2 m2=mat2(.85,.45,-.45,.85);
    vec2 wv1=sp*vec2(1.15,1.55)+vec2(t*.22,-t*.34);
    vec2 wv2=(rotOct*sp)*vec2(2.35,1.95)+vec2(-t*.28,t*.24);
    vec2 wv3=sp*vec2(4.6,3.8)+vec2(t*.42,t*.36);
    vec3 s1=reefSwellD(wv1,footprint*1.55);
    vec3 s2=reefSwellD(wv2,footprint*2.35);
    vec3 s3=fine>0.?gnoiseD(wv3):vec3(.5,0.,0.);
    waves=vec3(s1.x,s2.x,mix(.5,s3.x,fine));
    gradH=s1.yz*weights.x+(transpose(m2)*s2.yz)*weights.y+(s3.yz*(1.8*fine))*weights.z;
}
#include "mangrove.glsl"
vec3 kelpWater(vec2 q,float t){
    float y=clamp(q.y,0.,1.);
    float sun=p.biome.z+.115+.012*sin(.13*t);
    float x=q.x-sun;
    // A submerged clearing beyond the nearer dark stands. Leave cool light
    // at mid-depth below the warm, translucent ceiling.
    float centre=q.x-.5+.05*sin(6.*y);
    float mist=canopyNoise(q*vec2(9.,4.)+vec2(.021*t,0.));
    float window=exp(-centre*centre*16.)*(.48+.76*mist);
    vec3 water=mix(vec3(.0003,.008,.008),vec3(.0002,.056,.013),window);
    water+=vec3(.0003,.092,.115)*window*exp(-24.*(y-.63)*(y-.63));
    water*=1.-.97*smoothstep(.52,.95,y);
    // A break in the roof projects narrow slits inside much larger shafts.
    // Noise in angular coordinates keeps them pointing at the same sun.
    float ray=(x+.27*y)/(.115+y);
    float a=ray+.021*sin(ray*7.+.29*t);
    float broad=canopyNoise(vec2(a*5.,t*.13));
    float slits=canopyNoise(vec2(a*26.,t*.21));
    float fine=canopyNoise(vec2(a*103.,t*.30));
    float shafts=.42*broad+.38*slits+.20*fine;
    float scatter=exp(-ray*ray*1.12-4.25*y);
    vec3 light=vec3(.004,.45,.21)*scatter*(.035+4.1*pow(shafts,4.));
    light+=vec3(.084,.51,.005)*exp(-15.*(x+.26)*(x+.26)-5.*y)*(.25+1.35*slits*slits);
    water+=light;
    if(y<.52){
        // Perspective compresses the underside of the canopy into the distance.
        // Break its outline with a second, finer layer of backlit blades.
        vec2 roof=vec2((q.x-.5)*15.,y*12.)/(1.18-y*1.3);
        roof.x+=.27*sin(q.x*11.+.37*t)+.09*sin(21.*y-.57*t);
        roof.y+=.13*sin(.41*t+q.x*18.);
        float lace=canopyNoise(roof*vec2(16.,17.)+vec2(0.,.16*t));
        roof.y+=.27*sin(roof.x*2.1+t*.28)+.16*sin(roof.x*3.2-.19*t);
        float clusters=canopyNoise(roof);
        float leaves=canopyNoise(roof*vec2(4.8,4.)+vec2(.08*t,0.));
        float hole=exp(-x*x*82.-5.*y);
        float veil=1.-smoothstep(.14,.52,y);
        float cover=.49*clusters+.28*leaves+.23*lace+.22-.23*hole-.89*y;
        float shade=smoothstep(.41,.56,cover)*veil;
        float edge=1.-smoothstep(.008,.10,abs(cover-.46));
        vec3 leaf=mix(vec3(.001,.008,.001),vec3(.065,.14,.001),pow(1.-leaves,3.));
        water=mix(water,leaf,shade*.96);
        float fleck=smoothstep(.48,.85,lace+.22*leaves);
        water+=vec3(1.1,1.28,.055)*edge*fleck*veil*exp(-3.2*y)*2.4;
        water+=vec3(.24,.88,.66)*hole*exp(-12.*y)*(1.-shade)*(.65+4.2*shafts);
        water+=vec3(2.9,3.4,2.7)*exp(-x*x*710.-y*25.);
    }
    // Forward scatter also crosses the shadowed underside of the roof.
    float ripple=.5+.5*sin(39.*a+.7*sin(a*14.+.36*t)+.33*t);
    float streak=.48*ripple*ripple+.84*slits+.35*fine;
    float lanes=smoothstep(.38,.9,broad)*.68+.32;
    float fan=lanes*pow(streak,3.)*exp(-ray*ray*.73-5.6*y);
    water+=mix(vec3(.15,.84,.046),vec3(.025,.86,1.),smoothstep(-.83,-.26,ray))*fan*1.48;
    return water*mix(vec3(1),p.settings.rgb,.13);
}
// Tannin absorbs the cooler light outside the channel. The broken reflection
// of foliage on the surface projects bands of sun down onto the mud flats.
vec3 mangroveWater(vec2 q,float t){
    float y=q.y, x=q.x-.53;
    float path,refract;
    float rays=mangroveRays(q,t,path,refract);
    float mist=canopyNoise(q*vec2(8.,5.)+vec2(.023*t,.006*t));
    float gap=exp(-x*x*14.)*(.75+.47*mist);
    vec3 water=vec3(.003,.011,.006)+mix(vec3(.041,.114,.031),vec3(.002,.051,.042),
        smoothstep(.09,.67,y))*gap;
    water+=vec3(.34,.32,.06)*exp(-path*path*26.-5.2*y);
    if(y<.31){
        vec2 roof=vec2(x*18.,y*21.)/(1.-y*2.4);
        float wave=canopyNoise(roof*vec2(1.6,3.7)+t*.12);
        roof+=vec2(.13*sin(t*.34+roof.x),.17*sin(t*.51+roof.x*2.5))+.42*wave;
        float broad=canopyNoise(roof);
        float leaves=canopyNoise(roof*vec2(4.,6.)-t*.053);
        float fine=canopyNoise(roof*vec2(14.,23.)+.21*wave);
        float glass=.39*broad+.34*leaves+.27*fine;
        float hole=exp(-path*path*104.);
        float shine=smoothstep(.64,.79,glass+.12*hole);
        vec3 canopy=mix(vec3(.001,.009,.004),vec3(.086,.16,.014),smoothstep(.35,.69,glass));
        canopy+=vec3(.88,1.,.48)*shine*(.51+2.5*hole);
        float veil=1.-smoothstep(.01,.29,y+.09*(glass-.5));
        water=mix(water,canopy,veil*.93);
        water+=vec3(1.6,1.25,.56)*hole*exp(-y*19.)*(.18+1.9*shine);
    }
    float bank=2.*x;
    float horizon=675.-122.*bank*bank+18.*sin(q.x*23.4);
    float level=y*1125.-horizon;
    if(level>0.){
        vec2 bed=vec2(x*p.settings.w,level*2.1)/(level*.0025+.46);
        float ripples=canopyNoise(bed*.019);
        float flecks=canopyNoise(bed*.123+2.*ripples);
        float grain=canopyNoise(bed*.61);
        float litter=canopyNoise(rotOct*bed*.006);
        // Project the same refracted slits down onto the mud. Only the
        // grain and relief stay fixed as the light crosses the bank.
        float dapple=canopyNoise(vec2(35.*refract,level*.023));
        float pool=rays*(.21+1.65*smoothstep(.28,.78,dapple));
        vec3 mud=mix(vec3(.0009,.0018,.001),vec3(.012,.008,.002),litter*litter);
        mud+=vec3(.063,.035,.006)*pool;
        mud*=.24+.56*flecks+.95*grain*grain;
        mud+=vec3(.13,.09,.019)*smoothstep(.72,.96,flecks)*grain*pool;
        water=mix(water,mud,smoothstep(0.,218.,level));
    }
    water+=vec3(1.,.86,.32)*rays*exp(-2.75*y)*1.08*(1.-.94*smoothstep(0.,234.,level));
    return water*mix(vec3(1.),p.settings.rgb,.14);
}
void main(){
    float t=p.screen.z;
    int biomeId=BIOME_SPEC>=0?BIOME_SPEC:int(p.biome.x+.5);
    vec2 world=p.camera.xy+(uv-.5)*p.camera.zw;
    vec2 q=world/vec2(p.settings.w,1125);
    float depth=clamp(q.y,0,1);
    float vignette=clamp(1-dot(uv-.5,uv-.5)*.85,.3,1);

    if(biomeId==8){
        // Look up through a moving skin of water, with the surface compressed
        // into the distance and refracted shafts spreading below the sun.
        float x=(q.x-.46)*p.settings.w/1800.;
        float a=x/(.33+depth);
        float fog=fbm(q*vec2(4.,3.)+vec2(.018*t,.014*t));
        float warp=.12*gnoise(vec2(9.*a,.16*t));
        float r=fbm(vec2(29.*(a+warp),.12*t));
        float fine=gnoise(vec2(128.*a+.92*t,.14*t));
        float rays=(.21+2.3*r*r+.43*fine)*exp(-3.1*a*a-4.7*depth);
        vec3 sea=vec3(.0003,.004,.032)+vec3(.001,.29,.56)*exp(-3.5*depth)*(.65+.59*fog);
        sea+=vec3(.087,.50,.58)*rays;
        float d=.28-depth;
        if(d>.012){
            vec2 sp=vec2(1.75*x,1.15)/d;
            vec3 waves;
            vec2 slope;
            reefWavesD(sp,t,length(sp)*p.camera.w/p.screen.y/1125./d,1.,waves,slope);
            float shimmer=clamp(.54+slope.y*.87+waves.y-waves.z,0.,1.);
            float fleck=pow(shimmer,6.);
            float sun=exp(-14.*x*x);
            vec3 surface=vec3(.001,.095,.18)+vec3(.015,.23,.3)*shimmer+
                         vec3(.36,.65,.71)*fleck+vec3(1.2,1.04,.79)*sun*(.24+2.*fleck);
            sea=mix(sea,surface,smoothstep(.08,.31,d+.025*fog));
        }
        sea+=vec3(1.35,1.49,1.28)*exp(-29.*x*x-16.*depth);
        color=vec4(sea*mix(vec3(1.),p.settings.rgb,.55)*vignette,1.);
        return;
    }
    if(biomeId==7){
        color=vec4(mangroveWater(q,t)*vignette,1.);
        return;
    }
    if(biomeId==6){
        float pressure=canopyNoise(q*vec2(7.,4.)+vec2(.013*t,-.009*t));
        float cloud=canopyNoise(q*vec2(19.,8.)-vec2(.019*t,.002*t));
        vec3 twilight=vec3(.0035,.008,.013)*exp(-depth*6.)*(.45+.65*pressure+.28*cloud);
        float haze=exp(-19.*(depth-.57)*(depth-.57))*(.22+.97*pressure+.51*cloud);
        vec3 water=vec3(.00013,.00032,.0005)+twilight+vec3(.0016,.0044,.0066)*haze;
        color=vec4(water*vignette,1.);
        return;
    }
    if(biomeId==5){
        color=vec4(kelpWater(q,t)*vignette,1.);
        return;
    }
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
        c+=vec3(.0011,.0095,.023)*haze*smoothstep(1.,.12,depth);

        // Volumetric sunlit shafts streaming specifically through the 3 polynya fissures in the ice ceiling.
        float poly[3]=float[3](p.biome.y,p.biome.z,p.biome.w);
        float beam=0.;
        float broadGlow=0.;
        float shaftDepthAtt=exp(-depth*2.25);
        float glowDepthAtt=exp(-depth*2.9);
        for(int i=0;i<3;i++){
            float px=poly[i];
            float tilt=(i==1?.07:i==0?.14:-.10)+.02*sin(t*.09+float(i)*2.1);
            float ray=q.x-px-q.y*tilt;
            float spread=(i==1?.0026:.0014)+q.y*(i==1?.015:.010);
            float shaft=exp(-ray*ray/spread)*shaftDepthAtt;
            float stria=.58+.42*sin(ray*68.+t*.42+float(i)*1.7)*(.6+.4*sin(ray*29.-t*.24));
            beam+=shaft*stria*(i==1?1.28:.96);
            broadGlow+=exp(-ray*ray/(spread*5.2))*glowDepthAtt;
        }
        if(beam>.001){
            float fineRipple=fbm(q*vec2(13.,9.)+vec2(-t*.038,t*.020));
            c+=vec3(.055,.268,.368)*beam*(.76+.24*fineRipple);
        }
        c+=vec3(.011,.068,.135)*broadGlow*(.8+.2*haze);

        // Glistening turquoise light bounce along the ice-water boundary.
        float iceBounce=exp(-depth*8.5);
        if(iceBounce>.001){
            float glisten=pow(max(0.,sin(q.x*42.+sin(q.y*18.+t*.45))+sin(q.x*67.-t*.34))*.5,3.5);
            c+=vec3(.042,.228,.318)*iceBounce*(.40+.60*glisten)*(.25+.75*clamp(broadGlow*1.8,0.,1.));
        }

        if(depth<.999){
            float caustic=pow(max(0.,sin(q.x*36.+sin(q.y*20.+t*.28))+sin(q.y*44.-q.x*15.-t*.32))*.5,6.5);
            c+=vec3(.003,.020,.038)*caustic*(.15+.85*beam)*smoothstep(1.,.22,depth);
        }

        vec3 polarTint=mix(vec3(1.),clamp(p.settings.xyz,vec3(.78),vec3(1.22)),.14);
        float polarVig=clamp(1.-dot((uv-vec2(.5,.34))*vec2(1.05,1.18),(uv-vec2(.5,.34))*vec2(1.05,1.18))*.96,.12,1.);
        color=vec4(c*polarTint*polarVig,1);
        return;
    }

    if(biomeId==2){
        // Cold twilight, with a slow band of suspended minerals behind the vents.
        vec3 topAbyss=vec3(.00086,.00206,.00370);
        vec3 midAbyss=vec3(.00020,.00049,.00085);
        vec3 botAbyss=vec3(.000012,.00003,.00006);
        vec3 c=mix(topAbyss,midAbyss,smoothstep(0.,.52,depth));
        c=mix(c,botAbyss,smoothstep(.42,.96,depth));
        float haze=canopyNoise(q*vec2(6.,4.)+vec2(t*.013,t*.008));
        // Let the mineral haze thin out above the foot of the chimneys.
        float veil=exp(-15.*(depth-.44)*(depth-.44))*(.38+.82*haze);
        c+=vec3(.00058,.00114,.00168)*veil;
        // Gentle lateral vignette only (never darkens the top relative to the bottom).
        float sideVig=clamp(1.-pow((uv.x-.5)*1.35,2.)*.45,.55,1.);
        vec3 hadalTint=mix(vec3(1.),clamp(p.settings.xyz,vec3(.78),vec3(1.22)),.12);
        color=vec4(c*hadalTint*sideVig,1);
        return;
    }

    if(biomeId==3){
        // The baked arch and foreground passes both overwrite water. Skip
        // the multi-octave surface and beam noise behind either solid layer.
        if(p.biome.w>.5 && all(greaterThan(q,vec2(0.))) && all(lessThan(q,vec2(1.)))
           && texelFetch(rockBg,ivec2(gl_FragCoord.xy),0).a!=0.){
            color=vec4(0.,0.,0.,1.);
            return;
        }
        // The Kraken's Lair: sunlit coastal sea-cave with a bright shimmering surface skylight oculus
        // overhead, radial crepuscular sunbeams fanning into wide open water, and deep indigo flank shadows.
        vec3 oculusSky=vec3(.135,.485,.615);
        vec3 midTurquoise=vec3(.009,.068,.125);
        vec3 deepCavern=vec3(.0016,.0145,.0345);
        vec3 abyssShadow=vec3(.0005,.0042,.0115);

        float centerDist=abs(q.x-.5)*2.;
        float oculusMask=exp(-pow(centerDist/.62,2.2));
        vec3 c=mix(midTurquoise,deepCavern,smoothstep(.12,.82,depth));
        c=mix(c,abyssShadow,smoothstep(.50,1.08,centerDist)*.78);
        c=mix(c,oculusSky,exp(-depth*6.2)*oculusMask*.92);

        // Shimmering Snell's-window water surface waves right at the top skylight oculus.
        if(depth<.26){
            float surfMask=exp(-depth*11.5)*oculusMask*(1.-smoothstep(.14,.26,depth));
            float w1=fbm(vec2(q.x*18.+t*.16,q.y*34.-t*.22));
            float w2=fbm(vec2(q.x*31.-t*.24,q.y*48.+t*.14));
            float sparkle=pow(clamp(w1*w2*2.2,0.,1.),2.8);
            c+=vec3(.19,.52,.58)*surfMask*(.30+.85*sparkle);
        }

        // Radial crepuscular sunbeams fanning downward from the skylight oculus into the open center!
        vec2 toSun=q-vec2(.51,-.09);
        float ang=atan(toSun.x,max(.02,toSun.y));
        float fanMask=exp(-pow(abs(ang)/.58,2.2))*(1.-smoothstep(.04,1.06,depth));
        float r1=.5+.5*sin(ang*26.+t*.32+sin(ang*11.-t*.18)*1.1);
        float r2=.5+.5*sin(ang*54.-t*.44+cos(ang*17.+t*.25)*.8);
        float shafts=pow(r1*.62+r2*.38,2.1)*fanMask*exp(-depth*1.45);
        float haze=fbm(q*vec2(4.2,3.4)+vec2(t*.012,-t*.008));
        c+=vec3(.048,.225,.285)*shafts*(.72+.28*haze);
        c+=vec3(.010,.056,.088)*fanMask*exp(-depth*2.1)*(.75+.25*haze);

        // Delicate underwater water-column caustic shimmer inside the sunlit center cone.
        float caust=pow(max(0.,sin(q.x*40.+sin(q.y*22.+t*.35))+sin(q.y*46.-q.x*16.-t*.38))*.5,6.);
        c+=vec3(.009,.042,.052)*caust*fanMask*(1.-smoothstep(.15,.98,depth));

        // Light from the open sea beyond the two archways.
        vec2 arch=vec2((abs(q.x-.50)-.127)*9.,(depth-.61)*3.6);
        c+=vec3(.002,.066,.079)*exp(-dot(arch,arch))*(.66+.34*haze);
        vec3 lairTint=mix(vec3(1.),clamp(p.settings.xyz,vec3(.82),vec3(1.18)),.12);
        float cavVig=clamp(1.-dot((uv-vec2(.5,.42))*vec2(1.02,1.08),(uv-vec2(.5,.42))*vec2(1.02,1.08))*.62,.32,1.);
        color=vec4(c*lairTint*cavVig,1);
        return;
    }

    if(biomeId==4){
        // Both baked reef layers draw opaque over the water; skip multi-octave water math behind them.
        // rock_bake.comp guarantees rockBg is empty above y=595 and rockGeo is empty above y=680.
        if(p.biome.w>.5 && world.y>=595. && all(greaterThan(q,vec2(0.))) && all(lessThan(q,vec2(1.)))){
            ivec2 px=ivec2(gl_FragCoord.xy);
            if((world.y>=680. && texelFetch(rockGeo,px,0).a>=.5)
               || texelFetch(rockBg,px,0).a>.001){
                color=vec4(0.,0.,0.,1.);
                return;
            }
        }
        // Gently undulating horizon line around top ~19.5% of screen height.
        float horizonWave=.007*sin(q.x*9.+t*.48)+.0035*cos(q.x*19.-t*.62);
        float surfH=.195+horizonWave;
        float gap=surfH-depth;
        float pixelHeight=fwidth(q.y);
        float surfContrast=0.;
        float surfHVal=0., surfDist=0., surfFootprint=0.;
        vec2 surfSp=vec2(0.);
        if(gap>.016){
            surfHVal=gap+.016;
            surfDist=.24/surfHVal;
            surfSp=vec2((q.x-.5)*surfDist*1.95,surfDist*1.12);
            surfFootprint=length(surfSp)*pixelHeight/surfHVal;
            surfContrast=(1.-smoothstep(1.38,7.25,surfDist))*(1.-smoothstep(.07,.27,surfFootprint));
        }

        vec3 c=vec3(0.);
        if(surfContrast<.999){
            // The Sunlit Reef (reef1/2/3.jpg): dramatic high-contrast liquid-mirror ocean surface
            // underside in the top ~20% over rich deep tropical cerulean-turquoise water.
            vec3 topAzure=vec3(.006,.115,.225);
            vec3 midCerulean=vec3(.003,.068,.168);
            vec3 lowReefBlue=vec3(.0015,.034,.096);
            float waterDepth=clamp((depth-.18)/.82,0.,1.);
            vec3 water=mix(topAzure,midCerulean,smoothstep(0.,.50,waterDepth));
            water=mix(water,lowReefBlue,smoothstep(.45,1.,waterDepth));

            float haze=fbm(q*vec2(4.2,3.4)+vec2(t*.016,-t*.009));
            water+=vec3(.002,.015,.026)*haze*(1.-waterDepth*.65);

            // Soft diagonal sunlit shafts streaming cleanly down from the rippling water surface!
            if(depth>.17){
                float shafts=0.;
                float depthAtt=exp(-waterDepth*1.95);
                for(int i=0;i<6;i++){
                    float fi=float(i);
                    float sx=.10+fi*.165+.024*sin(t*.18+fi*1.9);
                    float slant=.11+.02*sin(t*.12+fi*1.3);
                    float ray=q.x-sx-(depth-.15)*slant;
                    float spread=.0034+waterDepth*.018;
                    float s0=exp(-ray*ray/spread)*depthAtt;
                    float stria=.68+.32*sin(ray*38.+t*.52+fi*2.1);
                    shafts+=s0*stria;
                }
                water+=vec3(.012,.068,.098)*shafts*(.75+.25*haze)*smoothstep(.17,.30,depth);
            }

            // Delicate underwater caustic shimmer beneath the surface.
            if(depth>.18){
                float wCaust=pow(max(0.,sin(q.x*32.+sin(q.y*18.+t*.38))+sin(q.y*38.-q.x*14.-t*.34))*.5,5.5);
                water+=vec3(.005,.028,.038)*wCaust*exp(-waterDepth*2.4)*smoothstep(.18,.30,depth);
            }

            c=water;
            // Let the far surface dissolve into scattered blue light.
            c+=vec3(.004,.027,.042)*(1.-smoothstep(0.,.044,abs(gap)));
        }

        if(surfContrast>0.){
            float h=surfHVal;
            vec2 sp=surfSp;
            float footprint=surfFootprint;
            float fine=1.-smoothstep(.018,.086,footprint);

            const vec3 weights=vec3(.54,.32,.14);
            vec3 waves;
            vec2 gradH;
            reefWavesD(sp,t,footprint,fine,waves,gradH);
            float waveH=dot(waves,weights);
            vec3 wN=normalize(vec3(-gradH.x*2.1,-1.,-gradH.y*1.7));
            vec3 viewDir=normalize(vec3((q.x-.5)*1.25,-max(.08,h*2.8),1.));
            vec3 refl=reflect(viewDir,wN);

            // Rich, high-contrast liquid-mirror TIR reflecting dark teal troughs & warm bronze-copper corals (reef1.jpg!)
            float reefPattern=fbm(sp*vec2(1.1,.85)+refl.xz*1.9+vec2(2.4,5.1));
            float coralPatch=fbm(sp*vec2(2.4,1.6)-refl.xz*2.1+vec2(-6.1,3.3));
            vec3 deepTrough=vec3(.004,.024,.044);
            vec3 tealShadow=vec3(.008,.062,.094);
            vec3 warmBronze=vec3(.095,.052,.024);
            vec3 copperCoral=vec3(.165,.074,.032);
            vec3 tirCol=mix(deepTrough,tealShadow,smoothstep(.18,.52,waveH));
            tirCol=mix(tirCol,warmBronze,smoothstep(.34,.72,reefPattern)*(.45+.55*smoothstep(.25,.75,waves.x)));
            tirCol=mix(tirCol,copperCoral,smoothstep(.48,.82,coralPatch)*smoothstep(.35,.80,waveH)*.85);

            // Bright tropical cyan-blue Snell's window breaks where tilted wave facets face overhead sky!
            float tiltUp=dot(-wN,normalize(vec3(.10,1.,-.32)));
            float skyBreak=smoothstep(.64,.94,tiltUp+h*.65);
            vec3 skyCol=mix(vec3(.018,.145,.225),vec3(.14,.34,.42),smoothstep(.68,.95,skyBreak));

            // Sharp silvery-gold specular glints strictly on the crispest wave ridges (reef1.jpg!).
            vec3 surfCol=mix(tirCol,skyCol,skyBreak*.72);
            if(fine>0.){
                float spec=pow(max(0.,dot(refl,normalize(vec3(.08,-.52,.84)))),28.);
                float brightSpark=pow(max(0.,dot(-wN,normalize(vec3(-.14,.95,-.26)))),36.);
                surfCol+=vec3(.14,.22,.24)*spec*.78*fine;
                surfCol+=vec3(.42,.54,.58)*brightSpark*smoothstep(.02,.16,h)*.85*fine;
            }
            c=mix(c,surfCol,surfContrast);
        }

        // Subtle framing vignette keeps top HUD crisp while spotlighting the vibrant center reef.
        float reefVig=clamp(1.-dot((uv-vec2(.5,.48))*vec2(1.02,1.06),(uv-vec2(.5,.48))*vec2(1.02,1.06))*.48,.52,1.);
        color=vec4(c*reefVig,1);
        return;
    }

    // Biome 0: The Luminous Deep — deep twilight-to-midnight pelagic gradient & broad drifting abyssal veils.
    float twilight=exp(-depth*2.35);
    vec3 c=mix(vec3(.0003,.0011,.0030),vec3(.0036,.0125,.0265),twilight);
    float driftA=fbm(q*vec2(2.6,2.1)+vec2(t*.009,-t*.006));
    float driftB=fbm(q*vec2(4.8,3.4)+vec2(-t*.007,t*.005)+vec2(7.3,-4.1));
    float veil=smoothstep(.28,.82,driftA*.65+driftB*.35);
    c+=vec3(.0016,.0052,.0105)*veil*(.28+.72*twilight);
    // Broad, faint downwelling pelagic luminescence centered gently overhead (no narrow sunbeams or floor caustics).
    float canopy=exp(-pow((q.x-.52-.04*sin(t*.05))/.46,2.))*exp(-depth*1.85);
    c+=vec3(.0024,.0085,.0165)*canopy*(.55+.45*driftA);
    color=vec4(c*p.settings.xyz*vignette,1);
}
