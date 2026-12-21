#version 450
layout(location=0) in vec2 uv;
layout(location=1) in float opacity;
layout(location=0) out vec4 color;
void main() {
    color = vec4(.46,.81,.94,opacity * exp(-4.*dot(uv,uv)));
}
