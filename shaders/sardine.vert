#version 450
layout(location=0) in vec4 positionSize;
layout(location=1) in vec4 headingBeat;
layout(location=2) in vec4 tintDensity;
layout(push_constant) uniform Params {vec4 screen;vec4 camera;vec4 settings;vec4 biome;} p;
layout(location=0) out vec3 skin;
layout(location=1) out vec3 normal;
layout(location=2) flat out vec4 light;
layout(location=3) flat out vec3 pigment;
layout(location=4) flat out vec3 viewDir;

// Longitudinal stations from peduncle to snout, with ventral and lateral radii.
const vec3 stations[9]=vec3[](
    vec3(-.363,.011,.008),vec3(-.29,.022,.014),vec3(-.18,.048,.026),
    vec3(-.03,.073,.041),vec3(.13,.082,.046),vec3(.254,.068,.041),
    vec3(.344,.046,.031),vec3(.40,.022,.016),vec3(.432,0.,0.));
const vec2 fins[12]=vec2[](
    vec2(-.331,.006),vec2(-.562,.109),vec2(-.441,0.),
    vec2(-.331,-.006),vec2(-.562,-.109),vec2(-.441,0.),
    vec2(.071,-.065),vec2(-.052,-.132),vec2(-.07,-.057),
    vec2(-.125,.043),vec2(-.23,.073),vec2(-.244,.025));
void main(){
    vec3 centre=positionSize.xyz;
    vec3 axis=headingBeat.xyz;
    float t=p.screen.z;
    float beat=headingBeat.w;
    // Banks run along a turning wave. Preserve the small variation between flanks.
    float wave=sin(dot(centre,vec3(.008,.012,.006))-.91*t+1.4*axis.z);
    float bank=.51*wave+.49*axis.y+.12*sin(.049*centre.x+.03*centre.z)+.06*sin(beat);
    vec3 lateral=normalize(cross(axis,vec3(.001,1.,0.)));
    vec3 down=cross(lateral,axis);
    mat3 frame=mat3(axis,down*cos(bank)+lateral*sin(bank),lateral*cos(bank)-down*sin(bank));
    int i=gl_VertexIndex;
    vec3 xyz;
    vec3 n;
    if(i>=72){
        xyz=vec3(fins[i-72],0.);
        skin=vec3(xyz.xy,2.);
        n=vec3(0,0,1);
    }else{
        int k=i/8;
        vec3 station=stations[k];
        float angle=float(i%8)*.785398163;
        vec2 ramp=vec2(cos(angle),sin(angle));
        xyz=vec3(station.x,station.yz*ramp);
        skin=vec3(xyz.xy,ramp.x);
        vec3 slope=stations[min(k+1,8)]-stations[max(0,k-1)];
        n=vec3(-slope.y/slope.x,ramp.x,1.65*ramp.y);
    }
    // A travelling lateral wave grows towards the tail. Rotate its normal too.
    float flex=max(.29-xyz.x,0.);
    float phase=beat+6.*xyz.x;
    xyz.z+=.107*flex*flex*sin(phase);
    n.x-=n.z*.107*flex*(6.*flex*cos(phase)-2.*sin(phase));
    normal=frame*n;
    vec3 pos=centre+frame*xyz*positionSize.w;
    vec2 world=vec2(.5*p.settings.w,562.5)+pos.xy*(1580./max(620.,1580.-pos.z));
    gl_Position=vec4(2.*(world-p.camera.xy)/p.camera.zw,0.,1.);

    viewDir=normalize(vec3(0,0,1580)-centre);
    float depth=clamp(.50+centre.y/1125.,0.,1.);
    float mist=1.-smoothstep(-650.,565.,centre.z);
    float shadow=1.-.83*tintDensity.w;
    float beam=.77+.23*sin(.021*centre.x-.011*centre.y+t*.83+wave);
    float irradiance=exp(-2.5*depth)*shadow*beam;
    light=vec4(irradiance,mist,depth,i>=72?1.:0.);
    pigment=tintDensity.rgb;
}
