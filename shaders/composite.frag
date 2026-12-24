#version 450
layout(location=0) in vec2 uv;
layout(location=0) out vec4 color;
layout(set=0,binding=0) uniform sampler2D scene;
layout(set=0,binding=1) uniform sampler2D bloom;
layout(push_constant) uniform Params {vec4 screen;vec4 camera;vec4 settings;vec4 biome;} p;
float hash(vec2 v){
    vec3 q=fract(vec3(v.xyx)*vec3(.1031,.1030,.0973));
    q+=dot(q,q.yzx+33.33);
    return fract((q.x+q.y)*q.z);
}
// Broad patches of sunlight travel along the slant of the reef shafts.
// Project once in habitat space so fish pass through the same pools of
// light as the coral, including when the camera is panned or zoomed.
vec3 reefLight(vec2 world,float t){
    float depth=clamp((world.y-190.)/935.,0.,1.);
    float x=world.x-.18*world.y+14.*sin(world.y*.006+t*.075);
    float swell=sin(x*.008-t*.116+.64*sin(x*.003+t*.059));
    float crossWave=sin(x*.014+t*.081+.52*sin(x*.011-t*.14));
    float sun=.56*swell+.44*crossWave;
    float pool=smoothstep(.1,.96,sun);
    float reach=mix(.26,1.,smoothstep(0.,.27,depth));
    return vec3(1.)+reach*(vec3(.18,.14,.093)*sun+vec3(.14,.11,.065)*pool);
}
// Water pushed by the flippers: faint expanding rings plus a little shimmer around each tip.
vec2 finWake(vec2 at){
    float strength=p.biome.w;
    if(strength<=.001) return vec2(0.);
    float ar=p.screen.x/p.screen.y;
    vec2 total=vec2(0.);
    for(int i=0;i<2;i++){
        vec2 tip=i==0?p.camera.xy:p.camera.zw;
        if(tip.x<0.) continue;
        vec2 d=(at-tip)*vec2(ar,1.);
        float r=length(d);
        float fall=exp(-r*r*34.);
        float ring=sin(r*46.-p.screen.z*8.5)*fall;
        vec2 dir=d/max(r,1e-4);
        vec2 shimmer=vec2(sin(d.y*71.+p.screen.z*6.1),sin(d.x*63.-p.screen.z*5.3))*fall*.35;
        total+=(dir*ring+shimmer)*vec2(1./ar,1.);
    }
    return total*strength*.0021;
}
void main(){
    vec2 suv=uv;
    if(p.biome.x==9.) suv+=finWake(uv);
    vec3 c=texture(scene,suv).rgb;
    if(p.biome.x==8. || p.biome.x==9. || p.biome.x==10.){
        // Soften subpixel fins and speculars before tone mapping, including
        // when rendering at a reduced internal resolution.
        vec2 d=.52/vec2(textureSize(scene,0));
        vec3 neighbours=texture(scene,suv+d).rgb+texture(scene,suv-d).rgb+
                        texture(scene,suv+vec2(d.x,-d.y)).rgb+texture(scene,suv+vec2(-d.x,d.y)).rgb;
        c=mix(c,.25*neighbours,p.biome.x==8. ? .64 : p.biome.x==10. ? .34 : .46);
        if(p.biome.x==8.) c*=vec3(.83,1.,1.09);
        else if(p.biome.x==10.) {
            vec2 q=uv-.5;
            c*=mix(vec3(1.),p.settings.xyz,.28)*(1.08-.65*dot(q,q));
        } else {
            vec2 q=uv-.5;
            c*=mix(vec3(1.),p.settings.xyz,.53)*(1.07-.71*dot(q,q));
        }
    }
    if(p.biome.x==0.){
        // Subtle deep-water atmospheric haze pooling softly along the lower abyssal column.
        vec2 q=p.camera.xy+(uv-.5)*p.camera.zw;
        float t=p.screen.z;
        float drift=sin(.0038*q.x+.042*t+1.2*sin(.009*q.y-.031*t));
        float low=smoothstep(640.,1060.,q.y+35.*drift);
        c=mix(c,vec3(.0014,.0046,.0098)*p.settings.xyz,.03+.14*low);
    }
    if(p.biome.x==4.) c*=reefLight(p.camera.xy+(uv-.5)*p.camera.zw,p.screen.z);
    if(p.biome.x==7.){
        // Suspended silt catches amber light above the bed, then falls
        // into shadow along the bottom edge.
        vec2 q=p.camera.xy+(uv-.5)*p.camera.zw;
        float t=p.screen.z;
        float veil=sin(.007*q.x+.092*t+1.5*sin(.011*q.y-.06*t));
        float curl=sin(.017*q.x+.13*t+1.3*sin(.03*q.y+.005*q.x-.095*t));
        float low=smoothstep(365.,795.,q.y+48.*veil+23.*curl);
        float floorShade=smoothstep(755.,1125.,q.y);
        float fog=low*(.37+.068*veil+.035*curl);
        c=mix(c,vec3(.052,.029,.008)*(1.-.94*floorShade),fog);
        c*=1.-.38*floorShade;
    }
    if(p.biome.x==6.){
        // Suspended silt drifts across the animals as well as the bones.
        vec2 q=p.camera.xy+(uv-.5)*p.camera.zw;
        float t=p.screen.z;
        float veil=sin(.005*q.x+.061*t+1.4*sin(.013*q.y-.048*t));
        float dust=sin(.011*q.x+.082*t+2.2*sin(.027*q.y+.008*q.x+.07*t));
        float y=(q.y-775.-45.*veil-17.*dust)/182.;
        float fog=exp(-y*y)*(.52+.22*veil+.16*dust);
        c=mix(c,vec3(.0032,.0078,.0102),.040+.27*fog);
    }
    if(p.screen.w>0.) c+=texture(bloom,uv).rgb*p.screen.w;
    if(p.biome.x==6.) c*=.83;
    c=vec3(1)-exp(-c*1.3);
    // Swapchain uses UNORM; gamma is deliberately applied here.
    c=pow(max(c,0),vec3(1/2.2));
    // Triangular-PDF dither eliminates 8-bit banding in pitch-dark hadal & polar gradients.
    // Stable grain keeps the quiet expanses of abyssal water from sparkling.
    float f=p.biome.x==6.?0.:fract(p.screen.z*7.13)*17.3;
    float dither=(hash(gl_FragCoord.xy+f)+hash(gl_FragCoord.xy+f+vec2(41.7,23.1))-1.)/255.;
    c+=dither;
    color=vec4(c,1);
}
