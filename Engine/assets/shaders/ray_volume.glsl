uniform sampler3D rayGrid;
uniform vec3 gridOrigin;
uniform vec2 gridParams; // cells per metre, influence

// Traverse actual cell boundaries. Distances are in cell units, including
// the slab intersection when a ray starts outside the cached region.
vec4 traceGrid(vec3 origin,vec3 direction,float reach) {
    vec3 start=(origin-gridOrigin)*gridParams.x;
    vec3 size=vec3(textureSize(rayGrid,0));
    vec3 stepDir=mix(vec3(-1),vec3(1),greaterThanEqual(direction,vec3(0)));
    vec3 delta=1./max(abs(direction),vec3(.000001));
    vec3 a=-start*delta*stepDir,b=(size-start)*delta*stepDir;
    vec3 lo=min(a,b),hi=max(a,b);
    float t=max(max(lo.x,lo.y),max(lo.z,0.))+.0001;
    float end=min(min(hi.x,hi.y),min(hi.z,reach*gridParams.x));
    if(t>=end) return vec4(0);
    vec3 cell=floor(start+t*direction);
    vec3 crossing=(cell+.5+.5*stepDir-start)*delta*stepDir;
    for(int i=0;i<80;i++) {
        if(t>=end || any(lessThan(cell,vec3(0))) || any(greaterThanEqual(cell,size))) break;
        vec4 hit=texelFetch(rayGrid,ivec3(cell),0);
        if(hit.a>.5) return vec4(hit.rgb,t/gridParams.x);
        t=min(crossing.x,min(crossing.y,crossing.z));
        vec3 axis=step(crossing,vec3(t));
        cell+=axis*stepDir;
        crossing+=axis*delta;
    }
    return vec4(0);
}

// A widening ray samples premultiplied albedo and occupancy mips.
// Cone footprints are fixed in the world so camera turns cannot rotate them.
vec4 cone(vec3 p,vec3 dir,vec3 scale) {
    vec4 result=vec4(0);
    float t=1.6;
    for(int i=0;i<5;i++) {
        vec4 hit=textureLod(rayGrid,(p+t*dir)*scale,float(i)*.78+.22);
        result+=hit*(1.-result.a);
        t*=1.77;
    }
    return result;
}
vec3 skyVisibility(vec3 point) {
    vec3 p=(point-gridOrigin)*gridParams.x;
    vec3 size=vec3(textureSize(rayGrid,0));
    vec3 edge=min(p,size-p);
    float border=smoothstep(0.,5.,min(edge.x,min(edge.y,edge.z)));
    if(border<=0.) return vec3(1);
    vec3 scale=1./size;
    vec4 hit=.25*(cone(p,vec3(.8,.6,0),scale)+cone(p,vec3(-.8,.6,0),scale)
                 +cone(p,vec3(0,.6,.8),scale)+cone(p,vec3(0,.6,-.8),scale));
    return vec3(1)+gridParams.y*border*(.55*hit.rgb-.46*hit.a);
}
