#version 450
#include "voyage_frame.glsl"
#include "voyage_water.glsl"
#include "voyage_terrain.glsl"
layout(location=0) in vec3 pos;
layout(location=1) in vec3 surface;
layout(location=2) in vec3 normal;
layout(location=0) out vec4 color;

void main() {
    Water w = defaultWater(frame.eye.w, frame.origin.xy);
    vec2 p = mod(pos.xz + w.origin, kPeriod);
    float d = distance(frame.eye.xyz, pos);
    vec3 n = normalize(cross(dFdy(pos), dFdx(pos)));
    if (n.y < 0.) n = -n;
    // Warp fine bands with coarser ones, and filter them as the view
    // grazes the reef to avoid streaks and sparkle on distant colonies.
    float pixel = length(fwidth(pos));
    float curl = valueNoise(p,.25,16u);
    p = mod(p + .032*vec2(curl,sin(curl*2.1)),kPeriod);
    vec3 stone = vec3(p.x,pos.y,p.y);
    float grain = volumeNoise(stone,.03125,17u) * (1.-smoothstep(.016,.055,pixel));
    stone.xz = mod(p + vec2(.003,.005)*grain,kPeriod);
    float fine = volumeNoise(stone,.0078125,21u) * (1.-smoothstep(.004,.016,pixel));
    float small = volumeNoise(stone,.125,18u);
    float mottle = valueNoise(p, .5, 19u) + .5 * valueNoise(p, 2., 20u);
    grain = .68*grain + .66*fine + .21*curl;
    float reef = smoothstep(.08,.56,surface.x + .42*mottle + .24*small + .13*grain);
    float ripple = sin(25.13274*p.x + 2.8*mottle + .7*small + sin(6.283185*p.y));
    vec3 sand = vec3(.38,.45,.35) * (.86 + .08*ripple + .12*mottle + .1*grain);
    vec3 rock = mix(vec3(.044,.07,.06), vec3(.18,.17,.12), .5+.4*mottle);
    vec3 base = mix(sand, rock * (.66 + .32*small + .3*grain), reef);
    if (surface.y >= 0.) {
        vec3 coral = mix(vec3(.27,.08,.046), vec3(.21,.23,.16), surface.y);
        n = normalize(mix(n,normalize(normal),.68));
        coral += vec3(.095,.14,.12)*smoothstep(.65,.99,surface.z + .18*grain);
        base = coral * (.24 + .76*smoothstep(.12,.96,surface.z)) * (1. + .55*grain + .25*small);
        reef = 1.;
    }
    n = normalize(n + (1.-smoothstep(7.,21.,d))*vec3(grain + .11*ripple,0,small+.58*fine)*mix(.15,.73,reef));
    // Project a soft body and flipper shadow down the refracted light path.
    vec3 delta = pos - frame.model[3].xyz;
    vec3 q = transpose(mat3(frame.model)) * (delta - w.sunDir * delta.y / w.sunDir.y);
    float penumbra = max(.0, -delta.y) * .038;
    float shell = length(q.xz / (vec2(.46,.225) + penumbra));
    float fins = 10.;
    for (int side = -1; side <= 1; side += 2) {
        int joint = side < 0 ? 8 : 11;
        vec3 blade = (frame.joints[joint] * vec4(.22,-.04,.57*side,1.)).xyz;
        vec2 root = vec2(.24,.14*side);
        vec2 span = blade.xz-root;
        float t = clamp(dot(q.xz-root,span)/max(.0001,dot(span,span)),0.,1.);
        fins = min(fins, length(q.xz-root-t*span)/(.085+penumbra));
    }
    float shadow = (1.-smoothstep(.36,1.24,min(shell,fins))) * exp(.2*min(delta.y,0.));
    vec3 light = sunAt(w,pos.y) * max(dot(n,w.sunDir),.0) * (1.+caustics(w,pos));
    vec3 lit = base * (ambientAt(w,n,pos.y) + light * (1. - .89*shadow));
    color = vec4(underwaterFog(w,max(lit,vec3(.0)),frame.eye.xyz,pos)*frame.origin.z,1);
}
