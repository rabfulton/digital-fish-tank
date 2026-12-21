#version 450
#include "voyage_frame.glsl"
#include "voyage_terrain.glsl"
layout(location=0) in vec4 rock; // centre XYZ and radius
layout(location=1) in vec2 seed;
layout(location=0) out vec3 pos;
layout(location=1) out vec3 surface; // metres above ground, colour seed, layer type
layout(location=2) out vec3 normal;
layout(push_constant) uniform Pass { float overhead; } pass;

void main() {
    // One closed fan per layer. The last ring collapses to a single peak.
    int row = gl_VertexIndex / 32;
    float layer = float(row / 17), t = float(row % 17) / 16.;
    float a = layer*2.39996 + 6.283185*seed.y;
    float angle = float(gl_VertexIndex % 32)*.19634954;
    vec2 dir = vec2(cos(angle),sin(angle));
    vec2 axis = vec2(cos(a),sin(a));
    mat2 rotate = mat2(axis,vec2(-axis.y,axis.x));
    float h = sin(1.5707963*t), radius = t == 1. ? 0. : cos(1.5707963*t);
    float bud = fract(seed.x*39.1+layer*.618);
    float kind = fract(seed.y*31.);
    float hue = fract(seed.x*7.);
    float type = 0.;
    vec2 aspect = vec2(1.,.57+.42*bud);
    vec2 offset = vec2(0.);
    float height = (.38+.28*fract(kind*3.7))*h;
    float phase = seed.x*6.283185;
    // Uneven shelves eroded along a common bedding plane. Break the circular
    // outline with broad lobes before adding the smaller surface chips.
    float lobes = .115*sin(3.*angle+phase) + .063*cos(5.*angle+a+2.*h)
                + .041*sin(8.*angle+phase-3.*h);
    radius *= 1. + lobes*(layer==0. ? 1. : .52) + .031*sin(h*15.+phase);
    if (layer >= 10.) {
        // Broken pieces collect around the outcrop. Give them a separate
        // footprint and bury them against the bed at their own location.
        float chip = fract(37.5*bud);
        offset.x = .83 + .68*fract(21.1*bud);
        aspect.y = .52+.44*bud;
        radius *= .065 + .147*chip;
        height = (.048+.088*chip)*h;
        type = -1.;
    } else if (layer > 0.) {
        float spread = .46+.61*fract(bud*7.1);
        offset.x = spread*(.93+.07*h);
        aspect = vec2(1.,.73+.27*fract(3.17*bud));
        radius *= .24+.25*bud;
        height = (.16+.36*bud)*h;
        if (kind < .32 && layer > 2.) {
            // Clusters of rounded finger coral.
            radius *= .52+.24*h;
            offset.y = .21*(bud-.5)*h;
            height = (.17+.48*bud)*h;
            type = 1.;
        } else if (kind < .66 && layer > 2.) {
            // A narrow stem, undulating rim and sunken cup.
            radius *= .62+1.04*t;
            height = (.24+.33*bud)*(.59*h+.38*sin(3.141593*t));
            type = 2.;
        }
        hue = fract(hue + .19*bud);
    }
    // Flare the base into the substrate and erode the upper edges.
    if (type == 0.) radius *= 1.23-.51*h;
    vec2 local = offset + dir*radius*aspect;
    vec2 xz = rock.xz + rock.w * (rotate*local);
    float ground = seabed(xz, frame.origin.xy).x;
    vec2 p = mod(xz + frame.origin.xy, kPeriod);
    float weather = valueNoise(p,.125,32u) + .4*valueNoise(p,.0625,33u);
    float edge = smoothstep(0.,.24,t);
    float erosion = type < 0. ? .012 : (layer > 0. ? .049 : .108);
    height += erosion * (weather + dot(dir,vec2(.6,.8))*radius) * edge;
    // At the outer ring, even the minimum burial exceeds full sand scour.
    float burial = (.076 + rock.w*.13)*(1.-edge);
    float slope = type < 0. ? 0. : clamp((rock.y-ground)*.49,-.18*rock.w,.34*rock.w);
    float y = ground + slope*h + rock.w*height - burial;
    pos = vec3(xz.x,y,xz.y);
    vec2 side = rotate*(dir/aspect) * (1.-t);
    normal = vec3(side.x,t*(type==1. ? .54 : 1.36),side.y);
    surface = vec3(pos.y-ground,hue,type);
    if (pass.overhead > .5)
        gl_Position = vec4((pos.xz-frame.reef.xy)*frame.reef.z*2., .5-pos.y*.08, 1.);
    else
        gl_Position = frame.viewProj * vec4(pos,1.);
}
