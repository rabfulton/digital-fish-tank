#version 450
layout(location=0) in vec2 uv;
layout(location=0) out vec4 color;
layout(set=0,binding=4) uniform sampler2D vaultWater;

void main(){
    // Seed the scene with opaque water. The cached alpha holds beam intensity.
    color=vec4(texelFetch(vaultWater,ivec2(gl_FragCoord.xy),0).rgb,1.);
}
