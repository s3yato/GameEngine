#version 330 core
#include "optics.glsl"
in vec2 uv;
out vec4 color;
uniform sampler2D source,tree;
uniform vec3 eye,sun,sunlight,horizon,zenith;
uniform mat4 vp;
uniform uint sampleIndex;
uniform int lampCount;
uniform vec3 lampPos[8],lampPower[8];
uint rng;
float random01(){
    rng=rng*747796405u+2891336453u;
    uint h=((rng>>((rng>>28u)+4u))^rng)*277803737u;
    return float((h>>22u)^h)*2.3283064e-10;
}
vec4 readNode(int i){return texelFetch(tree,ivec2(i&1023,i>>10),0);}
struct Hit {vec3 n;float t;int slot;};
Hit intersectScene(vec3 o,vec3 d,float limit,bool shadow){
    Hit hit=Hit(vec3(0),limit,-1);
    vec3 inv=mix(vec3(-1),vec3(1),greaterThanEqual(d,vec3(0)))/max(abs(d),vec3(1.e-8));
    int end=int(readNode(0).w),i=0;
    while(i<end){
        vec4 a=readNode(i),b=readNode(i+1);
        vec3 p=(a.xyz-.0002-o)*inv,q=(b.xyz+.0002-o)*inv;
        vec3 lo=min(p,q),hi=max(p,q);
        if(max(max(lo.x,lo.y),max(lo.z,.002))>min(min(hi.x,hi.y),min(hi.z,hit.t))){
            i=int(a.w);
            continue;
        }
        i+=2;
        for(int k=0;k<int(b.w);k++,i+=4){
            vec3 e=readNode(i+1).xyz,f=readNode(i+2).xyz;
            vec3 h=cross(d,f);
            float det=dot(e,h);
            if(abs(det)<1.e-7) continue;
            vec3 s=o-readNode(i).xyz;
            float u=dot(s,h)/det;
            if(u<0. || u>1.) continue;
            vec3 r=cross(s,e);
            float v=dot(d,r)/det;
            if(v<0. || u+v>1.) continue;
            float t=dot(f,r)/det;
            if(t<.003 || t>=hit.t) continue;
            hit=Hit(normalize(cross(e,f))*sign(det),t,i);
            if(shadow) return hit;
        }
    }
    return hit;
}
vec3 cosineRay(vec3 n){
    vec3 t=normalize(cross(n,abs(n.y)<.98?vec3(0,1,0):vec3(1,0,0)));
    float a=random01()*6.2831853,r=random01();
    return sqrt(1.-r)*n+sqrt(r)*(cos(a)*t+sin(a)*cross(n,t));
}
vec3 path(vec3 o,vec3 d){
    vec3 sum=vec3(0),weight=vec3(1);
    for(int bounce=0;bounce<4;bounce++){
        Hit hit=intersectScene(o,d,100.,false);
        if(hit.slot<0){
            // The forward pass already supplies directly visible skylight.
            if(bounce>0) sum+=weight*mix(horizon,zenith,clamp(d.y,0.,1.))*max(0.,d.y);
            break;
        }
        int i=hit.slot;
        vec4 m=readNode(i+3);
        if(m.w>.5){sum+=weight*m.rgb;break;}
        vec3 n=hit.n;
        o+=d*hit.t;
        if(readNode(i+2).w>.5 && abs(n.y)<.2){
            vec3 R,T;
            windowSlab(clamp(-dot(d,n),0.,1.),.012,vec3(31,14,9),R,T);
            float pr=clamp(R.g,.05,.95);
            if(random01()<pr){
                weight*=R/pr;
                d=reflect(d,n);
                o+=n*.009;
            }else{
                weight*=T/(1.-pr);
                vec3 bent=refract(d,n,1./1.52);
                o+=bent*(.012/max(.1,-dot(n,bent)));
            }
            continue;
        }
        o+=n*.009;
        float metal=clamp(readNode(i).w,0.,1.);
        vec3 albedo=clamp(m.rgb,0.,.94);
        vec3 energy=vec3(0);
        float nl=dot(n,sun);
        if(nl>0. && intersectScene(o,sun,150.,true).slot<0) energy+=sunlight*nl;
        if(lampCount>0){
            int j=min(lampCount-1,int(random01()*float(lampCount)));
            vec3 toLamp=lampPos[j]-o;
            float dist=max(.001,length(toLamp));
            vec3 l=toLamp/dist;
            if(dot(n,l)>0. && intersectScene(o,l,dist-.07,true).slot<0)
                energy+=lampPower[j]*float(lampCount)*dot(n,l)/(.1+dist*dist);
        }
        sum+=weight*albedo*(1.-metal)*energy*.318309886;
        weight*=albedo;
        vec3 next=cosineRay(n);
        if(random01()<metal){
            float rough=readNode(i+1).w;
            next=normalize(mix(reflect(d,n),next,rough*rough));
        }
        d=next;
        if(bounce>=1){
            float survive=clamp(max(weight.x,max(weight.y,weight.z)),.08,.94);
            if(random01()>survive) break;
            weight/=survive;
        }
    }
    return sum;
}
vec3 pos(ivec2 pixel,mat4 inv){
    vec2 st=(vec2(pixel)+.5)/vec2(textureSize(source,0));
    vec4 farPoint=inv*vec4(st*2.-1.,1,1);
    return (farPoint.xyz-eye*farPoint.w)*texelFetch(source,pixel,0).a;
}
void main(){
    ivec2 size=textureSize(source,0);
    ivec2 px=clamp(ivec2(uv*vec2(size)),ivec2(1),size-2);
    float z=texelFetch(source,px,0).a;
    color=vec4(0,0,0,z);
    if(z<=0. || z>60.) return;
    mat4 inv=inverse(vp);
    vec3 p=pos(px,inv);
    vec3 a=pos(px+ivec2(1,0),inv)-p,b=p-pos(px-ivec2(1,0),inv);
    vec3 c=pos(px+ivec2(0,1),inv)-p,d=p-pos(px-ivec2(0,1),inv);
    vec3 n=cross(dot(a,a)<dot(b,b)?a:b,dot(c,c)<dot(d,d)?c:d);
    if(dot(n,n)<1.e-16) return;
    n=normalize(n);
    if(dot(n,p)>0.) n=-n;
    rng=uint(px.x)+65537u*uint(px.y)+sampleIndex*7919u;
    vec3 origin=eye+p+n*(.016+.0009*z);
    vec3 light=vec3(0);
    for(int sampleId=0;sampleId<3;sampleId++){
        vec3 radiance=path(origin,cosineRay(n));
        float peak=max(radiance.x,max(radiance.y,radiance.z));
        light+=radiance/(1.+peak/.18);
    }
    color.rgb=light*((1.-smoothstep(42.,60.,z))/3.);
}
