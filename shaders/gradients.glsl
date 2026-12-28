vec2 grad2(vec2 cell){
    vec3 q=fract(vec3(cell.xyx)*vec3(.1031,.1030,.0973));
    q+=dot(q,q.yzx+33.33);
    float a=fract((q.x+q.y)*q.z)*6.2831853;
    return vec2(cos(a),sin(a));
}

#ifndef BAKE_GRADIENTS
layout(set=0,binding=8) uniform sampler2D gradientField;
// Cache the four gradients, keeping the original interpolation and octave
// count. Derivatives and fine ice fractures are sensitive to driver rounding.
float gradientNoise(vec2 q, bool cached){
    vec2 i=floor(q),f=fract(q);
    vec2 u=f*f*f*(f*(f*6.-15.)+10.);
    vec2 ga,gb,gc,gd;
    // Only fetch whole cells. Use the procedural path when animation moves
    // outside the table, or when the device binds the 256px placeholder.
    ivec2 p0=ivec2(i)+256;
    if(cached && textureSize(gradientField,0).x==512 && all(lessThan(uvec2(p0),uvec2(511)))){
        ga=texelFetch(gradientField,p0,0).xy;
        gb=texelFetch(gradientField,p0+ivec2(1,0),0).xy;
        gc=texelFetch(gradientField,p0+ivec2(0,1),0).xy;
        gd=texelFetch(gradientField,p0+ivec2(1,1),0).xy;
    }else{
        ga=grad2(i+vec2(0,0));
        gb=grad2(i+vec2(1,0));
        gc=grad2(i+vec2(0,1));
        gd=grad2(i+vec2(1,1));
    }
    float a=dot(ga,f-vec2(0,0));
    float b=dot(gb,f-vec2(1,0));
    float c=dot(gc,f-vec2(0,1));
    float d=dot(gd,f-vec2(1,1));
    return .5+.5*mix(mix(a,b,u.x),mix(c,d,u.x),u.y);
}
#endif
