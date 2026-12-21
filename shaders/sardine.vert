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

#include "sardine_shape.glsl"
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
    vec3 xyz, n;
    swimmingFish(beat, .107, xyz, n, skin);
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
    light=vec4(irradiance,mist,depth,gl_VertexIndex>=72?1.:0.);
    pigment=tintDensity.rgb;
}
