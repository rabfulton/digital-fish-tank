#version 450
layout(location=0) in vec2 uv;
layout(location=0) out vec4 color;
layout(set=0,binding=0) uniform sampler2D scene;
layout(set=0,binding=1) uniform sampler2D bloom;
layout(push_constant) uniform Params {vec4 screen;vec4 camera;vec4 settings;vec4 biome;} p;
layout(constant_id = 0) const int specBiome = -1;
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
        float r2=dot(d,d);
        if(r2>.35) continue;
        float r=sqrt(r2);
        float fall=exp(-r2*34.);
        float ring=sin(r*46.-p.screen.z*8.5)*fall;
        vec2 dir=d/max(r,1e-4);
        vec2 shimmer=vec2(sin(d.y*71.+p.screen.z*6.1),sin(d.x*63.-p.screen.z*5.3))*fall*.35;
        total+=(dir*ring+shimmer)*vec2(1./ar,1.);
    }
    return total*strength*.0021;
}
// Perceptual tone-mapped luma so FXAA detects dark underwater edges (e.g. hold coamings).
float fxaaLuma(vec3 rgb) {
    float y = max(dot(rgb, vec3(0.299, 0.587, 0.114)), 0.0);
    return sqrt(y / (y + 0.77));
}

// Single-pass FXAA 3.11 in scene texel space: smooths long shallow-angle stair-steps
// while leaving flat and finely textured surfaces crisp.
vec3 sampleFXAA(vec2 at) {
    vec2 rcp = 1.0 / vec2(textureSize(scene, 0));
    vec3 cM = textureLod(scene, at, 0.0).rgb;
    float lumaM = fxaaLuma(cM);
    float lumaN = fxaaLuma(textureLod(scene, at + vec2(0.0, -rcp.y), 0.0).rgb);
    float lumaS = fxaaLuma(textureLod(scene, at + vec2(0.0,  rcp.y), 0.0).rgb);
    float lumaW = fxaaLuma(textureLod(scene, at + vec2(-rcp.x, 0.0), 0.0).rgb);
    float lumaE = fxaaLuma(textureLod(scene, at + vec2( rcp.x, 0.0), 0.0).rgb);

    float lumaMin = min(lumaM, min(min(lumaN, lumaS), min(lumaW, lumaE)));
    float lumaMax = max(lumaM, max(max(lumaN, lumaS), max(lumaW, lumaE)));
    float lumaRange = lumaMax - lumaMin;
    if (lumaRange < max(0.025, lumaMax * 0.0833))
        return cM;

    float lumaNW = fxaaLuma(textureLod(scene, at + vec2(-rcp.x, -rcp.y), 0.0).rgb);
    float lumaNE = fxaaLuma(textureLod(scene, at + vec2( rcp.x, -rcp.y), 0.0).rgb);
    float lumaSW = fxaaLuma(textureLod(scene, at + vec2(-rcp.x,  rcp.y), 0.0).rgb);
    float lumaSE = fxaaLuma(textureLod(scene, at + vec2( rcp.x,  rcp.y), 0.0).rgb);

    float lumaNS = lumaN + lumaS;
    float lumaWE = lumaW + lumaE;
    float lumaLeftCorners = lumaNW + lumaSW;
    float lumaRightCorners = lumaNE + lumaSE;
    float lumaTopCorners = lumaNW + lumaNE;
    float lumaBottomCorners = lumaSW + lumaSE;

    float edgeH = abs(-2.0 * lumaW + lumaLeftCorners) +
                  abs(-2.0 * lumaM + lumaNS) * 2.0 +
                  abs(-2.0 * lumaE + lumaRightCorners);
    float edgeV = abs(-2.0 * lumaN + lumaTopCorners) +
                  abs(-2.0 * lumaM + lumaWE) * 2.0 +
                  abs(-2.0 * lumaS + lumaBottomCorners);
    bool isHorizontal = edgeH >= edgeV;

    float luma1 = isHorizontal ? lumaN : lumaW;
    float luma2 = isHorizontal ? lumaS : lumaE;
    float grad1 = abs(luma1 - lumaM);
    float grad2 = abs(luma2 - lumaM);
    bool is1Steepest = grad1 >= grad2;
    float gradScaled = 0.25 * max(grad1, grad2);

    float stepLen = isHorizontal ? rcp.y : rcp.x;
    float lumaLocalAvg = is1Steepest ? 0.5 * (luma1 + lumaM) : 0.5 * (luma2 + lumaM);
    if (is1Steepest)
        stepLen = -stepLen;

    vec2 stepVec = isHorizontal ? vec2(0.0, stepLen) : vec2(stepLen, 0.0);
    vec2 offNP = isHorizontal ? vec2(rcp.x, 0.0) : vec2(0.0, rcp.y);
    vec2 posB = at + stepVec * 0.5;

    const float kSteps[5] = float[5](1.0, 1.5, 2.0, 4.0, 8.0);
    vec2 uv1 = posB - offNP;
    vec2 uv2 = posB + offNP;
    float lumaEnd1 = fxaaLuma(textureLod(scene, uv1, 0.0).rgb) - lumaLocalAvg;
    float lumaEnd2 = fxaaLuma(textureLod(scene, uv2, 0.0).rgb) - lumaLocalAvg;
    bool reached1 = abs(lumaEnd1) >= gradScaled;
    bool reached2 = abs(lumaEnd2) >= gradScaled;
    for (int i = 1; i < 5 && !(reached1 && reached2); ++i) {
        if (!reached1) {
            uv1 -= offNP * kSteps[i];
            lumaEnd1 = fxaaLuma(textureLod(scene, uv1, 0.0).rgb) - lumaLocalAvg;
            reached1 = abs(lumaEnd1) >= gradScaled;
        }
        if (!reached2) {
            uv2 += offNP * kSteps[i];
            lumaEnd2 = fxaaLuma(textureLod(scene, uv2, 0.0).rgb) - lumaLocalAvg;
            reached2 = abs(lumaEnd2) >= gradScaled;
        }
    }

    float dist1 = isHorizontal ? (at.x - uv1.x) : (at.y - uv1.y);
    float dist2 = isHorizontal ? (uv2.x - at.x) : (uv2.y - at.y);
    bool isDir1 = dist1 < dist2;
    float distMin = min(dist1, dist2);
    float span = dist1 + dist2;
    float lumaEndClosest = isDir1 ? lumaEnd1 : lumaEnd2;
    bool correctVar = (lumaEndClosest < 0.0) != (lumaM < lumaLocalAvg);
    float edgeOffset = correctVar ? (0.5 - distMin / max(span, 1e-5)) : 0.0;

    // Sub-pixel aliasing filter handles single-pixel slivers along shallow coaming lips.
    float lumaAvg = (2.0 * (lumaNS + lumaWE) + lumaLeftCorners + lumaRightCorners) * (1.0 / 12.0);
    float subpixA = clamp(abs(lumaAvg - lumaM) / lumaRange, 0.0, 1.0);
    float subpixB = (-2.0 * subpixA + 3.0) * subpixA * subpixA;
    float subpixOffset = subpixB * subpixB * 0.65;

    float finalOffset = max(edgeOffset, subpixOffset);
    return textureLod(scene, at + stepVec * finalOffset, 0.0).rgb;
}

void main(){
    int biomeId = specBiome >= 0 ? specBiome : int(p.biome.x + 0.5);
    vec2 suv=uv;
    if(biomeId==9) suv+=finWake(uv);
    vec3 c;
    if(biomeId==9){
        c=sampleFXAA(suv);
        vec2 q=uv-.5;
        c*=mix(vec3(1.),p.settings.xyz,.53)*(1.07-.71*dot(q,q));
    } else if(biomeId==10){
        // Shipwreck runs dedicated Temporal Anti-Aliasing before bloom/composite.
        c=texture(scene,suv).rgb;
        vec2 q=uv-.5;
        c*=mix(vec3(1.),p.settings.xyz,.28)*(1.08-.65*dot(q,q));
    } else {
        c=texture(scene,suv).rgb;
        if(biomeId==8){
            // Soften subpixel fins and speculars before tone mapping, including
            // when rendering at a reduced internal resolution.
            vec2 d=.52/vec2(textureSize(scene,0));
            vec3 neighbours=texture(scene,suv+d).rgb+texture(scene,suv-d).rgb+
                            texture(scene,suv+vec2(d.x,-d.y)).rgb+texture(scene,suv+vec2(-d.x,d.y)).rgb;
            c=mix(c,.25*neighbours,.64)*vec3(.83,1.,1.09);
        }
    }
    if(biomeId==0){
        // Subtle deep-water atmospheric haze pooling softly along the lower abyssal column.
        vec2 q=p.camera.xy+(uv-.5)*p.camera.zw;
        float t=p.screen.z;
        float drift=sin(.0038*q.x+.042*t+1.2*sin(.009*q.y-.031*t));
        float low=smoothstep(640.,1060.,q.y+35.*drift);
        c=mix(c,vec3(.0014,.0046,.0098)*p.settings.xyz,.03+.14*low);
    }
    if(biomeId==4) c*=reefLight(p.camera.xy+(uv-.5)*p.camera.zw,p.screen.z);
    if(biomeId==7){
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
    if(biomeId==6){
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
    if(biomeId==6) c*=.83;
    c=vec3(1)-exp(-c*1.3);
    // Swapchain uses UNORM; gamma is deliberately applied here.
    c=pow(max(c,0),vec3(1/2.2));
    // Triangular-PDF dither eliminates 8-bit banding in pitch-dark hadal & polar gradients.
    // Stable grain keeps the quiet expanses of abyssal water from sparkling.
    float f=biomeId==6?0.:fract(p.screen.z*7.13)*17.3;
    float dither=(hash(gl_FragCoord.xy+f)+hash(gl_FragCoord.xy+f+vec2(41.7,23.1))-1.)/255.;
    c+=dither;
    color=vec4(c,1);
}
