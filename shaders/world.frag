#version 450
layout(location=0) in vec2 uv;
layout(location=1) in vec4 tint;
layout(location=0) out vec4 color;
void main(){
    float alpha=tint.a;
    if(uv.x<1.5){float r=dot(uv,uv);if(r>1)discard;alpha*=exp(-5*r)*(1-smoothstep(.6,1,r));}
    else if(uv.x>2.5){alpha*=1-smoothstep(.2,1,abs(uv.y));}
    color=vec4(tint.rgb,alpha);
}
