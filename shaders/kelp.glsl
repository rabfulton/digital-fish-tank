vec3 kelpWater(vec2 q,float t,out float sunlight){
    float y=clamp(q.y,0.,1.);
    float sun=p.biome.z+.115+.012*sin(.13*t);
    float x=q.x-sun;
    // A submerged clearing beyond the nearer dark stands. Leave cool light
    // at mid-depth below the warm, translucent ceiling.
    float centre=q.x-.5+.05*sin(6.*y);
    float mist=canopyNoise(q*vec2(9.,4.)+vec2(.021*t,0.));
    float window=exp(-centre*centre*16.)*(.48+.76*mist);
    vec3 water=mix(vec3(.0003,.008,.008),vec3(.0002,.056,.013),window);
    water+=vec3(.0003,.092,.115)*window*exp(-24.*(y-.63)*(y-.63));
    water*=1.-.97*smoothstep(.52,.95,y);
    // A break in the roof projects narrow slits inside much larger shafts.
    // Noise in angular coordinates keeps them pointing at the same sun.
    float ray=(x+.27*y)/(.115+y);
    float a=ray+.021*sin(ray*7.+.29*t);
    float broad=canopyNoise(vec2(a*5.,t*.13));
    float slits=canopyNoise(vec2(a*26.,t*.21));
    float fine=canopyNoise(vec2(a*103.,t*.30));
    float shafts=.42*broad+.38*slits+.20*fine;
    float scatter=exp(-ray*ray*1.12-4.25*y);
    vec3 light=vec3(.004,.45,.21)*scatter*(.035+4.1*pow(shafts,4.));
    light+=vec3(.084,.51,.005)*exp(-15.*(x+.26)*(x+.26)-5.*y)*(.25+1.35*slits*slits);
    water+=light;
    if(y<.52){
        // Perspective compresses the underside of the canopy into the distance.
        // Break its outline with a second, finer layer of backlit blades.
        vec2 roof=vec2((q.x-.5)*15.,y*12.)/(1.18-y*1.3);
        roof.x+=.27*sin(q.x*11.+.37*t)+.09*sin(21.*y-.57*t);
        roof.y+=.13*sin(.41*t+q.x*18.);
        float lace=canopyNoise(roof*vec2(16.,17.)+vec2(0.,.16*t));
        roof.y+=.27*sin(roof.x*2.1+t*.28)+.16*sin(roof.x*3.2-.19*t);
        float clusters=canopyNoise(roof);
        float leaves=canopyNoise(roof*vec2(4.8,4.)+vec2(.08*t,0.));
        float hole=exp(-x*x*82.-5.*y);
        float veil=1.-smoothstep(.14,.52,y);
        float cover=.49*clusters+.28*leaves+.23*lace+.22-.23*hole-.89*y;
        float shade=smoothstep(.41,.56,cover)*veil;
        float edge=1.-smoothstep(.008,.10,abs(cover-.46));
        vec3 leaf=mix(vec3(.001,.008,.001),vec3(.065,.14,.001),pow(1.-leaves,3.));
        water=mix(water,leaf,shade*.96);
        float fleck=smoothstep(.48,.85,lace+.22*leaves);
        water+=vec3(1.1,1.28,.055)*edge*fleck*veil*exp(-3.2*y)*2.4;
        water+=vec3(.24,.88,.66)*hole*exp(-12.*y)*(1.-shade)*(.65+4.2*shafts);
        water+=vec3(2.9,3.4,2.7)*exp(-x*x*710.-y*25.);
    }
    // Forward scatter also crosses the shadowed underside of the roof.
    float ripple=.5+.5*sin(39.*a+.7*sin(a*14.+.36*t)+.33*t);
    float streak=.48*ripple*ripple+.84*slits+.35*fine;
    float lanes=smoothstep(.38,.9,broad)*.68+.32;
    float fan=lanes*pow(streak,3.)*exp(-ray*ray*.73-5.6*y);
    water+=mix(vec3(.15,.84,.046),vec3(.025,.86,1.),smoothstep(-.83,-.26,ray))*fan*1.48;
    sunlight=light.g+fan;
    return water*mix(vec3(1),p.settings.rgb,.13);
}
