uniform samplerCube environmentMap,previousMap;
uniform vec3 probeCenter,previousCenter,probeBox;
uniform vec3 probeParams; // strength, highest mip, time blend

// Ray intersection with the proxy room. Fade the correction near its
// boundary so a surface crossing the box does not flip its reflection.
vec3 probeRay(vec3 point,vec3 direction,vec3 center) {
    if(any(lessThanEqual(probeBox,vec3(0)))) return direction;
    vec3 local=point-center;
    vec3 extent=abs(local)/probeBox;
    float edge=max(extent.x,max(extent.y,extent.z));
    if(edge>=1.) return direction;
    vec3 distance=(probeBox-sign(direction)*local)/max(abs(direction),vec3(.00001));
    float t=min(distance.x,min(distance.y,distance.z));
    return mix(normalize(local+t*direction),direction,smoothstep(.66,1.,edge));
}
vec3 environment(vec3 point,vec3 direction,float roughness) {
    float lod=clamp(roughness,0.,1.)*probeParams.y;
    vec3 radiance=textureLod(environmentMap,probeRay(point,direction,probeCenter),lod).rgb;
    if(probeParams.z<1.) {
        vec3 old=textureLod(previousMap,probeRay(point,direction,previousCenter),lod).rgb;
        radiance=mix(old,radiance,smoothstep(0.,1.,probeParams.z));
    }
    return radiance*probeParams.x;
}

uniform float probeDiffuse;
vec3 irradiance(vec3 n,vec3 fallback) {
    if(probeParams.x<=0. || probeDiffuse<=0.) return fallback;
    vec3 light=textureLod(environmentMap,n,probeParams.y).rgb;
    if(probeParams.z<1.) light=mix(textureLod(previousMap,n,probeParams.y).rgb,light,
                                   smoothstep(0.,1.,probeParams.z));
    return mix(fallback,probeParams.x*light,clamp(probeDiffuse,0.,1.));
}

// Integrate transmittance along an upward ray, widening the cone with
// roughness. The layer heights are world coordinates independent of the eye.
uniform sampler2D canopyMap;
uniform vec3 canopyParams,canopySky,canopyHorizon,canopySun,canopyLight;
vec3 canopyRadiance(vec3 point,vec3 direction,float roughness) {
    float opening=1.;
    vec2 start=point.xz*canopyParams.x+.5;
    float density=canopyParams.x*float(textureSize(canopyMap,0).x);
    if(roughness>=.9) {
        // For diffuse light a single broad footprint covers all layers.
        float span=canopyParams.z;
        vec4 h=vec4((canopyParams.y-point.y)/span)+vec4(0,1,2,3);
        vec2 st=start+direction.xz*span*canopyParams.x;
        vec4 trans=textureLod(canopyMap,st,log2(1.+density*span*.8));
        vec4 pass=mix(vec4(1),trans,smoothstep(-.5,.5,h));
        opening=pass.r*pass.g*pass.b*pass.a;
    } else for(int i=0;i<4;i++) {
        float h=canopyParams.y+float(i)*canopyParams.z-point.y;
        float distanceToLayer=max(0.,h)/max(.26,direction.y);
        vec2 st=start+direction.xz*distanceToLayer*canopyParams.x;
        float lod=log2(1.+density*distanceToLayer*(.008+.44*roughness*roughness));
        float transmission=textureLod(canopyMap,st,lod)[i];
        opening*=mix(1.,transmission,smoothstep(-.5,.5,h/canopyParams.z));
    }
    float up=smoothstep(.03,.76,direction.y);
    vec3 clear=mix(canopyHorizon,canopySky,up);
    // Broad forward scattering in the crown and diffuse return from
    // sunlit needles. Preserve indirect light in overcast conditions.
    float forward=pow(max(0.,dot(direction,canopySun)),6.);
    vec3 solar=canopyLight*max(0.,canopySun.y);
    clear+=solar*(.022+.16*forward);
    vec3 scattered=canopyHorizon*vec3(.28,.31,.23)
        +solar*vec3(.032,.036,.023)*(.76+.64*forward);
    return mix(scattered,clear,opening*(.32+.68*up))*smoothstep(-.38,.16,direction.y);
}
