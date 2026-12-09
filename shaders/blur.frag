#version 450
layout(location=0) in vec2 uv;
layout(location=0) out vec4 color;
layout(set=0,binding=0) uniform sampler2D source;
layout(push_constant) uniform Params {vec4 screen;vec4 camera;vec4 settings;} p;
void main(){
    vec2 texel=p.settings.xy/vec2(textureSize(source,0));
    vec3 c=texture(source,uv).rgb*.227027;
    c+=texture(source,uv+texel*1.384615).rgb*.316216;
    c+=texture(source,uv-texel*1.384615).rgb*.316216;
    c+=texture(source,uv+texel*3.230769).rgb*.070270;
    c+=texture(source,uv-texel*3.230769).rgb*.070270;
    color=vec4(c,1);
}
