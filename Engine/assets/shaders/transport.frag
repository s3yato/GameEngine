#version 330 core
#include "environment.glsl"
#include "ray_volume.glsl"
in vec2 uv;
out vec4 color;
uniform sampler2D source,film;
uniform bool wet,occlusion;
uniform vec3 lens,eye;
uniform mat4 vp;
#define HAS_VOLUME
#include "optics.glsl"
#include "transport.glsl"

uniform sampler2D airLight,airFilter;
uniform bool integrated;
uniform float airDensity,airRange;
// Depth-aware reconstruction keeps bright columns of mist behind the
// player. Fall back to local extinction on subpixel foreground features.
vec3 integrate(vec3 c,float depth) {
    ivec2 size=textureSize(airLight,0);
    vec2 pos=uv*vec2(size);
    ivec2 corner=ivec2(pos);
    // Quadratic B-spline, normalized again after rejecting depth edges.
    vec2 f=fract(pos),lo=.5*(1.-f)*(1.-f),hi=.5*f*f;
    vec2 weights[3]=vec2[3](lo,1.-lo-hi,hi);
    vec3 light=vec3(0),multiplier=vec3(0);
    float total=0.;
    for(int i=0;i<9;i++) {
        ivec2 offset=ivec2(i%3,i/3);
        ivec2 pixel=clamp(corner+offset-1,ivec2(0),size-1);
        vec4 a=texelFetch(airLight,pixel,0),b=texelFetch(airFilter,pixel,0);
        vec2 wt=vec2(weights[offset.x].x,weights[offset.y].y);
        float relative=abs(a.a-depth)/(.12+.09*depth);
        float w=wt.x*wt.y/(1.+relative*relative*relative*relative);
        total+=w;
        light+=a.rgb*w;
        multiplier+=b.rgb*(b.a*w);
    }
    float pass=exp(-airDensity*min(depth,airRange));
    vec3 fallback=c*pass+canopyHorizon*(1.-pass)*.51;
    return mix(fallback,(light+c*multiplier)/max(total,1.e-7),smoothstep(.0001,.02,total));
}
uniform sampler2D pathLight;
uniform bool tracing;
vec3 gatherPaths(float depth){
    vec2 size=vec2(textureSize(pathLight,0));
    vec2 center=uv*size-.5;
    vec3 sum=vec3(0);
    float total=0.;
    for(int j=-3;j<=3;j++) for(int i=-3;i<=3;i++){
        vec2 pixel=floor(center+.5)+vec2(i,j);
        vec4 hit=textureLod(pathLight,(pixel+.5)/size,0.);
        float dz=(hit.a-depth)/(.035+.021*depth);
        vec2 delta=pixel-center;
        float w=exp(-.15*dot(delta,delta))/(1.+dz*dz*dz*dz);
        sum+=hit.rgb*w;
        total+=w;
    }
    return sum/max(total,.25);
}
void main() {
    vec4 raw=textureLod(source,uv,0.);
    vec3 c=transport(raw.rgb);
    if(tracing && raw.a<60.){
        vec3 receiver=clamp(sqrt(max(raw.rgb,vec3(0)))*1.25,.045,.78);
        c+=.42*receiver*gatherPaths(raw.a);
    }
    if(integrated) {
        float water=textureLod(film,uv,0.).g;
        c=integrate(c,water<0.?-water:raw.a);
    }
    color=vec4(c,raw.a);
}
