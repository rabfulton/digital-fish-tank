// Longitudinal stations from peduncle to snout, with ventral and lateral radii.
const vec3 stations[9]=vec3[](
    vec3(-.363,.011,.008),vec3(-.29,.022,.014),vec3(-.18,.048,.026),
    vec3(-.03,.073,.041),vec3(.13,.082,.046),vec3(.254,.068,.041),
    vec3(.344,.046,.031),vec3(.40,.022,.016),vec3(.432,0.,0.));
const vec2 fins[12]=vec2[](
    vec2(-.331,.006),vec2(-.562,.109),vec2(-.441,0.),
    vec2(-.331,-.006),vec2(-.562,-.109),vec2(-.441,0.),
    vec2(.071,-.065),vec2(-.052,-.132),vec2(-.07,-.057),
    vec2(-.125,.043),vec2(-.23,.073),vec2(-.244,.025));

// Local body, normal and skin coordinates for both instanced fish passes.
void swimmingFish(float beat, float amplitude, out vec3 xyz, out vec3 n, out vec3 skin) {
    int i=gl_VertexIndex;
    if(i>=72){
        xyz=vec3(fins[i-72],0.);
        skin=vec3(xyz.xy,2.);
        n=vec3(0,0,1);
    }else{
        int k=i/8;
        vec3 station=stations[k];
        float angle=float(i%8)*.785398163;
        vec2 ramp=vec2(cos(angle),sin(angle));
        xyz=vec3(station.x,station.yz*ramp);
        skin=vec3(xyz.xy,ramp.x);
        vec3 slope=stations[min(k+1,8)]-stations[max(0,k-1)];
        n=vec3(-slope.y/slope.x,ramp.x,1.65*ramp.y);
    }
    // A travelling lateral wave grows towards the tail. Rotate its normal too.
    float flex=max(.29-xyz.x,0.);
    float phase=beat+6.*xyz.x;
    xyz.z+=amplitude*flex*flex*sin(phase);
    n.x-=n.z*amplitude*flex*(6.*flex*cos(phase)-2.*sin(phase));
}
