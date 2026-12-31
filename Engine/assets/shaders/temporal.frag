#version 330 core
in vec2 uv;
out vec4 color;
uniform sampler2D source,past;
uniform sampler2D motionMap;
uniform bool reuse;

// Work in compressed HDR so a single bright specular pixel cannot dominate.
vec3 compressHDR(vec3 c) { return c/(1.+dot(c,vec3(.25,.5,.25))); }
void main() {
    ivec2 pixel=ivec2(gl_FragCoord.xy), size=textureSize(source,0);
    vec4 raw=texelFetch(source,pixel,0);
    color=raw;
    if(!reuse) return;
    vec3 velocity=texelFetch(motionMap,pixel,0).xyz;
    if(velocity.z<=0.) return;
    vec2 coord=uv+velocity.xy;
    if(any(greaterThanEqual(abs(coord-.5),vec2(.5)))) return;

    // Reject disocclusions. Limit remaining history using current local variance.
    float oldDepth=texelFetch(past,ivec2(coord*vec2(size)),0).a;
    float error=abs(oldDepth-velocity.z)/max(.1,velocity.z);
    if(error>.04) return;
    vec3 current=compressHDR(raw.rgb);
    vec3 mean=current,moment=current*current;
    const ivec2 offset[4]=ivec2[4](ivec2(-1,0),ivec2(1,0),ivec2(0,-1),ivec2(0,1));
    for(int i=0;i<4;i++) {
        vec3 c=compressHDR(texelFetch(source,clamp(pixel+offset[i],ivec2(0),size-1),0).rgb);
        mean+=c;
        moment+=c*c;
    }
    mean/=5.;
    vec3 deviation=sqrt(max(moment/5.-mean*mean,vec3(0.)));
    vec4 history=textureLod(past,coord,0.);
    // The nearest sample may be on the correct surface while the bilinear
    // footprint still straddles the previous silhouette.
    error=max(error,abs(history.a-velocity.z)/max(.1,velocity.z));
    vec3 old=compressHDR(history.rgb);
    vec3 extent=1.35*deviation+.001;
    old=clamp(old,min(current,mean-extent),max(current,mean+extent));
    float diff=abs(dot(current-old,vec3(.25,.5,.25)));
    float speed=length(velocity.xy*vec2(size));
    float moving=smoothstep(1.2,12.,speed);
    float weight=mix(.88,.42,smoothstep(.035,.21,diff))*(1.-smoothstep(.006,.026,error));
    weight*=1.-moving*mix(.18,.58,smoothstep(.016,.11,diff));
    vec3 result=mix(current,old,weight);
    color.rgb=result/max(.001,1.-dot(result,vec3(.25,.5,.25)));
}
