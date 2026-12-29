// Value noise for small gaps in the leaf canopy and their projected shadows.
float canopyHash(vec2 v){
    vec3 h=fract(v.xyx*vec3(.1031,.1030,.0973));
    h+=dot(h,h.yzx+33.33);
    return fract((h.x+h.y)*h.z);
}
float canopyNoise(vec2 v){
    if(bio.meta.y<1.5) return clamp(texture(noiseField,v*(1./16.)).r*1.45-.225,0.,1.);
    vec2 i=floor(v),f=fract(v);
    f=f*f*(3.-2.*f);
    return mix(mix(canopyHash(i),canopyHash(i+vec2(1,0)),f.x),
               mix(canopyHash(i+vec2(0,1)),canopyHash(i+1.),f.x),f.y);
}

// Slow passing-cloud modulation (~3.5 min period): current intensity is the
// peak (1.0), cycling smoothly down to half intensity (0.50) and back up.
float mangroveSunBreath(float t){
    float wave=.5+.5*cos(t*.0295+.35*sin(t*.013));
    return .50+.50*wave;
}

float mangroveRays(vec2 q,float t,out float path,out float refract){
    float y=q.y;
    // The surface swell slews the fan. Smaller wavelets pull adjacent
    // slits apart and bring them back together as they cross the sun.
    float sun=p.biome.z+.09+.009*sin(.61*t)+.005*sin(1.27*t);
    path=q.x-sun+(.28+.031*sin(.71*t)+.018*sin(1.09*t))*y;
    float angle=path/(.39+y);
    float env=exp(-angle*angle*14.);
    if(env<.001){
        refract=angle;
        return 0.;
    }
    refract=angle+.011*sin(angle*22.+1.45*t)+.006*sin(angle*49.-1.03*t);
    float n=canopyNoise(vec2(refract*12.+.29*sin(.86*t),t*.33));
    float slit=canopyNoise(vec2(refract*61.+.42*sin(1.34*t+angle*13.),t*.51));
    float lace=canopyNoise(vec2(refract*148.-.65*t,t*.63));
    float w=.43*n+.39*slit+.18*lace;
    return w*w*w*env*mangroveSunBreath(t);
}

// Roots and litter receive the same moving sunlight as the bank beneath them.
float canopyLight(vec2 world){
    vec2 q=world/vec2(p.settings.w,1125.);
    float path,refract;
    return mangroveRays(q,p.screen.z,path,refract);
}

// Tannin absorbs the cooler light outside the channel. The broken reflection
// of foliage on the surface projects bands of sun down onto the mud flats.
vec3 mangroveWater(vec2 q,float t,out float raysOut){
    const mat2 mRot=mat2(.8,-.6,.6,.8);
    float y=q.y, x=q.x-.53;
    float path,refract;
    float rays=mangroveRays(q,t,path,refract);
    raysOut=rays;
    float sun=mangroveSunBreath(t);
    float mist=canopyNoise(q*vec2(8.,5.)+vec2(.023*t,.006*t));
    float gap=exp(-x*x*14.)*(.75+.47*mist);
    vec3 water=vec3(.003,.011,.006)+mix(vec3(.041,.114,.031),vec3(.002,.051,.042),
        smoothstep(.09,.67,y))*gap*mix(.78,1.,sun);
    water+=vec3(.34,.32,.06)*exp(-path*path*26.-5.2*y)*mix(.60,1.,sun);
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
        canopy+=vec3(.88,1.,.48)*shine*(.51+2.5*hole*mix(.55,1.,sun));
        float veil=1.-smoothstep(.01,.29,y+.09*(glass-.5));
        water=mix(water,canopy,veil*.93);
        water+=vec3(1.6,1.25,.56)*hole*exp(-y*19.)*(.18+1.9*shine)*mix(.55,1.,sun);
    }
    float bank=2.*x;
    float horizon=675.-122.*bank*bank+18.*sin(q.x*23.4);
    float level=y*1125.-horizon;
    if(level>0.){
        vec2 bed=vec2(x*p.settings.w,level*2.1)/(level*.0025+.46);
        float ripples=canopyNoise(bed*.019);
        float flecks=canopyNoise(bed*.123+2.*ripples);
        float grain=canopyNoise(bed*.61);
        float litter=canopyNoise(mRot*bed*.006);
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
