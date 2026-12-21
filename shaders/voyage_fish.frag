#version 450
#include "voyage_frame.glsl"
#include "voyage_water.glsl"
layout(location=0) in vec3 pos;
layout(location=1) in vec3 tint;
layout(location=2) in vec3 skin;
layout(location=0) out vec4 color;
void main() {
    Water w = defaultWater(frame.eye.w,frame.origin.xy);
    vec3 base = tint * (.85-.36*abs(skin.z));
    base += vec3(.55,.25,.13)*smoothstep(.1,.92,skin.z);
    base *= .05+.95*smoothstep(.012,.023,length(skin.xy-vec2(.33,-.01)));
    color = vec4(underwaterFog(w,base * (.36+.64*sunAt(w,pos.y)),frame.eye.xyz,pos)*frame.origin.z,1.);
}
