#version 450
layout(location=0) in vec3 skin;
layout(location=1) in vec3 normal;
layout(location=2) flat in vec4 pigment;
layout(location=3) flat in int reef;
layout(location=0) out vec4 color;
void main() {
    // The CPU has already applied the habitat's light and depth attenuation
    // to the palette colour. Scale the bright reflections by that light too.
    vec3 tint = pigment.rgb;
    float light = max(max(tint.r, tint.g), tint.b);
    if (skin.z > 1.5) {
        color = vec4(tint * (reef == 1 ? .63 : .35), pigment.a*.84);
        return;
    }
    vec3 n = normalize(normal);
    vec3 sun = normalize(vec3(-.24, -1., .17));
    float diffuse = max(0., dot(n, sun));
    float reflection = max(0., dot(n, normalize(sun + vec3(0., 0., 1.))));
    float glint = pow(reflection, 22.) + .25*pow(reflection, 5.);
    float y = skin.z;
    vec3 c;
    if (reef == 1) {
        // Warm belly and saturated flanks of the Open Voyage reef fish.
        c = tint * (.85 - .36*abs(y)) * (.94 + .51*diffuse);
        c += light * (vec3(.55, .25, .13)*smoothstep(.1, .92, y) + .16*glint);
    } else {
        // Silver Tide's dark back, lateral stripe and metallic flash.
        vec3 back = light * vec3(.002, .048, .095);
        float stripe = 1. - smoothstep(.025, .17, abs(y + .16));
        c = mix(back, tint * vec3(.42, .70, .86), smoothstep(-.75, -.05, y));
        c += light * stripe * vec3(.27, .39, .43);
        c *= .64 + diffuse;
        c += light * vec3(1.65, 2.3, 2.6)*glint;
    }
    // Fade subpixel detail at tank scale to avoid flashing eyes on turns.
    vec2 q = skin.xy;
    float detail = 1. - smoothstep(.03, .10, fwidth(q.x));
    float gill = abs(q.x - .25 + 3.4*q.y*q.y);
    c *= 1. - .32*detail*(1. - smoothstep(.001, .014, gill));
    float d = length(q - vec2(.332, -.012));
    c = mix(c, light*vec3(1., .85, .47), detail*(1. - smoothstep(.018, .029, d)));
    c *= 1. - .98*detail*(1. - smoothstep(.011, .019, d));
    color = vec4(c, pigment.a);
}
