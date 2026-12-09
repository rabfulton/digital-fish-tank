#version 450
layout(location=0) in vec2 uv;
layout(location=1) in vec4 tint;
layout(location=0) out vec4 color;
float hash(vec2 p){p=fract(p*vec2(.1031,.11369));p+=dot(p,p.yx+19.19);return fract(p.x*p.y);}
float noise(vec2 p){vec2 i=floor(p),f=fract(p);f=f*f*(3-2*f);return mix(mix(hash(i),hash(i+vec2(1,0)),f.x),mix(hash(i+vec2(0,1)),hash(i+1),f.x),f.y);}
vec3 stoneCells(vec2 p){
    vec2 cell=floor(p),f=fract(p);float first=8,second=8,identity=0;
    for(int y=-1;y<=1;y++)for(int x=-1;x<=1;x++){
        vec2 offset=vec2(x,y),id=cell+offset;
        vec2 centre=.12+.76*vec2(hash(id),hash(id+vec2(71,39)));
        float d=length(offset+centre-f);
        if(d<first){second=first;first=d;identity=hash(id+83);}
        else second=min(second,d);
    }
    return vec3(first,second,identity);
}
float relief(vec2 p){
    vec2 warp=vec2(noise(p*.013),noise(p*.017+43)) * 13;
    float broad=noise((p+warp)*.045);
    float layers=sin(p.y*.13+p.x*.021+noise(p*.02)*4);
    return broad*.8+noise(p*.19)*.18+layers*.08;
}
vec3 substrate(vec2 world,float depth){
    float broad=noise(world*.018),fine=noise(world*.72);
    float height=relief(world);
    float texel=max(length(fwidth(world)),.05);
    vec3 normal=normalize(vec3(-dFdx(height)*9/texel,-dFdy(height)*9/texel,1));
    vec3 light=normalize(vec3(-.4,-.65,.8));
    float diffuse=.28+.72*max(dot(normal,light),0);
    float glint=pow(max(dot(normal,normalize(light+vec3(0,0,1))),0),28)*(.025+.05*fine);
    float grain=.58+.62*fine;
    vec2 faultWorld=world+vec2(noise(world*.027+21),noise(world*.019-17))*3;
    vec3 cells=stoneCells(faultWorld*vec2(.036,.058));
    float crack=1-smoothstep(.012,.052,cells.y-cells.x);
    float bedding=abs(sin(world.y*.11+world.x*.012+noise(world*.014)*5));
    float seam=(1-smoothstep(.025,.10,bedding))*(.4+.6*broad);
    float exposure=exp(-depth*.026);
    vec3 stone=tint.rgb*(.5+.5*broad+.35*cells.z)*grain*(.4+diffuse)*(.3+.7*exposure);
    stone*=1-.55*crack;
    // Muted mineral seams and crushed pale grains, rather than emissive edges.
    vec3 mineral=mix(vec3(.011,.014,.012),tint.rgb*1.9,.5);
    stone+=mineral*seam*.14*(1-crack)*(.3+.7*exposure);
    float grit=smoothstep(.84,.99,fine)*exp(-depth*.12);
    stone+=vec3(.007,.008,.006)*grit;
    stone+=tint.rgb*glint*(.25+.75*exposure);
    // Weathered edge catches diffuse light; deeper rock recedes into the abyss.
    stone+=tint.rgb*.30*exp(-depth*.22)*(1-crack);
    // Keep a subdued textured rim, fading the deeper substrate almost to black.
    return stone*(.08+.57*exp(-depth*.035));
}
void main(){
    if(tint.a<0){color=vec4(substrate(uv,-tint.a-1),1);return;}
    float alpha=tint.a;
    if(uv.x<1.5){float r=dot(uv,uv);if(r>1)discard;alpha*=exp(-5*r)*(1-smoothstep(.6,1,r));}
    else if(uv.x>2.5){alpha*=1-smoothstep(.2,1,abs(uv.y));}
    color=vec4(tint.rgb,alpha);
}
