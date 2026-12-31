#version 330 core
#include "environment.glsl"
in vec2 uv;
out vec4 color;
uniform sampler2D source, glow[5], backdrop, foreground;
uniform float exposure,bloom,sharpen;
uniform vec3 lens;
uniform mat4 vp;
uniform vec3 eye;
uniform sampler2D film;
uniform bool wet,occlusion;

#include "optics.glsl"
#include "transport.glsl"
uniform bool prepared;
uniform vec2 weather;
float rain(vec2 p,float seed) {
    p.x+=.12*p.y;
    p*=vec2(80.,3.7)*seed;
    p.y+=weather.x*4.3*seed;
    vec2 cell=floor(p);
    float h=fract(52.982*fract(dot(cell,vec2(.06711,.005837))));
    vec2 f=fract(p)-.5;
    float x=f.x-.72*(fract(h*57.)-.5);
    return smoothstep(.83,1.,h)*exp(-x*x*1280.-f.y*f.y*38.);
}
// Linear view depth is stored in the HDR alpha channel.
vec3 defocus(vec3 center,float z) {
    float radius=max(0.,abs(1.-lens.x/max(z,.001))-.025)*lens.y;
    if(radius<.00045) return center;
    vec2 resolution=vec2(textureSize(source,0));
    vec2 axis=vec2(1,0);
    float lod=clamp(log2(radius*resolution.y*.48),0.,4.);
    if(z>lens.x+.36 && radius*resolution.y>=4.) {
        vec2 scale=resolution/(4.*vec2(textureSize(backdrop,0)));
        vec4 farSum=textureLod(backdrop,uv*scale,0.);
        if(farSum.a>.001) return farSum.rgb/farSum.a;
    }
    vec3 sum=textureLod(source,uv,lod).rgb;
    float weight=1.;
    // The chosen mip covers almost half the blur radius per texel.
    // Sixteen spiral taps already overlap at this footprint.
    const int taps=16;
    for(int i=1;i<=taps;i++) {
        axis=mat2(-.73737,.67549,-.67549,-.73737)*axis;
        vec2 delta=axis*min(.032,radius)*sqrt(float(i)/float(taps));
        vec4 tap=textureLod(source,uv+delta*vec2(resolution.y/resolution.x,1),lod);
        float w=smoothstep(.65,.94,tap.a/min(z,lens.x*1.7));
        sum+=w*tap.rgb;
        weight+=w;
    }
    return mix(center,sum/weight,smoothstep(.00045,.0013,radius));
}
// A one-sample strand and a gap in the next pixel used to go through
// completely different filters. Reconstruct both sides of that boundary
// in linear light. Interior hair, eyelashes and skin keep their detail.
vec3 silhouette(vec3 center) {
    ivec2 size=textureSize(source,0);
    ivec2 p=ivec2(uv*vec2(size));
    float z=texelFetch(source,p,0).a;
    vec4 tag=texelFetch(film,p,0);
    bool distant=z>lens.x+.36;
    bool partial=tag.a<0.;
    // A reduced level detects depth edges over a 3-4 pixel footprint.
    float local=textureLod(source,uv,1.35).a;
    if(!partial && ((!distant && tag.r> -1.5) || abs(local-z)<.065))
        return defocus(center,textureLod(source,uv,0.).a);
    vec3 sum=vec3(0);
    float covered=0.;
    float total=0.;
    for(int i=0;i<9;i++) {
        ivec2 q=clamp(p+ivec2(i%3-1,i/3-1),ivec2(0),size-1);
        vec4 tap=texelFetch(source,q,0);
        vec4 layer=texelFetch(film,q,0);
        float weight=i==4?2.35:(i%2==0?.58:1.);
        total+=weight;
        if(tap.a>lens.x+.36) continue;
        if(layer.r> -1.5) {
            // At a junction with skin or clothing keep that surface intact.
            total-=weight;
            continue;
        }
        float coverage=1.+min(0.,layer.a);
        sum+=tap.rgb*weight*coverage;
        covered+=weight*coverage;
    }
    if(covered==0.) return defocus(center,z);
    vec3 background=defocus(center,max(z,lens.x*12.));
    vec3 sharp=(sum+(total-covered)*background)/total;
    // Keep fine hairs in focus. Beyond the focus plane feather the
    // silhouette with a wider filter, including fractional MSAA coverage.
    vec2 scale=vec2(size)/(4.*vec2(textureSize(foreground,0)));
    vec4 nearSum=textureLod(foreground,uv*scale,0.);
    float blur=smoothstep(.04,.19,abs(z-lens.x));
    return mix(sharp,nearSum.rgb+(1.-nearSum.a)*background,.68*blur);
}
// Smooth high-contrast edges along the local luminance contour.
float luma(vec3 c) {
    float y=dot(c,vec3(.21,.72,.07));
    return y/(1.+y);
}
vec3 antialias() {
    vec2 d=1./vec2(textureSize(source,0));
    vec3 c=texture(source,uv).rgb;
    float a=luma(texture(source,uv-d).rgb);
    float b=luma(texture(source,uv+vec2(d.x,-d.y)).rgb);
    float e=luma(texture(source,uv+vec2(-d.x,d.y)).rgb);
    float f=luma(texture(source,uv+d).rgb);
    float low=min(luma(c),min(min(a,b),min(e,f)));
    float high=max(luma(c),max(max(a,b),max(e,f)));
    if(high-low<max(.025,.12*high)) return c;
    vec2 dir=vec2(e+f-a-b,a+e-b-f);
    dir=d*clamp(dir/(min(abs(dir.x),abs(dir.y))+.04),-6.,6.);
    vec3 inner=.5*(textureLod(source,uv+dir/6.,0.).rgb+textureLod(source,uv-dir/6.,0.).rgb);
    vec3 outer=.5*inner+.25*(textureLod(source,uv+dir*.5,0.).rgb+textureLod(source,uv-dir*.5,0.).rgb);
    return luma(outer)<low || luma(outer)>high ? inner : outer;
}
void main() {
    vec3 c;
    if(sharpen>0.) {
        // The temporal resolve already handles edges. Restore a little
        // contrast on upsampling without negative lobes around highlights.
        vec2 d=1./vec2(textureSize(source,0));
        c=texture(source,uv).rgb;
        vec3 neighbours=texture(source,uv+d.xy*vec2(1,0)).rgb+texture(source,uv-d.xy*vec2(1,0)).rgb+
                        texture(source,uv+d.xy*vec2(0,1)).rgb+texture(source,uv-d.xy*vec2(0,1)).rgb;
        c+=sharpen*clamp(c*4.-neighbours,-c,c);
    } else c=antialias();
    if(!prepared) c=transport(c);
    if(lens.y>0.) {
        c=wet?silhouette(c):defocus(c,textureLod(source,uv,0.).a);
    }
    c+=bloom*(.12*texture(glow[0],uv).rgb+.16*texture(glow[1],uv).rgb+
        .21*texture(glow[2],uv).rgb+.24*texture(glow[3],uv).rgb+.27*texture(glow[4],uv).rgb);
    if(weather.y>0.) c+=weather.y*vec3(.58,.8,1.)*(rain(uv,1.)+.38*rain(uv,1.81));
    c*=exposure*(1.-.55*dot(uv-.5,uv-.5));
    if(occlusion) {
        float luma=dot(c,vec3(.2126,.7152,.0722));
        c=mix(vec3(luma),c,.87);
        c*=mix(vec3(.94,1.,1.04),vec3(1.08,1.02,.92),smoothstep(.04,.65,luma));
    }
    c=(c*(2.51*c+.03))/(c*(2.43*c+.59)+.14);
    float dither=fract(52.982*fract(dot(gl_FragCoord.xy,vec2(.06711,.005837))))-.5;
    color=vec4(pow(clamp(c,0.,1.),vec3(1./2.2))+dither*(1./255.+lens.z),1);
}
