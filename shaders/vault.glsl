// Sample the water and the light shafts on the same camera ray for the
// backdrop and the seal. q is normalized tank position, screenUV is viewport position.
vec3 vaultWater(vec2 q,vec2 screenUV,float t,out float beam){
    float depth=clamp(q.y,0.,1.);
    // The Subglacial Vault: bottomless polar ocean fading from glistening sunlit turquoise
    // beneath the ice sheet down through royal cobalt into pitch midnight-blue abyss.
    vec3 deepFloor=vec3(.00005,.00025,.0016);
    vec3 lowerNavy=vec3(.0007,.0058,.0255);
    vec3 midCobalt=vec3(.0028,.0240,.0850);
    vec3 upperCyan=vec3(.0240,.1680,.2820);
    vec3 c=mix(upperCyan,midCobalt,smoothstep(0.,.38,depth));
    c=mix(c,lowerNavy,smoothstep(.34,.74,depth));
    c=mix(c,deepFloor,smoothstep(.68,1.,depth));

    bool fast=bio.meta.y<1.5;
    float haze=fast?softNoise(q*vec2(4.5,3.6)+vec2(t*.010,-t*.006))
                   :fbm(q*vec2(4.5,3.6)+vec2(t*.010,-t*.006));
    c+=vec3(.0011,.0095,.023)*haze*smoothstep(1.,.12,depth);

    // Volumetric sunlit shafts streaming specifically through the 3 polynya fissures in the ice ceiling.
    float poly[3]=float[3](p.biome.y,p.biome.z,p.biome.w);
    beam=0.;
    float broadGlow=0.;
    float shaftDepthAtt=exp(-depth*2.25);
    float glowDepthAtt=exp(-depth*2.9);
    for(int i=0;i<3;i++){
        float px=poly[i];
        float tilt=(i==1?.10:i==0?.24:-.18)+.018*sin(t*.09+float(i)*2.1);
        float ray=q.x-px-q.y*tilt;
        float spread=(i==1?.0026:.0014)+depth*(i==1?.015:.010);
        float shaft=exp(-ray*ray/spread)*shaftDepthAtt;
        // Project irregular gaps between floes along each shaft. The fine
        // structure spreads and softens as the rays penetrate the water.
        float opening=ray/(1.+depth*1.8);
        float bands=textureLod(noiseField,vec2(opening*6.8+.4*float(i),.005*t+.42),0.).r;
        float stria=.38+.52*smoothstep(.28,.72,bands)+.15*sin(opening*156.+t*.24);
        stria=mix(stria,.61,smoothstep(.18,.94,depth));
        beam+=shaft*stria*(i==1?1.28:.96);
        broadGlow+=exp(-ray*ray/(spread*5.2))*glowDepthAtt;
    }
    if(beam>.001){
        float fineRipple=fast?softNoise(q*vec2(13.,9.)+vec2(-t*.038,t*.020))
                             :fbm(q*vec2(13.,9.)+vec2(-t*.038,t*.020));
        c+=vec3(.055,.268,.368)*beam*(.76+.24*fineRipple);
    }
    c+=vec3(.011,.068,.135)*broadGlow*(.8+.2*haze);

    // Glistening turquoise light bounce along the ice-water boundary.
    float iceBounce=exp(-depth*8.5);
    if(iceBounce>.001){
        float g0=max(0.,sin(q.x*42.+sin(q.y*18.+t*.45))+sin(q.x*67.-t*.34))*.5;
        float glisten=g0*g0*g0*sqrt(g0);
        c+=vec3(.042,.228,.318)*iceBounce*(.40+.60*glisten)*(.25+.75*clamp(broadGlow*1.8,0.,1.));
    }

    if(depth<.999){
        float c0=max(0.,sin(q.x*36.+sin(q.y*20.+t*.28))+sin(q.y*44.-q.x*15.-t*.32))*.5;
        float c2=c0*c0;
        float c4=c2*c2;
        float caustic=c4*c2*sqrt(c0);
        c+=vec3(.003,.020,.038)*caustic*(.15+.85*beam)*smoothstep(1.,.22,depth);
    }

    vec3 polarTint=mix(vec3(1.),clamp(p.settings.xyz,vec3(.78),vec3(1.22)),.14);
    float polarVig=clamp(1.-dot((screenUV-vec2(.5,.34))*vec2(1.05,1.18),(screenUV-vec2(.5,.34))*vec2(1.05,1.18))*.96,.12,1.);
    return c*polarTint*polarVig;
}
