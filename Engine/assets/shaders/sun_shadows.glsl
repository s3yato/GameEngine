// One detail texel in normalized sun depth units.
uniform float detailTexel;
uniform sampler2DShadow detailShadow;
uniform sampler2D blockerDepth;
uniform float sunSlope;

// Estimate penumbra width in fine texels. Search the outer map for
// overhead blockers even when a gap in the canopy exposes the centre.
float penumbra() {
    vec3 q=(lightVP*vec4(world,1)).xyz*.5+.5;
    float separation=0.,blockers=0.;
    vec2 axis=vec2(1.,0.);
    for(int i=0;i<9;i++) {
        axis=mat2(-.73737,.67549,-.67549,-.73737)*axis;
        vec2 st=q.xy+axis*sqrt(float(i))*sunSlope*.31;
        float dz=q.z-textureLod(blockerDepth,st,0.).r;
        if(dz>.001) { separation+=dz; blockers+=1.; }
    }
    return sunSlope*separation/(max(1.,blockers)*detailTexel);
}
uniform mat4 detailVP;
float detailWeight(out vec3 projected) {
    projected=(detailVP*vec4(world,1)).xyz*.5+.5;
    vec3 edge=abs(projected-.5);
    return (1.-smoothstep(.38,.49,max(edge.x,edge.y)))*(1.-smoothstep(.47,.495,edge.z));
}
float leafVisibility(float distant) {
    if(detailTexel==0.) return distant;
    vec3 p;
    float weight=detailWeight(p);
    if(weight<=0.) return distant;
    return mix(distant,texture(detailShadow,p-vec3(0,0,2.*detailTexel)),weight);
}
float visibility(vec3 n) {
    if(detailTexel==0.) return distantVisibility(n);
    vec3 p;
    float weight=detailWeight(p);
    if(weight<=0.) return distantVisibility(n);
    float slope=1.-clamp(dot(n,sun),0.,1.);
    float spread=1.6+surface.x*4.;
    // A very wide footprint is better represented on the outer map.
    float broad=0.;
    if(sunSlope*.3>detailTexel*spread) {
        float width=penumbra();
        broad=smoothstep(6.,19.,width);
        spread=max(spread,min(width,8.));
    }
    p.z-=detailTexel*(.68+spread*slope*1.35);
    vec2 scale=spread/vec2(textureSize(detailShadow,0));
    vec2 axis=vec2(1,0);
    float sum=0.;
    int count=surface.x>0.?12:5;
    for(int i=0;i<count;i++) {
        axis=mat2(-.73737,.67549,-.67549,-.73737)*axis;
        vec2 delta=axis*sqrt((float(i)+.5)/float(count))*scale;
        sum+=texture(detailShadow,p+vec3(delta,0));
    }
    float light=sum/float(count);
    if(weight>=1. && broad==0.) return light;
    float wide=distantVisibility(n);
    // Keep local contact shadows even under soft canopy light.
    light=mix(light,wide*(.68+.32*light),broad);
    return mix(wide,light,weight);
}
