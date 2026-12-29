// Mud Forest scan, 2.3 m. Distort continuous UVs instead of blending
// offset samples (which would double every leaf and stone in the scan).
vec2 trailUV(vec3 v,float dist) {
    vec2 p=world.xz;
    vec2 uv=p/2.3+.23*(vec2(noise(.49*p),noise(.52*p+13.))-.5);
    // A prefiltered height sample keeps rocks stable at grazing angles.
    if(dist>=9.) return uv;
    float h=textureLod(normalMap,uv,clamp(dist*.48,1.,4.)).a;
    return uv-v.xz/max(v.y,.43)*(.57-h)*.013*(1.-smoothstep(3.,9.,dist));
}

void trailSurface(vec2 uv,vec4 mud,float dist,inout vec3 n,inout float rough,
                  inout float contact,out float verge,out float basin) {
    vec2 p=world.xz;
    vec4 relief=texture(normalMap,uv);
    float edge=abs(p.x-2.8*sin(.19*p.y)+1.2*sin(.36*p.y));
    float clumps=noise(p*1.7)+.39*noise(p.yx*9.);
    verge=smoothstep(.72,1.79,edge+.94*(clumps-.7)+1.1*(relief.a-.57));

    // The bed texture has no mip chain. Fade before subpixel footprints
    // and soften the field boundaries, including the ends of the route.
    vec2 fieldUV=p/vec2(16.,96.)+.5;
    float valid=(1.-smoothstep(.46,.5,max(abs(fieldUV.x-.5),abs(fieldUV.y-.5))))
                *(1.-smoothstep(8.,17.,dist));
    vec4 field=texture(glossMap,fieldUV);
    float pressed=valid*field.g*(1.-.94*verge);
    contact*=mix(1.,field.r,valid);
    vec2 lip=(field.ba-128./255.)*valid*(1.-verge);
    basin=1.-smoothstep(.42,.68,relief.a-.21*pressed);

    vec2 litterUV=p*.31;
    vec3 leaves=texture(cover,litterUV).rgb;
    vec3 over=pow(leaves,vec3(2.2))*vec3(.39,.55,.24);
    pigment=mix(pigment,over,verge)*(.66+.51*clumps);
    // Compression excludes skylight in the tread grooves, including
    // the specular lobe which would otherwise fill their silhouette.
    contact*=1.-.84*pressed;
    // Fine silt stays lighter on the raised, drained portions.
    float silt=(1.-verge)*(.41+.59*relief.a)*(1.-.37*basin);
    pigment+=vec3(.069,.048,.032)*silt;
    pigment*=1.-.52*pressed;
    vec2 mudSlope=(relief.rg*2.-1.)*(.79-.59*pressed);
    vec2 leafSlope=texture(coverNormal,litterUV).rg*2.-1.;
    vec2 s=mix(mudSlope,leafSlope*.83,verge)+lip*1.46;
    vec3 slope=vec3(s.x,0.,s.y);
    n=normalize(n+slope-n*dot(n,slope));
    float sheen=storm.y*(.31*basin+.23*pressed);
    rough=mix(clamp(mud.a+.06-sheen,.37,.98),.88,verge);
}
