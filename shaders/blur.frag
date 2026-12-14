#version 450
layout(location=0) in vec2 uv;
layout(location=0) out vec4 color;
layout(set=0,binding=0) uniform sampler2D source;
layout(push_constant) uniform Params {vec4 screen;vec4 camera;vec4 settings;} p;
vec3 highlight(vec2 at){
    vec3 c=texture(source,at).rgb;
    // Extract before spreading so a tiny bright fish can cast a halo.
    // Only the horizontal pass reads the original HDR scene.
    if(p.settings.x>0.)
        c*=smoothstep(.20,.75,max(c.r,max(c.g,c.b)));
    return c;
}
void main(){
    vec2 texel=p.settings.xy/vec2(textureSize(source,0));
    vec3 c=highlight(uv)*.227027;
    c+=highlight(uv+texel*1.384615)*.316216;
    c+=highlight(uv-texel*1.384615)*.316216;
    c+=highlight(uv+texel*3.230769)*.070270;
    c+=highlight(uv-texel*3.230769)*.070270;
    color=vec4(c,1);
}
