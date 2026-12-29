#version 330 core
#include "ray_volume.glsl"
in vec2 uv;
layout(location=0) out vec4 radiance;
layout(location=1) out vec4 transmission;
uniform sampler2D source,film;
uniform sampler2DShadow shadowMap;
uniform mat4 vp,lightVP;
uniform vec3 eye,sun,sunlight,skyLight;
uniform vec4 medium; // extinction, datum, falloff, phase asymmetry
uniform vec2 banks;
uniform vec3 march; // distance, sun multiplier, sequence offset
uniform int steps,count;
uniform vec3 position[8],energy[8];

// World-space value noise, advected horizontally. Four samples share
// one evaluation. It remains continuous as the camera moves.
float hashFog(vec2 p) {
    vec3 q=fract(p.xyx*vec3(.1031,.1030,.0973));
    q+=dot(q,q.yzx+33.33);
    return fract((q.x+q.y)*q.z);
}
float fogBank(vec3 p) {
    vec2 x=p.xz*.145+vec2(banks.y,.26*banks.y)+p.y*vec2(.13,-.09);
    vec2 i=floor(x),f=fract(x);
    f=f*f*(3.-2.*f);
    return mix(mix(hashFog(i),hashFog(i+vec2(1,0)),f.x),
               mix(hashFog(i+vec2(0,1)),hashFog(i+1.),f.x),f.y);
}
void main() {
    // Use real surface depths at edges, never an interpolation between
    // foreground silhouettes and the sky.
    ivec2 size=textureSize(source,0);
    ivec2 pixel=ivec2(uv*vec2(size));
    float z=texelFetch(source,pixel,0).a;
    float water=textureLod(film,uv,0.).g;
    if(water<0.) z=-water;
    vec2 st=(vec2(pixel)+.5)/vec2(size);
    vec4 p=inverse(vp)*vec4(st*2.-1.,1,1);
    vec3 ray=p.xyz-eye*p.w;
    float distanceToSurface=z*length(ray);
    vec3 dir=normalize(ray);
    float end=min(march.x,distanceToSurface);
    vec3 bounce=vec3(1);
    if(gridParams.x>0. && distanceToSurface<38.) {
        bounce=mix(skyVisibility(eye+ray*z),vec3(1),smoothstep(24.,38.,distanceToSurface));
    }
    radiance=vec4(0,0,0,z);
    transmission=vec4(bounce,1);
    if(medium.x<=0.) return;
    float g=medium.w;
    float phase=(1.-g*g)*.07957747*pow(max(.002,1.+g*g-2.*g*dot(dir,sun)),-1.5);
    float jitter=fract(52.982*fract(dot(gl_FragCoord.xy,vec2(.06711,.005837)))+march.z);
    float ds=end/float(steps);
    vec3 start=eye+dir*(ds*jitter);
    vec3 q=(lightVP*vec4(start,1)).xyz*.5+.5;
    vec3 dq=(lightVP*vec4(dir*ds,0)).xyz*.5;
    vec3 sum=vec3(0);
    float pass=1.;
    float left=0.,right=banks.x>0.?fogBank(start):0.;
    for(int i=0;i<steps;i++,q+=dq) {
        vec3 samplePoint=start+dir*(float(i)*ds);
        float density=medium.x*(.26+.74*exp(-medium.z*max(0.,samplePoint.y-medium.y)));
        if(banks.x>0.) {
            if(i%4==0) {
                left=right;
                right=fogBank(samplePoint+dir*ds*4.);
            }
            float cloud=mix(left,right,float(i%4)*.25);
            density*=1.+banks.x*(smoothstep(.2,.82,cloud)*1.5-.65)
                     *exp(-.43*max(0.,samplePoint.y-medium.y));
        }
        float scattered=1.-exp(-density*ds);
        vec3 edge=abs(q-.5);
        float fade=smoothstep(.415,.5,max(edge.x,max(edge.y,edge.z)));
        float visibility=mix(texture(shadowMap,q),.32,fade);
        vec3 incoming=skyLight*.51+sunlight*(phase*visibility*march.y);
        for(int j=0;j<count;j++) {
            vec3 delta=samplePoint-position[j];
            incoming+=energy[j]*(.07957747/(.45+dot(delta,delta)));
        }
        sum+=pass*scattered*incoming;
        pass*=1.-scattered;
    }
    radiance.rgb=sum;
    transmission.a=pass;
}
