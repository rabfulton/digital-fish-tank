#version 450
#include "voyage_frame.glsl"
#include "voyage_water.glsl"
#include "voyage_terrain.glsl"
layout(location=0) in vec3 pos;
layout(location=1) in vec3 surface;
layout(location=2) in vec3 normal;
layout(location=0) out vec4 color;

layout(set=0,binding=3) uniform sampler2D reliefMap;

// A top-down raster of the same geometry stores absolute Y, height above
// the substrate, and coverage. Unpremultiply Y at filtered silhouette edges.
float blocker(vec2 uv, float y, float bias, float softness) {
    vec4 sampleHeight = textureLod(reliefMap,uv,0.);
    float rise = sampleHeight.r/max(.001,sampleHeight.a)-y;
    return sampleHeight.a * smoothstep(.0,.026,sampleHeight.g) * smoothstep(bias,bias+softness,rise);
}

// Ambient horizon, direct sun visibility and fine sediment trapped at edges.
vec3 reefLight(vec3 sunDir, vec3 n) {
    float range = 1.-smoothstep(6.,8.,distance(pos.xz,frame.eye.xz));
    if (range <= 0.) return vec3(1.,1.,0.);
    vec2 uv = .5 + (pos.xz-frame.reef.xy)*frame.reef.z;
    float nearOcclusion = 0., farOcclusion = 0.;
    for (int i = 0; i < 8; ++i) {
        float a = float(i)*.78539816;
        vec2 ray = vec2(cos(a),sin(a));
        // Limit self-shadowing by sampling outward along the surface.
        float facing = clamp(1.+dot(n.xz,ray),0.,1.);
        nearOcclusion += facing*blocker(uv+ray*(.072*frame.reef.z),pos.y,.008,.068);
        farOcclusion += facing*blocker(uv+ray*(.176*frame.reef.z),pos.y,.021,.192);
    }
    float shade = 0.;
    vec2 slope = sunDir.xz/sunDir.y * frame.reef.z;
    for (int i = 0; i < 7; ++i) {
        float rise = .034 + float(i*i)*.019;
        shade = max(shade,blocker(uv+slope*rise,pos.y+rise,.004,.036+.19*rise));
    }
    float occlusion = min(.8, .139*nearOcclusion + .091*farOcclusion);
    float trapped = .113*nearOcclusion + .076*farOcclusion;
    return vec3(1.-range*occlusion, 1.-.88*range*shade, range*trapped);
}

void main() {
    Water w = defaultWater(frame.eye.w, frame.origin.xy);
    vec2 p = mod(pos.xz + w.origin, kPeriod);
    float d = distance(frame.eye.xyz, pos);
    // Screen derivatives face the camera. Recover the mesh's outward normal
    // from winding, even where a steep slope bends a rock past its smooth normal.
    vec3 n = normalize(cross(dFdy(pos), dFdx(pos)));
    if (!gl_FrontFacing) n = -n;
    // Warp fine bands with coarser ones, and filter them as the view
    // grazes the reef to avoid streaks and sparkle on distant colonies.
    float pixel = length(fwidth(pos));
    // Beyond the fog limit the surface contributes exactly zero. Keep
    // derivative operations above this branch for partially covered quads.
    if (d >= fogEnd) {
        color = vec4(underwaterFog(w, vec3(0.), frame.eye.xyz, pos)*frame.origin.z, 1.);
        return;
    }
    float curl = valueNoise(p,.25,16u);
    p = mod(p + .032*vec2(curl,sin(curl*2.1)),kPeriod);
    vec3 stone = vec3(p.x,pos.y,p.y);
    float grain = pixel >= .055 ? 0. : volumeNoise(stone,.03125,17u) * (1.-smoothstep(.016,.055,pixel));
    stone.xz = mod(p + vec2(.003,.005)*grain,kPeriod);
    float fine = pixel >= .016 ? 0. : volumeNoise(stone,.0078125,21u) * (1.-smoothstep(.004,.016,pixel));
    float small = volumeNoise(stone,.125,18u);
    float mottle = valueNoise(p, .5, 19u) + .5 * valueNoise(p, 2., 20u);
    grain = .68*grain + .66*fine + .21*curl;
    float reef = smoothstep(.08,.56,surface.x + .42*mottle + .24*small + .13*grain);
    float ripple = sin(25.13274*p.x + 2.8*mottle + .7*small + sin(6.283185*p.y));
    float grit = pixel >= .009 ? 0. : volumeNoise(stone,.00390625,26u) * (1.-smoothstep(.002,.009,pixel));
    vec3 sand = vec3(.38,.45,.35) * (.86 + .08*ripple + .12*mottle + .1*grain + .12*grit);
    vec3 rock = mix(vec3(.056,.066,.046),vec3(.23,.21,.145),clamp(.54+.37*mottle+.23*small,0.,1.));
    bool outcrop = surface.y >= 0.;
    if (outcrop)
        n = normalize(mix(n,normalize(normal),.68));
    vec3 visibility = reefLight(w.sunDir,n);
    float ao = visibility.x;
    vec3 base;
    if (outcrop) {
        float rise = max(0.,surface.x);
        // The same mineral and algal patches continue out of the seabed.
        float growth = smoothstep(.02,.28,rise+.085*small+.064*grain);
        vec3 crust = mix(vec3(.215,.108,.071),vec3(.113,.16,.086),surface.y);
        base = mix(rock,crust,.61*growth);
        // Weathered limestone strata and pitting, continuous across faces.
        float ledge = sin(86.*pos.y+5.*mottle+2.*small+grain);
        float pits = smoothstep(.42,.88,fine-.35*grain+.33*grit);
        base *= 1. + .082*ledge + .33*grain + .26*small + .21*grit - .36*pits;
        if (surface.z > .5) {
            vec3 tips = surface.z > 1.5 ? vec3(.34,.145,.085) : vec3(.24,.29,.195);
            base = mix(base,tips*(1.+.39*grain+.21*small-.39*pits),growth*.72);
        }
        // Pale deposits settle on upward-facing shelves and along the toe.
        float dust = smoothstep(.56,.99,n.y+.25*grain)*(.12+.27*(1.-growth));
        float sediment = 1.-smoothstep(.0,.062,rise+.021*grain+.018*small);
        base = mix(base,sand,.43*sediment+dust);
        ao *= mix(.52,1.,smoothstep(.0,.107,rise));
        reef = 1.;
    } else {
        float drift = max(surface.z,0.);
        float wash = clamp(visibility.z+.45*abs(surface.z),0.,1.);
        float deposits = smoothstep(.09,.77,drift+.83*visibility.z+.17*grain);
        base = mix(sand, rock*(.77+.25*small+.33*grain), reef);
        base = mix(base,sand*vec3(1.29,1.11,.88),deposits*.82);
        // Coarse gravel exposed beneath winnowed silt.
        float chips = smoothstep(.37,.73,fine+.45*grain+.16*grit);
        base *= 1.+.33*min(0.,surface.z)+wash*(.27*grain+.29*grit-.62*chips);
        ao *= 1.-.33*wash;
    }
    vec3 bump = vec3(grain+.12*ripple+.16*grit, .25*fine, small+.60*fine-.13*grit);
    bump -= n * dot(n,bump);
    n = normalize(n + (1.-smoothstep(7.,21.,d))*bump*mix(.14,.49,reef));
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
    vec3 lit = base * (ambientAt(w,n,pos.y)*ao + light * visibility.y * pow(ao,.79) * (1. - .89*shadow));
    color = vec4(underwaterFog(w,max(lit,vec3(.0)),frame.eye.xyz,pos)*frame.origin.z,1);
}
