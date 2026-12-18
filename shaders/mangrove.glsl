// Value noise for small gaps in the leaf canopy and their projected shadows.
float canopyHash(vec2 v){
    vec3 h=fract(v.xyx*vec3(.1031,.1030,.0973));
    h+=dot(h,h.yzx+33.33);
    return fract((h.x+h.y)*h.z);
}
float canopyNoise(vec2 v){
    vec2 i=floor(v),f=fract(v);
    f=f*f*(3.-2.*f);
    return mix(mix(canopyHash(i),canopyHash(i+vec2(1,0)),f.x),
               mix(canopyHash(i+vec2(0,1)),canopyHash(i+1.),f.x),f.y);
}

float mangroveRays(vec2 q,float t,out float path,out float refract){
    float y=q.y;
    // The surface swell slews the fan. Smaller wavelets pull adjacent
    // slits apart and bring them back together as they cross the sun.
    float sun=p.biome.z+.09+.009*sin(.61*t)+.005*sin(1.27*t);
    path=q.x-sun+(.28+.031*sin(.71*t)+.018*sin(1.09*t))*y;
    float angle=path/(.39+y);
    refract=angle+.011*sin(angle*22.+1.45*t)+.006*sin(angle*49.-1.03*t);
    float n=canopyNoise(vec2(refract*12.+.29*sin(.86*t),t*.33));
    float slit=canopyNoise(vec2(refract*61.+.42*sin(1.34*t+angle*13.),t*.51));
    float lace=canopyNoise(vec2(refract*148.-.65*t,t*.63));
    return pow(.43*n+.39*slit+.18*lace,3.)*exp(-angle*angle*14.);
}

// Roots and litter receive the same moving sunlight as the bank beneath them.
float canopyLight(vec2 world){
    vec2 q=world/vec2(p.settings.w,1125.);
    float path,refract;
    return mangroveRays(q,p.screen.z,path,refract);
}
