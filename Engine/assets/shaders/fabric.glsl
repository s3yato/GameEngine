// Material-space coordinates in metres keep the weave fixed to the load.
// Integrate subpixel detail out as the projected footprint grows.
vec2 fabricCut() {return bindPoint.xy+vec2(.57,-.81)*bindPoint.z;}
float yarnFilter(vec2 p) {
    vec2 span=fwidth(p);
    return 1.-smoothstep(.26,.65,max(span.x,span.y));
}
void expeditionCloth(inout vec3 n,inout float rough,inout float ao) {
    vec2 p=fabricCut();
    float wear=noise(p*15.)-.5;
    float nap=(noise(p*53.)-.5)*yarnFilter(p*24.);
    float fleck=(noise(p*190.)-.5)*yarnFilter(p*90.);
    float access=clamp(bindPoint.w,.15,1.);
    float relief;
    if(finishType==10) {
        vec2 yarn=p*vec2(555.,630.);
        float weave=yarnFilter(yarn)*sin(6.283*yarn.x)*cos(6.283*yarn.y);
        relief=.17*weave+.35*fleck+.22*nap;
        pigment*=1.+.23*wear+relief;
    } else {
        relief=.58*fleck+.32*nap;
        pigment*=1.+.48*wear+relief;
        pigment+=vec3(.084,.054,.028)*smoothstep(.13,.5,wear+relief*.45);
    }
    pigment*=pow(access,1.42);
    ao*=access;
    rough=clamp(rough+.16*relief+.09*wear,.24,.94);
    vec3 dx=dFdx(world),dy=dFdy(world);
    vec3 slope=dFdx(relief)*dx/max(.00001,length(dx))+dFdy(relief)*dy/max(.00001,length(dy));
    n=normalize(n-.31*slope);
}
