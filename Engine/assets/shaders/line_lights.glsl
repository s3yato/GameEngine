// Integral of cosine-weighted irradiance from a finite luminous segment.
// Specular uses the closest point on the tube to the reflected camera ray.
uniform int stripCount;
uniform vec3 stripLow,stripHigh;
uniform vec4 stripCenter[12],stripAxis[12],stripPower[12];
vec3 lineLighting(vec3 n,vec3 v,vec3 f0,float rough,float metal) {
    if(any(lessThan(world,stripLow)) || any(greaterThan(world,stripHigh))) return vec3(0);
    vec3 sum=vec3(0),ray=reflect(-v,n);
    for(int i=0;i<stripCount;i++) {
        vec3 delta=stripCenter[i].xyz-world;
        vec3 axis=stripAxis[i].xyz;
        float radius=stripAxis[i].w,h=stripCenter[i].w;
        float along=dot(delta,axis);
        vec3 radial=delta-axis*along;
        float r2=dot(radial,radial)+radius*radius;
        float gap=max(abs(along)-h,0.);
        float falloff=1.-(r2+gap*gap)*stripPower[i].w;
        if(falloff<=0.) continue;
        vec3 flux=stripPower[i].rgb*falloff*falloff;
        vec2 ends=along+vec2(-h,h);
        vec2 inv=inversesqrt(r2+ends*ends);
        vec2 arc=ends*inv;
        vec3 integral=radial*((arc.y-arc.x)/r2)+axis*(inv.x-inv.y);
        sum+=flux*pigment*(1.-metal)*max(dot(integral,n),0.)/PI;
        if(rough>.63) continue;
        float u=dot(axis,ray);
        float t=clamp((u*dot(delta,ray)-along)/max(1.-u*u,.0001),-h,h);
        vec3 hit=delta+axis*t;
        float invDist=inversesqrt(dot(hit,hit)+radius*radius);
        vec3 l=hit*invDist;
        float width=rough*rough+radius*invDist;
        float miss=1.-max(0.,dot(ray,l));
        float highlight=width*width/(width*width+miss*.5+.0001);
        sum+=flux*fresnel(max(f0,vec3(.043)),dot(n,v))*invDist*highlight*highlight
            *max(0.,dot(n,l))/max(.025,width);
    }
    return sum;
}
