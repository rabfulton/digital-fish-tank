// Cave geometry shared by the cached and direct rendering paths.
float sdCap2G(vec2 pt, vec2 a, vec2 b, float r) {
    vec2 pa = pt - a, ba = b - a;
    float h = clamp(dot(pa, ba) / max(1e-4, dot(ba, ba)), 0., 1.);
    return length(pa - ba * h) - r;
}
float grottoCrag2D(vec2 pt) {
    // Exact mirror of C++ Simulation::grottoCrag2D (pixel-exact Octopus leg contact!).
    float wx = sin(pt.y * .0071 + 1.3) * 34. + cos(pt.x * .0053 - .8) * 26.;
    float wy = cos(pt.x * .0067 + 2.1) * 34. + sin(pt.y * .0059 + .5) * 26.;
    vec2 q1 = (pt + vec2(wx, wy)) * .0105 + vec2(1.4, 2.7);
    float c1 = abs(sin(q1.x * .91 + q1.y * .41) + cos(q1.x * .37 - q1.y * .93) * .82);
    vec2 q2 = (pt + vec2(-wy * .5, wx * .5)) * .0195 + vec2(-3.1, 1.9);
    float c2 = abs(sin(q2.x * .63 - q2.y * .78) + cos(q2.x * .79 + q2.y * .61) * .76);
    return (c1 - .90) * 22. + (c2 - .88) * 9.;
}
float sdGrotto2D(vec2 pt, float W) {
    float u = pt.x / max(1., W);
    float floorLine = 995. + 28. * cos((u - .46) * 6.283185) - 22. * sin(u * 9.5 + .6) + 12. * cos(u * 19.);
    float d = floorLine - pt.y;
    d = smin(d, length(pt - vec2(.40 * W, 1022.)) - 52., 30.);
    d = smin(d, length(pt - vec2(.58 * W, 1006.)) - 46., 26.);
    d = smin(d, length(pt - vec2(.64 * W, 1028.)) - 42., 24.);

    d = smin(d, sdCap2G(pt, vec2(-65., 280.), vec2(.10 * W, 110.), 116.), 58.);
    d = smin(d, sdCap2G(pt, vec2(.06 * W, 95.), vec2(.26 * W, -55.), 112.), 56.);
    d = smin(d, length(pt - vec2(.18 * W, 62.)) - 76., 38.);
    d = smin(d, sdCap2G(pt, vec2(1.065 * W, 245.), vec2(.91 * W, 85.), 114.), 58.);
    d = smin(d, sdCap2G(pt, vec2(.94 * W, 70.), vec2(.74 * W, -65.), 110.), 56.);
    d = smin(d, length(pt - vec2(.83 * W, 55.)) - 74., 38.);

    float leftBluff = sdCap2G(pt, vec2(-55., 520.), vec2(.015 * W, 1025.), 115.);
    leftBluff = smin(leftBluff, sdCap2G(pt, vec2(min(.02 * W, 40.), 645.), vec2(.155 * W, 705.), 76.), 40.);
    leftBluff = smin(leftBluff, sdCap2G(pt, vec2(.01 * W, 985.), vec2(.185 * W, 998.), 60.), 34.);
    float leftBoulder = smin(sdCap2G(pt, vec2(.260 * W, 1025.), vec2(.240 * W, 905.), 54.),
                             length(pt - vec2(.222 * W, 955.)) - 44., 22.);
    d = smin(d, leftBluff, 38.);
    d = smin(d, leftBoulder, 26.);

    float rightCliff = sdCap2G(pt, vec2(1.045 * W, 415.), vec2(.98 * W, 1025.), 122.);
    rightCliff = smin(rightCliff, sdCap2G(pt, vec2(max(.96 * W, W - 74.), 530.), vec2(.855 * W, 610.), 76.), 40.);
    rightCliff = smin(rightCliff, sdCap2G(pt, vec2(.84 * W, 980.), vec2(.99 * W, 995.), 64.), 34.);
    float rightStack = smin(sdCap2G(pt, vec2(.745 * W, 1025.), vec2(.768 * W, 825.), 58.),
                            length(pt - vec2(.735 * W, 910.)) - 48., 24.);
    d = smin(d, rightCliff, 38.);
    d = smin(d, rightStack, 26.);

    float leftDen = sdCap2G(pt, vec2(.075 * W, 858.), vec2(.205 * W, 862.), 70.);
    float rightAlcove = sdCap2G(pt, vec2(.815 * W, 795.), vec2(.925 * W, 765.), 76.);
    float carve = min(leftDen, rightAlcove);
    d = smaxG(d, -carve, 18.);

    d -= grottoCrag2D(pt);
    return d * .74;
}
float extrudeGrotto(vec3 q, float d2) {
    float zHalf = 64. + 18. * smoothstep(760., 1020., q.y);
    float dz = abs(q.z - zHalf) - zHalf;
    // Round off the backs of the floor stones. Full-length extrusions
    // read as short pipes when seen from above.
    d2 += smoothstep(800., 975., q.y) * max(q.z - 12., 0.) * .20;
    float bevel = 10.;
    vec2 w = vec2(d2 + bevel, dz + bevel);
    return min(max(w.x, w.y), 0.) + length(max(w, 0.)) - bevel;
}
float sdGrottoFgMacro(vec3 q, float W) {
    return extrudeGrotto(q, sdGrotto2D(q.xy, W));
}
float sdGrottoFg(vec3 q, float W, float seed) {
    float contour = sdGrotto2D(q.xy, W);
    float d = extrudeGrotto(q, contour);
    if (d > 26.)
        return d - 12.;
    vec3 sp = q + vec3(seed * 5.3, 0., seed * 3.7);
    // Limit erosion at the contact contour. Break up broad faces with
    // inclined, interlocking planes of fractured stone.
    float face = smoothstep(0., 55., -contour);
    vec3 bed = vec3(sp.x + .31 * sp.y, sp.y - .19 * sp.x, sp.z);
    float ridge = ridged3_2(bed * vec3(.009, .018, .008));
    float slab = abs(noise3(bed * vec3(.012, .006, .01)) - .5);
    return d - (ridge - .42) * (4. + 11. * face) + face * (slab - .19) * 18.;
}
float sdGrottoBg(vec3 q, float W, float seed) {
    float u = q.x / max(1., W);
    float zArch = abs(q.z - 215.);
    float hump1 = 175. * exp(-pow(abs(u - .16) / .14, 2.));
    float hump2 = 128. * exp(-pow(abs(u - .49) / .10, 2.));
    float hump3 = 145. * exp(-pow(abs(u - .85) / .16, 2.));
    float cragRidge = 36. * sin(u * 13.5 + .8) + 22. * cos(u * 27. - 1.2) + 14. * sin(u * 43.);
    float bridgeTop = 535. - hump1 - hump2 - hump3 + cragRidge;
    float bridgeBot = 940. - 26. * cos((u - .5) * 6.283);
    float archBand = max(bridgeTop - q.y, q.y - bridgeBot);
    // Let the reef recede and break up on wide displays.
    float wide = smoothstep(2150., 3800., W);
    float cleft = 1. - smoothstep(0., .085, abs(u - .215));
    cleft += 1. - smoothstep(0., .069, abs(u - .805));
    archBand = max(archBand, bridgeTop + wide * cleft * 204. - q.y);
    float d = max(archBand, zArch - 56.);
    float bgFloor = 955. - 28. * cos((u - .5) * 6.283) + 24. * sin(u * 9.5) - (q.z - 120.) * .26;
    // Bury the near cut of the rear shelf beneath a sloping rubble apron.
    bgFloor += .48 * max(215. - q.z, 0.) + 16. * sin(q.x * .018);
    d = smin(d, bgFloor - q.y, 44.);
    float win1 = sdCap2G(q.xy, vec2(.345 * W, 830.), vec2(.378 * W, 675.), 138. + 48. * wide);
    float win2 = sdCap2G(q.xy, vec2(.650 * W, 840.), vec2(.622 * W, 705.), 118. + 62. * wide);
    float holes = min(win1, win2) + grottoCrag2D(q.xy * .85) * .55;
    d = smaxG(d, -holes, 28.);
    float skyOpen = length((q.xy - vec2(.51 * W, 180.)) * vec2(.44, 1.02)) - 320.;
    d = smaxG(d, -skyOpen, 48.);
    if (d < 44.) {
        vec3 sp = q + vec3(seed * 4.1, 0., seed * 2.9);
        float crag = ridged3_2(sp * vec3(.009, .012, .009));
        d -= (crag - .48) * 34.;
    }
    return d;
}
