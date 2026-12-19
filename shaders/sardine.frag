#version 450
layout(location=0) in vec3 skin;
layout(location=1) in vec3 normal;
layout(location=2) flat in vec4 light;
layout(location=3) flat in vec3 pigment;
layout(location=4) flat in vec3 viewDir;
layout(location=0) out vec4 color;
void main(){
    vec3 n=normalize(normal);
    vec3 sun=normalize(vec3(-.24,-1.,.17));
    float diffuse=max(0.,dot(n,sun));
    float reflection=max(0.,dot(n,normalize(sun+viewDir)));
    float glint=pow(reflection,22.)+.25*pow(reflection,5.);
    float x=skin.x, y=skin.z;
    float side=smoothstep(-.75,-.05,y);
    float lateral=1.-smoothstep(.025,.17,abs(y+.16));
    vec3 back=vec3(.002,.048,.095);
    vec3 flank=mix(back,pigment*vec3(.26,.63,.86),side);
    flank+=lateral*vec3(.27,.39,.43);
    float rim=1.-abs(dot(n,viewDir));
    float sunlit=light.x*(1.-.84*light.y);
    vec3 c=flank*(.022+sunlit*(.64+diffuse))+
           sunlit*(vec3(2.2,3.1,3.5)*glint+.15*rim*rim);
    // Gill plate, pectoral fin, gold iris and pupil in body coordinates.
    vec2 q=skin.xy;
    float gill=abs(x-.25+3.4*q.y*q.y);
    c*=.62+.38*smoothstep(.001,.014,gill);
    float fin=abs(q.y-.022+(x-.2)*.24);
    c*=1.-.53*(1.-smoothstep(.002,.014,fin))*smoothstep(.05,.15,x)*(1.-smoothstep(.205,.218,x));
    float d=length(q-vec2(.332,-.009));
    c=mix(c,vec3(1.,.85,.47)*(.03+sunlit),1.-smoothstep(.018,.026,d));
    c*=.02+.98*smoothstep(.011,.016,d);
    if(light.w>.5) c=vec3(.006,.036,.049)*(.3+sunlit);
    vec3 haze=vec3(.003,.152,.39)*exp(-light.z*2.45);
    c*=mix(vec3(1.),vec3(.14,.64,1.),smoothstep(.06,.82,light.y));
    c=mix(c,haze,.043+light.y*.83);
    color=vec4(c,light.w>.5?.81:1.);
}
