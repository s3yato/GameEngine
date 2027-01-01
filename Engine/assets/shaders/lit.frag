#version 330 core
#include "environment.glsl"
in vec3 world,N;
centroid in vec2 texcoord;
uniform float tileMetres;
uniform float grain,foliage,diffusionScale,fadeDistance;
uniform sampler2D skyAccess,cover,coverNormal;
uniform bool layered,corolla,fiberRibbon;
uniform float translucency;
uniform float accessScale;
uniform sampler2D albedo,normalMap,glossMap;
uniform vec3 surface;
uniform vec3 finish;
uniform vec4 bruise;
#ifdef LANDSCAPE_PASS
// Natural lighting only. All other materials use the general program.
const vec3 detailParams=vec3(0);
const bool faceDetail=false,matteFiber=false;
const int lightCount=0,mode=0,worldLights=0;
#else
uniform int lightCount,worldLights;
#ifdef FACE_PASS
const bool faceDetail=true,matteFiber=false;
const vec3 detailParams=vec3(0);
const int mode=0;
#elif defined(FIBER_PASS)
const bool faceDetail=false,matteFiber=false;
const vec3 detailParams=vec3(0,0,1);
const int mode=0;
#else
const bool faceDetail=false;
uniform vec3 detailParams;
uniform bool matteFiber;
uniform int mode;
#endif
#endif
vec3 pigment;
uniform bool contactShadows,footShadows;
uniform vec3 contacts[2];
layout(location=0) out vec4 color;
layout(location=1) out vec4 film;
layout(location=2) out vec4 motion;
in vec3 priorClip;
uniform vec2 pixelSize;
uniform vec2 storm;
uniform float time;
uniform vec3 footfalls[2];
in vec4 bindPoint;
in float skinStrain;
uniform vec3 expression;
uniform bool puddles;
uniform mat4 headFrame;
float falloff(vec3 p) {return exp(-dot(p,p));}
float hash(vec2 p);
vec2 impacts(vec2 p) {
    vec2 cell=floor(p);
    float t=fract(time*1.85+hash(cell));
    vec2 d=fract(p)-.25-.5*vec2(hash(cell+7.),hash(cell+14.));
    float wave=length(d)-.24*t;
    return d*sin(wave*140.)*exp(-wave*wave*850.)*(1.-t);
}
uniform vec3 eye,sun,sunlight,zenith,horizon,base,emission;
uniform vec3 positions[8],intensities[8];
uniform vec2 mr;
uniform float fog,fogStart;
uniform float fillResponse;
// A broad cone sees the upper hemisphere even at grazing incidence.
// Include ground return below the horizon instead of sampling another
// portion of the forest each time the reflection probe is refreshed.
vec3 localFill(vec3 direction,float access) {
    vec3 axis=normalize(vec3(direction.x,max(.18,direction.y+.22),direction.z));
    vec3 skyLight=canopyRadiance(world,axis,.94);
    vec3 groundLight=(horizon+sunlight*max(sun.y,0.)*.065)*vec3(.18,.15,.106)*access;
    return mix(groundLight,skyLight,smoothstep(-.86,.48,direction.y));
}
uniform mat4 keyVP;
uniform int keyIndex;
uniform float keyScale,keySlope;
uniform sampler2DShadow keyShadow;
uniform sampler2D keyDepth;

float keyVisibility(vec3 direction) {
    vec4 clip=keyVP*vec4(world,1.);
    if(clip.w<=.2 || clip.w>=8.) return 1.;
    vec3 q=clip.xyz/clip.w*.5+.5;
    float edge=max(abs(q.x-.5),abs(q.y-.5));
    if(edge>=.5) return 1.;
    float texel=1./float(textureSize(keyDepth,0).x);
    float cosine=clamp(abs(dot(normalize(N),direction)),.2,1.);
    float slope=keySlope*texel*sqrt(1.-cosine*cosine)/(cosine*clip.w);
    // Perspective depth for a .2 to 8 m frustum is affine in 1/z.
    float bias=.00022/(clip.w*clip.w)+slope;
    // Two interleaved rings. Use fixed offsets so the filter remains
    // stable under camera motion, including in the reflected view.
    const vec2 taps[8]=vec2[8](
        vec2(.32,.08),vec2(-.08,.32),vec2(-.32,-.08),vec2(.08,-.32),
        vec2(.53,.67),vec2(-.67,.53),vec2(-.53,-.67),vec2(.67,-.53));
    float blockers=0.,gap=0.;
    for(int i=4;i<8;i++) {
        float z=textureLod(keyDepth,q.xy+texel*taps[i]*2.,0.).r;
        float dz=q.z-z;
        if(dz>bias+slope*1.71) { blockers+=1.; gap+=dz; }
    }
    float radius=clamp(keyScale*4.875*gap/max(blockers,1.),1.35*texel,9.*texel);
    float sum=0.;
    q.z-=bias+slope*radius/texel;
    for(int i=0;i<8;i++)
        sum+=texture(keyShadow,vec3(q.xy+taps[i]*radius,q.z));
    return mix(.22+.78*sum/8.,1.,smoothstep(.38,.49,edge));
}
float keyFactor;
vec3 lightEnergy(int i,vec3 direction,float access) {
    vec3 energy=intensities[i];
    if(i==keyIndex) energy*=keyFactor;
    if(i<worldLights || fillResponse<=0.) return energy;
    if(canopyParams.x<=0. && probeParams.x<=0.) return energy;
    vec3 incoming=canopyParams.x>0.?localFill(direction,access):environment(world,direction,.72);
    float opening=access;
    if(accessScale>0.) {
        vec2 st=(world.xz+direction.xz*3.2)*accessScale+.5;
        opening=mix(access,textureLod(skyAccess,st,3.).r,.68);
    }
    vec3 response=sqrt(clamp(incoming/vec3(.118,.15,.167),.09,2.25));
    response*=.38+.78*opening;
    return energy*mix(vec3(1),response,fillResponse);
}
uniform mat4 lightVP,vp;
uniform sampler2DShadow shadowMap;
uniform sampler2D mirror;
const float PI=3.14159265;

float hash(vec2 p) {
    vec3 q=fract(p.xyx*vec3(.1031,.1030,.0973));
    q+=dot(q,q.yzx+33.33);
    return fract((q.x+q.y)*q.z);
}
float noise(vec2 p) {
    vec2 i=floor(p),f=fract(p);
    f=f*f*(3.-2.*f);
    return mix(mix(hash(i),hash(i+vec2(1,0)),f.x),
               mix(hash(i+vec2(0,1)),hash(i+1.),f.x),f.y);
}
#include "optics.glsl"
#include "architecture.glsl"
#include "fabric.glsl"
uniform sampler2D panorama;
uniform float skyRotation;
uniform vec3 skyGain;
uniform bool hasPanorama;
vec3 sky(vec3 d,float blur) {
    if(hasPanorama) {
        float azimuth=dot(d.xz,d.xz)>.000001?atan(d.x,-d.z):0.;
        vec2 st=vec2(azimuth*.15915494+skyRotation,.5+.31830989*asin(clamp(d.y,0.,1.)));
        // Explicit LOD avoids an artificial blurred meridian at longitude wrap.
        vec3 radiance=textureLod(panorama,st,blur*9.).rgb*skyGain;
        vec3 low=citySkyline?mix(zenith*.31,horizon*.52,smoothstep(-.032,.034,d.y)):horizon;
        vec3 c=mix(low,radiance,smoothstep(.014,.092,d.y));
        float haze=storm.x*.72;
        c=mix(c,mix(horizon,zenith,smoothstep(.04,.7,d.y)),haze);
        if(citySkyline && d.y>0. && d.y<.19 && blur==0.) c=cityHorizon(c,d);
        return c*mix(.08,1.,smoothstep(-.18,.06,d.y));
    }
    float a=max(dot(d,sun),0.);
    vec3 c=mix(horizon,zenith,1.-exp(-5.*max(d.y,0.)));
    c+=sunlight*(.15*pow(a,9.)+.36*pow(a,130.));
    if(d.y>0. && blur==0.) {
        vec2 p=d.xz/(d.y+.04)*1.6+time*.008;
        float clouds=noise(p)+.5*noise(p*2.7)+.25*noise(p*6.)+.125*noise(p*13.);
        c=mix(c,horizon*.85+sunlight*.09,.36*smoothstep(.94,1.48,clouds)*smoothstep(0.,.16,d.y));
        c+=sunlight*8.*smoothstep(.99987,.99991,a)*smoothstep(.38,1.,sunlight.r);
        if(citySkyline && d.y<.19) c=cityHorizon(c,d);
    }
    return c*mix(.08,1.,smoothstep(-.18,.06,d.y));
}
float distantVisibility(vec3 n) {
    vec3 p=(lightVP*vec4(world,1)).xyz*.5+.5;
    vec3 boundary=abs(p-.5);
    float fade=smoothstep(.404,.497,max(boundary.x,max(boundary.y,boundary.z)));
    if(fade>=1.) return 1.;
    p.z-=.00018+.00055*(1.-max(dot(n,sun),0.));
    float sum=0.;
    if(surface.x>0.) {
        vec2 axis=vec2(1,0);
        for(int i=0;i<16;i++) {
            axis=mat2(-.73737,.67549,-.67549,-.73737)*axis;
            vec2 delta=axis*sqrt(float(i))*3.1/vec2(textureSize(shadowMap,0));
            sum+=texture(shadowMap,p+vec3(delta,-.0012));
        }
        return mix(sum/16.,1.,fade);
    }
    for(int i=-1;i<=1;i++) for(int j=-1;j<=1;j++)
        sum+=texture(shadowMap,p+vec3(vec2(i,j)/vec2(textureSize(shadowMap,0)),0));
    return mix(sum/9.,1.,fade);
}
#include "sun_shadows.glsl"
vec3 fresnel(vec3 f,float x) {
    return f+(1.-f)*pow(clamp(1.-x,0.,1.),5.);
}
// Cook-Torrance, GGX normal distribution and Schlick-GGX masking.
vec3 direct(vec3 n,vec3 v,vec3 l,vec3 f0,float rough,float metal) {
    vec3 h=normalize(l+v);
    float nl=max(dot(n,l),0.), nv=max(dot(n,v),.001), nh=max(dot(n,h),0.);
    float a2=max(rough*rough*rough*rough,1e-5);
    float t=nh*nh*(a2-1.)+1.;
    float D=a2/(PI*t*t);
    // Height-correlated Smith visibility for GGX, including 1/(4 NoL NoV).
    float sigmaV=nl*sqrt(nv*nv*(1.-a2)+a2);
    float sigmaL=nv*sqrt(nl*nl*(1.-a2)+a2);
    float vis=.5/max(sigmaV+sigmaL,1e-6);
    vec3 F=fresnel(f0,dot(h,v));
    // Approximate scattering by widening the red diffuse lobe at the terminator.
    vec3 wrap=surface.x*vec3(.39,.17,.10);
    vec3 diffuse=max((dot(n,l)+wrap)/(1.+wrap),vec3(0));
    return (1.-F)*(1.-metal)*pigment*diffuse/PI + D*vis*F*nl;
}
#include "line_lights.glsl"
// World projection keeps grain at a fixed scale across differently
// sized rocks. Project the slopes of each normal map onto the tangent plane.
vec3 projectColor(sampler2D tex,vec3 p,vec3 w) {
    return texture(tex,p.zy).rgb*w.x+texture(tex,p.xz).rgb*w.y+texture(tex,p.xy).rgb*w.z;
}
vec3 projectSlope(sampler2D tex,vec3 p,vec3 w) {
    vec2 a=texture(tex,p.zy).rg*2.-1.;
    vec2 b=texture(tex,p.xz).rg*2.-1.;
    vec2 c=texture(tex,p.xy).rg*2.-1.;
    return vec3(0.,a.y,a.x)*w.x+vec3(b.x,0.,b.y)*w.y+vec3(c,0.)*w.z;
}
vec2 waves(float skylightAccess,float mask) {
    // Take derivatives in uniform control flow, before the dry pixels exit.
    float footprint=max(length(dFdx(world)),length(dFdy(world)));
    if(mask<=0. || footprint>=.065) return vec2(0);
    vec2 ripple=storm.x*skylightAccess*skylightAccess*(impacts(world.xz*3.)+impacts(world.zx*4.3).yx);
    for(int i=0;i<2;i++) {
        float age=time-footfalls[i].z;
        if(age>=0. && age<.64) {
            vec2 delta=world.xz-footfalls[i].xy;
            float front=length(delta)-age*.85-.06;
            ripple+=delta*.38*sin(front*88.)*exp(-front*front*135.)*(1.-age/.64);
        }
    }
    // Small rain rings lose contrast below pixel resolution.
    ripple*=1.-smoothstep(.012,.065,footprint);
    return ripple;
}
#include "trail.glsl"
#if !defined(LANDSCAPE_PASS) && !defined(FOLIAGE_PASS)
#include "hair.glsl"
#include "hair_coverage.glsl"
#endif
// Retain the same lights, sky, shadows and weather on both variants.
#if defined(FACE_PASS) || defined(FIBER_PASS)
#define finishType 0
#define layered false
#define foliage 0.
#define puddles false
#endif
#ifdef FACE_PASS
#define fiberRibbon false
#elif defined(FIBER_PASS)
#define fiberRibbon true
#define surface vec3(0.)
#define finish vec3(0.,0.,1.)
#define grain 0.
#endif
void main() {
    film=vec4(0);
    // Store UV delta rather than absolute UV to retain subpixel precision in FP16.
    motion=vec4(0);
    if(priorClip.z>0.) {
        vec2 priorUV=.5+.5*priorClip.xy/priorClip.z;
        motion=vec4(priorUV-gl_FragCoord.xy*pixelSize,priorClip.z,1.);
    }
    vec3 v=normalize(eye-world);
    if(mode==1) {
        color=vec4(sky(-v,0.),250.);
        return;
    }
    float dist=length(eye-world);
    vec3 n=normalize(N);
    float skylightAccess=1.,contact=1.,groundGap=10.;
    if(accessScale>0.) {
        vec4 field=texture(skyAccess,world.xz*accessScale+.5);
        float height=world.y-(field.b*255.-128.)/24.;
        groundGap=height;
        skylightAccess=mix(.19+.81*field.r,1.,smoothstep(2.,12.,height));
        contact=mix(field.g,1.,smoothstep(.0,.76,height));
        contact*=mix(.24+.76*field.a,1.,smoothstep(.0,.36,height));
    }
    vec3 c;
#ifndef FOLIAGE_PASS
    if(mode==3) {
        vec2 ripple=waves(skylightAccess,storm.y);
        // Negative linear view depth tags the sheet. Slopes reconstruct
        // the normal without spending a third channel on a near-constant Y.
        film=vec4(ripple.x,-1./gl_FragCoord.w,ripple.y,storm.y);
        return;
    }
    if(mode==0 && matteFiber) {
        film=vec4(-2.,.5,.5,0.);
        c=base*(vec3(.39,.34,.31)+.17*sunlight*visibility(n)*abs(dot(n,sun)));
    } else if(mode==0 && foliage>0.) {
#else
    {
#endif
        vec4 leaf=texture(albedo,texcoord);
#ifndef LANDSCAPE_PASS
        if(leaf.a<detailParams.x) discard;
#endif
        vec3 tint=base*pow(leaf.rgb,vec3(2.2));
        vec3 coord=(lightVP*vec4(world,1)).xyz*.5+.5;
        float light=texture(shadowMap,coord-vec3(0,0,.00048));
        light=mix(light,.4,smoothstep(.43,.5,max(abs(coord.x-.5),abs(coord.y-.5))));
        light=leafVisibility(light);
        float forward=pow(max(0.,dot(-v,sun)),4.);
        float scatter=.18+.49*abs(dot(n,sun))+.56*forward;
        tint=mix(vec3(dot(tint,vec3(.2126,.7152,.0722))),tint,.72);
        tint*=mix(vec3(.86,.95,1.),vec3(1.38,1.14,.67),forward*light);
        float variation=noise(world.xz*.61);
        tint*=mix(vec3(.74,.87,.82),vec3(1.38,1.14,.79),variation);
        float sheen=pow(max(0.,dot(reflect(-v,n),sun)),28.);
        c=tint*(.27+.73*texcoord.y)*(mix(zenith,horizon,.35)*skylightAccess+sunlight*light*scatter*.36);
        c+=sunlight*light*sheen*storm.y*.046*texcoord.y;
        if(citySkyline && dist<40.) {
            for(int i=0;i<worldLights;i++) {
                vec3 delta=positions[i]-world;
                float r2=dot(delta,delta)+1.;
                c+=tint*intensities[i]*(.14+.24*abs(dot(n,delta)*inversesqrt(r2)))/r2;
            }
        }
        if(translucency>0. && !corolla) {
            // Light through a lamina is greener than the diffuse reflection.
            // Orient the wax film towards the viewer on either side.
            vec3 normal=dot(n,v)<0.?-n:n;
            float facing=clamp(dot(normal,v),0.,1.);
            float transmission=max(0.,-dot(normal,sun));
            float wrap=.35+.65*max(0.,n.y);
            float thin=clamp(translucency,0.,1.)*(.25+.75*texcoord.y);
            vec3 through=tint*vec3(1.43,1.26,.51)*thin;
            c+=through*(sunlight*light*transmission*(.13+.44*forward)
                        +skylightAccess*mix(zenith,horizon,.41)*wrap*.52);
            vec3 reflectedSky=reflect(-v,normal);
            float filmWeight=.023+.21*pow(1.-facing,4.);
            float exposure=smoothstep(-.19,.82,reflectedSky.y);
            c+=storm.y*thin*skylightAccess*filmWeight*exposure*mix(horizon,zenith,.52);
        }
        if(corolla) {
            float rim=smoothstep(.72,1.,texcoord.x);
            float back=smoothstep(-.2,.25,-dot(n,v));
            vec3 petals=mix(base,vec3(.98,.61,.56),rim*.62+back*.23);
            // Pale inner throat with irregular dark nectar guides. The
            // petal normal follows the flower as the stem bends.
            vec2 cell=vec2(texcoord.x*6.,n.y*4.+n.x*2.);
            float detail=1.-smoothstep(.26,.86,length(fwidth(cell)));
            vec2 id=floor(cell);
            vec2 st=fract(cell)-.32-.36*vec2(hash(id),hash(id+1.));
            float spot=(1.-smoothstep(.06,.21,length(st)))*step(.4,hash(id+2.));
            float throat=back*smoothstep(.26,.67,texcoord.x);
            petals=mix(petals,vec3(1.,.72,.59),throat*.77);
            petals*=1.-vec3(.62,.85,.67)*throat*spot*detail;
            vec3 ambient=mix(zenith,horizon,.32)*skylightAccess;
            float transmission=.19+.56*forward+.25*max(0.,dot(n,sun));
            c=petals*(ambient*(.5+.32*n.y+.22*rim)+sunlight*light*transmission*.34)
                *(.38+.62*texcoord.x)*(1.-.32*back);
        }
    }
#ifndef FOLIAGE_PASS
    else if(mode==2) {
        vec2 p=world.xz*vec2(1.7,7.);
        float wave=noise(p+time*.45)+.5*noise(p*2.6-time*.7)+.25*noise(p*5.2+time);
        vec2 ripple=vec2(noise(p*.6-time*.2)-.5,wave-.875);
        vec4 clip=vp*vec4(world,1);
        vec2 uv=clip.xy/clip.w*.5+.5;
        vec3 reflection=texture(mirror,uv+ripple*vec2(.012,.035)).rgb;
        n=normalize(vec3(ripple.x*.12,1.,ripple.y*.21));
        float f=.18+.82*pow(clamp(1.-dot(n,v),0.,1.),4.);
        c=mix(vec3(.006,.036,.055),reflection,f);
        c+=sunlight*pow(max(dot(reflect(-v,n),sun),0.),650.)*visibility(n);
    } else {
        float metal=clamp(mr.x,0.,1.),rough=clamp(mr.y,.07,1.);
        // Keep authored UVs for window layout and use metric coordinates
        // for independent surface maps on axis-aligned architecture.
        vec3 geometric=n;
        vec2 mapUV=texcoord;
        if(tileMetres>0.) {
            vec3 a=abs(geometric);
            if(a.y>=max(a.x,a.z)) mapUV=vec2(world.x,-sign(n.y)*world.z);
            else if(a.x>a.z) mapUV=vec2(-sign(n.x)*world.z,world.y);
            else mapUV=vec2(sign(n.z)*world.x,world.y);
            mapUV/=tileMetres;
        }
        bool trail=finishType==12 && layered && surface.z>0.;
        if(trail) mapUV=trailUV(v,dist);
#ifdef FIBER_PASS
        // Visibility is purely geometric. No discard, even for an edge
        // sample, so hidden ribbons can be culled by early depth tests.
        pigment=base;
#else
        vec4 sampleColor=texture(albedo,mapUV);
#ifndef LANDSCAPE_PASS
        if(clipped(sampleColor.a,detailParams.x,mapUV,detailParams.z>0. && !fiberRibbon)) discard;
#endif
        pigment=base*pow(sampleColor.rgb,vec3(2.2));
#ifndef LANDSCAPE_PASS
        if(detailParams.z>0.) {
            if(dot(n,v)<0.) n=-n;
            if(!fiberRibbon && detailParams.x>0.) pigment=cardPigment(sampleColor.rgb,mapUV);
        }
#endif
        pigment=mix(vec3(dot(pigment,vec3(.2126,.7152,.0722))),pigment,finish.z);
#endif
        float moss=0.,verge=0.,basin=0.;
#ifdef FIBER_PASS
        if(dot(n,v)<0.) n=-n;
        float materialAO=1.;
#else
        if(trail) {
            trailSurface(mapUV,sampleColor,dist,n,rough,contact,verge,basin);
        } else if(layered && finishType!=5) {
            vec3 w=abs(n);
            w*=w; w*=w; w/=max(.001,w.x+w.y+w.z);
            vec3 p=world*.61;
            vec3 q=world*.94;
            vec3 stone=projectColor(albedo,p,w);
            vec3 green=projectColor(cover,q,w);
            vec2 patch=world.xz+world.y*vec2(.36,.52);
            float coverNoise=.51*noise(patch*2.7)+.33*noise(patch*12.)+.16*noise(patch*55.);
            float growth=.47*n.y+.86*coverNoise+.23*texcoord.y+.18*green.g;
            moss=smoothstep(.78,.97,growth);
            vec3 granite=base*pow(stone,vec3(2.2))*(.81+.42*texcoord.y);
            vec3 mat=pow(green,vec3(2.2))*vec3(.75,.98,.46);
            pigment=mix(granite,mat,moss);
            vec3 slope=mix(projectSlope(normalMap,p,w)*.85,projectSlope(coverNormal,q,w)*.72,moss);
            n=normalize(n+slope-n*dot(n,slope));
            rough=mix(.72,.96,moss);
            contact=mix(contact,1.,smoothstep(.0,.47,texcoord.x)*.64);
        } else if(surface.y!=0.) {
            vec3 dx=dFdx(world),dy=dFdy(world);
            vec2 ux=dFdx(mapUV),uy=dFdy(mapUV);
            vec3 a=cross(dy,n),b=cross(n,dx);
            vec3 t=a*ux.x+b*uy.x, bt=a*ux.y+b*uy.y;
            float scale=inversesqrt(max(1.e-16,max(dot(t,t),dot(bt,bt))));
            vec3 map=texture(normalMap,mapUV).xyz*2.-1.;
            n=normalize(n*map.z+surface.y*scale*(t*map.x+bt*map.y));
        }
        if(finishType==5 && layered) {
            // Use the terrain height field for the damp band. Keep the
            // growth in world space across seams between the root meshes.
            vec2 patch=world.xz+world.y*vec2(.73,-.47);
            float broken=.49*noise(patch*2.7)+.33*noise(patch*11.)+.18*noise(patch*54.);
            float crevice=.5-dot(sampleColor.rgb,vec3(.26,.64,.1));
            float damp=1.-smoothstep(.05,1.94,groundGap);
            float shade=dot(normalize(N),vec3(-.69,.48,.41));
            float growth=broken+.39*damp+.14*shade+.14*crevice+.085*n.y;
            moss=smoothstep(.72,.93,growth);
            vec3 w=abs(normalize(N));
            w*=w; w*=w; w/=max(.001,w.x+w.y+w.z);
            vec3 q=world*1.46;
            vec3 coat=projectColor(cover,q,w);
            vec3 slope=projectSlope(coverNormal,q,w);
            vec3 mat=pow(coat,vec3(2.2))*vec3(.99,1.26,.51);
            float lichen=smoothstep(.66,.79,broken+.08*shade);
            pigment*=vec3(1.25,1.03,.86)*(.89+.41*noise(patch*.87));
            pigment=mix(pigment,vec3(.23,.26,.17),lichen*.67);
            pigment=mix(pigment,mat,moss);
            n=normalize(mix(n,normalize(N),.55*moss)+moss*.71*(slope-n*dot(n,slope)));
            rough=mix(rough,.98,moss);
            contact=mix(contact,1.,.51*moss);
        }
        float materialAO=1.;
        if(surface.z<0.) {
            vec3 orm;
            if(layered && finishType!=5) {
                vec3 w=abs(normalize(N));
                w*=w; w*=w; w/=max(.001,w.x+w.y+w.z);
                orm=projectColor(glossMap,world*.61,w);
            } else orm=texture(glossMap,mapUV).rgb;
            materialAO=mix(orm.r,1.,moss);
            rough=mix(clamp(orm.g,.08,1.),rough,.24+.76*moss);
            metal=mix(orm.b,metal,moss);
        }
        if(surface.z>0. && !trail) rough=clamp(rough-.29*texture(glossMap,mapUV).r,.21,.9);
        if(grain>0.) {
            vec2 p=vec2(world.x+.63*world.z,world.y+.81*world.z);
            float detail=.45*noise(p*3.)+.30*noise(p*15.)+.25*noise(p*68.)-.5;
            pigment*=1.+grain*detail*1.6;
            rough=clamp(rough+grain*detail,.1,1.);
            vec3 gradient=dFdx(detail)*normalize(dFdx(world))+dFdy(detail)*normalize(dFdy(world));
            n=normalize(n-grain*gradient*.46);
        }
#ifndef LANDSCAPE_PASS
        if(finishType==8 || finishType==9) {
            vec3 p=transpose(mat3(model))*(world-model[3].xyz);
            vec2 cut=p.xz+vec2(.67,-.56)*p.y;
            float soil=(1.-smoothstep(.19,.62,p.y))*(.2+.65*noise(cut*14.));
            if(finishType==8) {
                pigment=mix(pigment,vec3(.075,.067,.058),.57*soil);
                rough+=.21*soil;
            }
            vec2 drops=cut*118.;
            float fade=yarnFilter(drops)*storm.y;
            vec2 id=floor(drops);
            vec2 q=fract(drops)-.22-.56*vec2(hash(id),hash(id+11.));
            float bead=fade*(1.-smoothstep(.07,.22,length(q)));
            vec3 slope=mat3(model)*vec3(q.x,0.,q.y);
            n=normalize(n+bead*2.7*(slope-n*dot(slope,n)));
            rough=mix(rough,.06,bead);
        }
        if(finishType==10 || finishType==11) {
            if(dot(n,v)<0.) n=-n;
            expeditionCloth(n,rough,materialAO);
        } else if(finish.x>0.) {
            vec2 uv=texcoord*vec2(365,132);
            float fade=1.-smoothstep(.24,.8,max(fwidth(uv.x),fwidth(uv.y)));
            float threads=fade*sin(uv.x*6.28)*sin(uv.y*6.28);
            float twill=.32*fade*sin(3.14*(uv.x+uv.y));
            if(finish.x>.56 && finish.x<.61) {
                vec2 knit=texcoord*vec2(267.,53.);
                float ribs=yarnFilter(knit)*sin(6.283*knit.x+1.52*cos(6.283*knit.y));
                float row=yarnFilter(knit)*sin(6.283*(knit.y+.22*abs(fract(knit.x)-.5)));
                float band=1.-smoothstep(.007,.012,abs(texcoord.y-.83));
                band+=1.-smoothstep(.003,.007,abs(texcoord.y-.868));
                pigment*=1.+.15*ribs+.084*row+.36*(noise(knit*.27)-.5);
                pigment=mix(pigment,vec3(.32,.204,.128),.63*band);
                n=normalize(n-.124*ribs*normalize(dFdx(world)));
            }
            if(finish.x>.65) {
                // Yarn-dyed check, cut on the bias for the folded cuff.
                float cuff=smoothstep(.332,.343,texcoord.y);
                vec2 warp=texcoord*vec2(8.,18.);
                vec2 bias=mat2(.707,.707,-.707,.707)*warp;
                vec2 check=mix(warp,bias,cuff);
                vec2 edge=abs(fract(check)-.5);
                vec2 width=clamp(fwidth(check),.006,.25);
                vec2 dark=1.-smoothstep(.19-width,.19+width,edge);
                vec2 line=1.-smoothstep(.018-width,.018+width,abs(edge-.33));
                pigment*=1.-.24*(dark.x+dark.y);
                pigment+=vec3(.042,.034,.022)*(line.x+line.y);
                pigment*=mix(vec3(1),vec3(.64,.66,.63),cuff);
                float stitching=min(abs(texcoord.y-.346),abs(texcoord.y-.382));
                float thread=1.-smoothstep(.0007,.0019,stitching);
                pigment+=vec3(.12,.102,.069)*thread*step(.28,fract(texcoord.x*76.));
            }
            pigment*=1.+.16*twill+.23*yarnFilter(uv*.06)*(noise(uv*.12)-.5);
            vec3 slope=dFdx(twill)*normalize(dFdx(world))+dFdy(twill)*normalize(dFdy(world));
            n=normalize(n-.064*slope);
            float lint=fade*(noise(uv*1.6)-.5);
            if(finish.x>.45 && finish.x<.5 && texcoord.y>.91) {
                float edge=min(texcoord.x,1.-texcoord.x);
                float thread=1.-smoothstep(.001,.004,abs(edge-.028));
                pigment*=1.+thread*step(.38,fract(texcoord.y*147.))*.85;
                pigment*=.73+.58*noise(uv*.041);
            }
            pigment*=1.+finish.x*(.23*threads+.55*lint);
            rough=clamp(rough+lint*.14,.55,.95);
            if(dot(n,v)<0.) {
                n=-n;
                pigment*=.18;
            }
        }
#endif
        if(bruise.w>0.) {
            float radius=length(world-bruise.xyz)/bruise.w;
            float stain=1.-smoothstep(.48,1.,radius+.24*(noise(texcoord*134.)-.5));
            pigment=mix(pigment,pigment*vec3(.39,.07,.08)+vec3(.049,.003,.004),stain*.84);
            rough=mix(rough,.43,stain);
        }
        if(finish.y>0.) {
            vec2 p=texcoord*40.;
            float patchiness=.48*noise(p)+.31*noise(p*3.2)+.21*noise(p*15.);
            float dust=smoothstep(.46,.83,patchiness)*finish.y;
            pigment*=mix(vec3(1),vec3(.29,.23,.17),dust);
            rough=clamp(rough+.12*dust+(noise(p*8.)-.5)*.11,.24,.8);
        }
#endif
        if(faceDetail) {
            // UV-anchored skin relief, including when the rain stops.
            vec2 dermis=texcoord*1760.;
            float fade=1.-smoothstep(.42,1.25,max(fwidth(dermis.x),fwidth(dermis.y)));
            dermis=mat2(.8,.6,-.6,.8)*dermis;
            dermis+=vec2(noise(dermis*.24),noise(dermis.yx*.21))*1.16;
            vec2 grid=floor(dermis);
            vec2 pore=fract(dermis)-.21-.58*vec2(hash(grid),hash(grid+14.));
            float pit=exp(-dot(pore,pore)*25.)*fade;
            // Bind-space dimensions in mm. Fold locations stretch with
            // the morph, their depth follows the muscle activation.
            vec3 q=bindPoint.xyz*1000.;
            float u=abs(q.x), y=q.y;
            float jitter=noise(q.xy*.84)-.5;
            float gathered=smoothstep(.018,.19,skinStrain);
            float stretch=smoothstep(.025,.19,-skinStrain);
            float dy=y-1605.;
            float naso=falloff(vec3((u-17.+.63*dy+.007*dy*dy+.36*jitter)/1.85,
                                     (y-1594.)/15.,(q.z-153.)/15.));
            float arc=y-1642.+.16*(u-31.)-.018*(u-31.)*(u-31.)+.32*jitter;
            float lowerFold=falloff(vec3(arc/.64,(u-32.)/11.,(q.z-145.)/10.));
            float upperFold=falloff(vec3((y-1659.4+.014*(u-32.)*(u-32.)-.07*(u-32.)+.23*jitter)/.82,
                                         (u-33.)/13.,(q.z-146.)/10.));
            float glabella=falloff(vec3((u-4.8-.17*(y-1670.)+.36*jitter)/1.2,
                                        (y-1671.)/9.,(q.z-145.)/14.));
            float folds=naso*(.08+.56*expression.x+.38*gathered)+lowerFold*(.13+.29*expression.x+.33*gathered)
                       +upperFold*.42*(1.-expression.z)+glabella*.67*expression.y;
            // Local compression deepens the fold, while the stretched
            // side of the same expression loses small relief.
            folds*=1.-.42*stretch;
            pigment*=1.-gathered*vec3(.012,.049,.051);
            // The vermilion border and fluting follow the bind surface.
            // Reduce diffusion where fine relief breaks up the wet lobe.
            float arch=1590.+1.3*exp(-.094*(u-6.)*(u-6.))-.016*u*u;
            float lower=1569.6+.018*u*u;
            float edge=y+.37*jitter;
            float lip=smoothstep(lower-1.6,lower+1.6,edge)*(1.-smoothstep(arch-1.,arch+1.,edge))
                *(1.-smoothstep(19.,24.,u))*smoothstep(147.,155.,q.z);
            float seal=exp(-pow(abs(y-1580.4-.045*u+.8*cos(u*.35)),2.));
            float flutes=noise(vec2(q.x*.74+.018*q.x*(y-1580.)+.24*jitter,y*.095));
            float furrow=noise(vec2(q.x*1.49+.11*(y-1580.)+.48*jitter,q.y*.16));
            // Attenuate sub-pixel pores separately from wider lip grooves.
            float broad=1.-smoothstep(.26,.64,max(fwidth(q.x),fwidth(q.y)));
            float relief=(.22*noise(dermis*.83)-.19*pit)*(1.-.73*lip)*fade
                         +broad*(-.39*folds+lip*(1.-.34*stretch)*(.21*(furrow-.5)+.16*(flutes-.5)));
            pigment*=1.-folds*vec3(.29,.38,.43);
            float groove=(1.-smoothstep(.18,.44,flutes))*(.33+.67*furrow);
            pigment*=1.+lip*(broad*((furrow-.5)*.25+(flutes-.5)*.27-.13*groove)-.18*seal);
            pigment*=mix(vec3(1),vec3(.94,.85,.85),lip);
            rough-=lip*(.13+.16*flutes+.06*furrow);
            if(surface.x>0. && diffusionScale>0. && !puddles)
                film=vec4(1.,0.,diffusionScale*(1.-.59*lip)/32.,0.);
            vec3 normalDelta=dFdx(relief)*normalize(dFdx(world))+dFdy(relief)*normalize(dFdy(world));
            n=normalize(n-normalDelta*.87);
            float mottling=noise(dermis*.16)-.5;
            pigment*=1.+mottling*vec3(.055,.108,.103)-pit*.119;
            rough+=.057*(noise(dermis*.56)-.5);
        }
        vec3 transmitted=vec3(0);
        float glazing=0.,poolCover=0.;
        vec3 paneR=vec3(0),cabinT=vec3(0);
#ifndef LANDSCAPE_PASS
        if((finishType==1 || finishType==2 || finishType==7) && abs(geometric.y)<.2)
            transmitted=facade(geometric,v,rough,metal,n,materialAO,glazing,paneR);
        if(finishType==9) {
            windowSlab(clamp(dot(n,v),0.,1.),.005,vec3(106.,72.,59.),paneR,cabinT);
            glazing=1.;
            pigment=vec3(0);
            metal=0.;
        }
        if((finishType==3 || finishType==4) && geometric.y>.93) paving(rough,n);
        float undercar=1.;
        if(finishType==3 && geometric.y>.93 && vehicleCount>0) {
            vec3 spill;
            undercar=vehicleVisibility(spill);
            transmitted+=spill*pigment;
            contact*=undercar;
        }
#else
        float undercar=1.;
#endif
        if(storm.y>0. && detailParams.y==0.) {
            float water=storm.y*(1.-.77*verge)*(1.-.74*moss);
            if(puddles) {
                float pool=noise(world.xz*1.24)+.32*noise(world.xz*4.8)+.12*noise(world.xz*16.);
                float mask=water*undercar*smoothstep(.69,.98,pool+.13*(noise(world.xz*32.)-.5))*smoothstep(.93,.995,N.y);
                if(trail) mask*=basin*mix(.19,.92,smoothstep(.975,.998,N.y));
                if(finishType==0) mask*=mix(.12,.83,smoothstep(.979,.999,N.y));
                vec2 ripple=waves(skylightAccess,mask);
                vec3 top=normalize(vec3(N.x*.34+ripple.x,1.,N.z*.34+ripple.y));
                film=vec4(top*.5+.5,mask);
                poolCover=mask;
                n=normalize(mix(n,top,mask*.97));
                rough=mix(rough,.15,mask);
                pigment*=1.-.56*mask;
            }
            if(surface.x>0.) {
                vec2 uv=texcoord*370.;
                float pores=noise(uv*2.7)-.5;
                vec2 dropUV=uv*vec2(.59,.44);
                vec2 cell=floor(dropUV);
                vec2 offset=fract(dropUV)-.3-.4*vec2(hash(cell),hash(cell+1.));
                float beads=(1.-smoothstep(.06,.17,length(offset)))*step(.93,hash(cell+3.));
                vec3 dx=dFdx(world),dy=dFdy(world);
                vec3 gradient=dFdx(beads)*normalize(dx)+dFdy(beads)*normalize(dy);
                n=normalize(n-gradient*.43*water);
                vec2 stain=mat2(.8,.6,-.6,.8)*uv;
                float fleck=smoothstep(.63,.91,.48*noise(stain*1.35)+.32*noise(uv*4.7)+.20*noise(stain*11.));
                pigment*=1.-fleck*vec3(.13,.25,.28);
                rough=clamp(rough+pores*.11-water*(.07+.14*beads),.2,.56);
                pigment*=vec3(1.,.965,.95)*(.97+.043*pores);
                vec3 micro=dFdx(pores)*normalize(dx)+dFdy(pores)*normalize(dy);
                n=normalize(n-.065*micro);
            } else {
                float absorb=puddles?.48:.31;
                if(finish.x>0.) {
                    vec2 weave=finishType==10?fabricCut()*24.:texcoord*vec2(31.,14.);
                    float damp=smoothstep(.22,.78,.62*noise(weave)+.38*noise(weave*4.7));
                    absorb=.18+.33*damp;
                    rough-=.16*damp*water;
                }
                pigment*=1.-water*absorb;
                rough=mix(rough,max(.15,rough*((finish.x>0. || detailParams.z>0.) ? .89 : .62)),water);
            }
        }
        vec3 f0=mix(vec3(max(.012,.04-.012*surface.x-.053*finish.x)),pigment,metal);
        f0=mix(f0,vec3(.02037),poolCover);
        f0=mix(f0,vec3(.04258),glazing);
        vec3 ambient=skylightAccess*mix(zenith,horizon,.27)*(.36+.34*n.y);
        bool coveredGround=canopyParams.x>0. && puddles;
        // Trunks and stone should keep their own local skylight as the
        // dynamic reflection probe follows the camera through the woods.
        bool forestSurface=canopyParams.x>0. && layered;
        bool localActor=canopyParams.x>0. && lightCount>worldLights && fillResponse>0.;
        if(coveredGround) ambient=mix(ambient,canopyRadiance(world,n,.94)*.86,probeDiffuse);
        else if(forestSurface) ambient=mix(ambient,localFill(n,skylightAccess),.78);
        else if(localActor) ambient=mix(ambient,localFill(n,skylightAccess),probeDiffuse);
        else ambient=irradiance(n,ambient);
        vec3 r=reflect(-v,n);
        ambient*=materialAO;
        c=pigment*ambient*(1.-metal)+(finishType==7?vec3(0):emission)+transmitted;
        vec3 incident=sky(r,rough)*skylightAccess;
        if((coveredGround || probeParams.x>0.) && rough<.88) {
            float influence=1.-smoothstep(.48,.88,rough);
            vec3 local=coveredGround?canopyRadiance(world,r,rough):environment(world,r,rough);
            // Keep the high-frequency cube reflection on glossy materials.
            // Broad fabric highlights follow the local light field.
            if((localActor || forestSurface) && rough>.22)
                local=mix(local,localFill(r,skylightAccess),smoothstep(.22,.52,rough));
            incident=mix(incident,local,influence);
        }
        vec3 reflectionWeight=fresnel(f0,dot(n,v));
        if(trail) {
            // Grazing reflection on a rough bed is masked by its ridges.
            // Avoid turning dry dirt into a polished surface at low angles.
            reflectionWeight=mix(reflectionWeight,f0,rough*rough);
        }
        // Water reflection is composited in the transport pass.
        vec3 environmentSpec=mix(incident*materialAO,ambient,rough*rough)*reflectionWeight*(1.-.6*rough);
        c+=mix(environmentSpec*(1.-poolCover),incident*paneR,glazing);
        float visible=visibility(normalize(N));
        if(finish.x>0.) {
            c*=finishType==10?.78:.54;
            float fuzz=pow(1.-clamp(dot(n,v),0.,1.),4.);
            vec3 nap=mix(sqrt(pigment),vec3(.62),.23);
            float grazing=pow(1.-clamp(dot(n,v),0.,1.),2.3);
            c+=nap*grazing*(.045+.1*visible)*(1.-.72*storm.y)*finish.x;
            c+=pigment*fuzz*(.12+visible*.24)*(1.-storm.y*.65);
        }
        if(detailParams.z<=0.) c+=sunlight*visible*direct(n,v,sun,f0,rough,metal);
#ifndef LANDSCAPE_PASS
        c+=sunlight*pigment*surface.x*vec3(.32,.048,.014)
            *pow(max(0.,dot(-sun,v)),3.)*max(0.,-dot(n,sun))*(.2+.8*visible);
        vec3 t=vec3(0);
        float shift=0.,strand=0.;
        if(detailParams.z>0.) {
            vec3 along=fiberRibbon?bindPoint.xyz:mat3(model)*bindPoint.xyz;
            if(dot(along,along)<1e-12)
                along=dFdx(world)*dFdy(texcoord.x)-dFdy(world)*dFdx(texcoord.x);
            t=along*inversesqrt(max(dot(along,along),1e-24));
            vec2 axis=vec2(-dFdy(texcoord.x),dFdx(texcoord.x));
            axis/=max(length(axis),1e-8);
            film=vec4(fiberRibbon?-2.:-3.,axis*.5+.5,0.);
            strand=fiberRibbon?floor(texcoord.x)/1023.:noise(texcoord*vec2(260.,7.));
            float flake=fiberRibbon?strand:noise(texcoord*vec2(614.,3.));
            shift=.015+.068*strand+.098*(flake-.5)+.026*sin(texcoord.y*17.+flake*8.);
            vec3 cone=reflect(v,t);
            vec3 bounced=localActor?localFill(cone,skylightAccess):environment(world,cone,.58);
            float grazing=pow(1.-clamp(abs(dot(n,v)),0.,1.),3.);
            c=pigment*ambient*.44+bounced*(.013+.009*storm.y+.052*grazing);
            c+=incident*(.028+.028*storm.y)*(.18+.82*grazing);
            // Grazing light picks out loose fibers where the skin or cloth
            // below them is still in shadow.
            if(fiberRibbon) c+=sqrt(pigment)*grazing*(ambient+bounced)*(.11+.14*strand);
            c+=sunlight*visible*hairLight(t,n,v,sun,shift,storm.y);
        }
        if(stripCount>0) c+=lineLighting(n,v,f0,rough,metal)*materialAO;
        if(finishType==9) {
            c+=cabinT*cabin(v,incident);
        }
        if(finishType==8) {
            // Dielectric top coat on the metallic base. Keep the environment
            // in the coat even at angles where the base paint is dark.
            vec3 coat=fresnel(vec3(.055),dot(n,v));
            vec3 clearReflection=incident;
            if(probeParams.x>0. && dist<32.) {
                vec3 polished=environment(world,r,.067);
                clearReflection=mix(incident,polished,.82*(1.-smoothstep(20.,32.,dist)));
            }
            c=c*(1.-coat)+clearReflection*coat;
        }
        keyFactor=1.;
        if(keyIndex>=0 && keyIndex<lightCount)
            keyFactor=keyVisibility(normalize(positions[keyIndex]-world));
        for(int i=0;i<lightCount;i++) {
            vec3 delta=positions[i]-world;
            vec3 l=normalize(delta);
            vec3 energy=lightEnergy(i,l,skylightAccess);
            // Approximate a finite luminaire by its angular radius in GGX
            // slope space. Distant lamps retain sharp glass highlights.
            float angular2=.0144/(.0144+dot(delta,delta));
            float broadened=sqrt(sqrt(rough*rough*rough*rough+angular2));
            float lampRough=mix(max(rough,.39),clamp(broadened,.16,1.),max(glazing,poolCover));
            vec3 response=detailParams.z>0.?hairLight(t,n,v,l,shift,storm.y)
                :direct(n,v,l,f0,lampRough,metal);
            c+=(puddles?.11:1.)*energy*response/(.1+dot(delta,delta));
        }
        if(detailParams.y>0.) {
            vec3 local=transpose(mat3(headFrame))*(world-headFrame[3].xyz);
            vec2 iris=vec2(abs(local.x)-.0321,local.y-1.6512)/.00625;
            // Apparent iris shift through a shallow, curved cornea.
            vec3 viewLocal=transpose(mat3(headFrame))*v;
            vec2 side=vec2(sign(local.x),1.);
            vec2 front=iris;
            iris-=.126*side*viewLocal.xy/max(.72,viewLocal.z);
            iris*=1.044;
            float radius=length(iris);
            // Sample the perimeter as a closed curve. Two bands of
            // stromal fibres bend near the collarette, without a polar seam.
            vec2 radial=iris/max(.01,radius);
            float pupil=mix(.492,.35,smoothstep(.04,1.1,dot(horizon,vec3(.48,.65,.32))+.06*sunlight.g));
            float variation=noise(radial*8.6);
            float ring=pupil+.16+.095*(variation-.5);
            vec2 bent=radial+vec2(-radial.y,radial.x)*(.13*variation*(radius-ring));
            float crypts=noise(bent*15.3+iris*5.);
            float fibers=noise(bent*38.+iris*9.);
            float band=exp(-92.*(radius-ring)*(radius-ring));
            float inner=1.-smoothstep(ring-.09,ring+.15,radius);
            vec3 stroma=mix(vec3(.052,.068,.058),vec3(.093,.058,.032),inner);
            stroma*=.38+.51*fibers+.38*crypts-.39*band*smoothstep(.48,.81,crypts);
            stroma+=vec3(.023,.016,.006)*band*variation;
            // Light entering at the upper cornea scatters on the lower iris.
            stroma*=1.+.49*smoothstep(-.1,.86,-iris.y)*smoothstep(.42,.7,radius);
            float rim=radius+.028*(fibers-.5)+.018*(variation-.5);
            stroma*=1.-.84*smoothstep(.78,.97,rim);
            vec3 pigmentEye=mix(vec3(.0014,.001,.001),stroma,smoothstep(pupil-.028,pupil+.016,rim));
            // The pink corners of the visible sclera are softer on the
            // nasal side. Capillaries fan out towards the iris.
            float corners=smoothstep(.78,2.13,abs(front.x));
            float nasal=smoothstep(1.34,2.15,-front.x+.28*front.y);
            float capillary=sin(front.y*39.+5.*noise(front*3.1)+front.x*5.);
            vec3 sclera=min(c*.29,vec3(.15))+.12*vec3(1.,.884,.815);
            sclera*=mix(vec3(1),vec3(.77,.49,.43),corners);
            sclera*=1.-vec3(.018,.19,.16)*corners*smoothstep(.89,1.,capillary);
            sclera=mix(sclera,vec3(.19,.064,.043)*(.76+.4*noise(front*9.)),nasal);
            sclera*=1.-.33*smoothstep(1.47,2.41,abs(front.x));
            float limbus=exp(-65.*(rim-1.)*(rim-1.));
            c=mix(pigmentEye,sclera,smoothstep(.90,1.15,rim));
            c*=1.-.31*limbus;
            c*=1.-.46*smoothstep(-.36,.63,iris.y+.066*iris.x*iris.x);
            // The cornea bulges over the iris. Evaluate its reflection
            // in world space so the highlights move independently of gaze.
            vec2 arc=front*side*.70;
            vec3 cornea=mat3(headFrame)*vec3(arc,sqrt(max(.001,1.-dot(arc,arc))));
            vec3 curved=normalize(mix(cornea,n,smoothstep(.72,1.14,radius)));
            vec3 bounce=reflect(-v,curved);
            float fresnel=.026+.3*pow(1.-clamp(dot(curved,v),0.,1.),5.);
            float sky=smoothstep(.04,.44,bounce.y)*(1.-smoothstep(.76,1.,bounce.y));
            float lidShadow=1.-smoothstep(.3,1.1,iris.y);
            // Fragmented sky reflected by the tear film. Keep the
            // reflection in world space while the eye turns.
            float canopy=noise(bounce.xz*12.+bounce.y*5.);
            vec3 spec=sky*fresnel*vec3(.64,.78,.92)*(.22+.89*canopy);
            for(int i=0;i<lightCount;i++) {
                vec3 delta=positions[i]-world;
                float alignment=clamp(dot(bounce,normalize(delta)),0.,1.);
                spec+=lightEnergy(i,normalize(delta),skylightAccess)*(.046*pow(alignment,38.)+.46*pow(alignment,290.))
                    /(.24+dot(delta,delta));
            }
            if(probeParams.x>0.) spec+=fresnel*environment(world,bounce,.115)*1.8;
            // A narrow opening in the canopy reflected above the pupil.
            float opening=max(dot(bounce,normalize(vec3(.03,.34,1.))),0.);
            float catchlight=.058*pow(opening,22.)+.99*pow(opening,178.)*(.46+.89*canopy);
            vec3 tint=vec3(.65,.78,.9);
            if(probeParams.x>0. && fillResponse>0.)
                tint=mix(tint,clamp(environment(world,bounce,.24)*3.2,.04,1.3),fillResponse);
            spec+=tint*catchlight;
            spec+=vec3(.9,.76,.53)*smoothstep(.995,.999,dot(bounce,sun))*visible;
            // The tear line follows the visible lid boundary during blinks.
            // Reserve negative red for the eye. Keep green nonnegative so
            // this layer never looks like a water sheet to the volume pass.
            vec2 up=(vp*vec4(headFrame[1].xyz,0.)).xy;
            up/=max(length(up),1e-5);
            film=vec4(-1.,up*.5+.5,0.);
            c+=detailParams.y*spec*lidShadow*(1.-smoothstep(.86,1.35,radius));
        }
#endif
    }
    // Film stores either a reflection normal with coverage or a skin tag
    // with an optical distance scale. Keep these mutually exclusive.
    if(mode==0 && !faceDetail && surface.x>0. && diffusionScale>0. && !puddles)
        film=vec4(1.,0.,diffusionScale/32.,0.);
    if(mode==0 && faceDetail) {
        // Pigment, pores and folds travel with the expression.
        vec3 p=bindPoint.xyz;
        // Short-range visibility traced at bind time. Preserve some red
        // diffusion in creases, and relax occlusion as the lids close.
        float access=clamp(bindPoint.w,.035,1.);
        float lidMask=falloff((vec3(abs(p.x),p.yz)-vec3(.032,1.651,.144))/vec3(.021,.012,.02));
        access=mix(access,1.,expression.z*lidMask);
        c*=pow(vec3(access),vec3(1.39,1.56,1.63));
        float signedX=p.x;
        p.x=abs(p.x);
        float sockets=falloff((p-vec3(.033,1.658,.142))/vec3(.025,.013,.027));
        float jaw=falloff((p-vec3(0,1.531,.079))/vec3(.075,.029,.054));
        float hairline=smoothstep(1.673,1.72,p.y+.56*p.x)*smoothstep(.07,.135,p.z);
        float cheek=falloff((p-vec3(.042,1.623,.142))/vec3(.026,.017,.024));
        c*=1.-.12*sockets-.57*jaw-.28*hairline;
        float freckles=0.;
        vec2 st=vec2(signedX,p.y)*376.+p.z*31.;
        vec2 tile=floor(st);
        vec2 dotOffset=fract(st)-.25-.5*vec2(hash(tile),hash(tile+3.));
        float patch=cheek+.68*falloff((p-vec3(.012,1.628,.16))/vec3(.022,.012,.023));
        freckles=patch*step(.69,hash(tile+2.))*exp(-dot(dotOffset,dotOffset)*41.);
        c*=1.-freckles*vec3(.24,.42,.49);
        float crest=1.662+.0055*sin((p.x-.019)*94.)+.0006*sin(p.x*811.);
        float brow=exp(-pow(abs((p.y-crest)/.0038),2.))*smoothstep(.012,.022,p.x)
            *(1.-smoothstep(.043,.057,p.x))*smoothstep(.105,.13,p.z);
        float hairs=noise(vec2(1150.*p.x-1700.*(p.y-crest),170.*p.y));
        c*=1.-(.49+.38*hairs)*brow;
        float underEye=falloff((p-vec3(.034,1.639,.142))/vec3(.021,.006,.02));
        float lips=falloff((p-vec3(0,1.578,.156))/vec3(.024,.009,.014));
        float temple=falloff((p-vec3(.065,1.667,.105))/vec3(.02,.049,.043));
        c*=1.-.22*temple-.09*underEye;
        c*=mix(vec3(1),vec3(1.01,.975,.98),cheek);
        c*=mix(vec3(1),vec3(1.03,.82,.83),lips);
        float nostril=falloff((p-vec3(.0089,1.6106,.1654))/vec3(.0042,.0023,.0042));
        float fold=falloff((p-vec3(.032,1.644+.038*p.x,.14))/vec3(.018,.0014,.013));
        float speck=noise(1400.*p.xy+37.*p.z);
        vec3 blush=vec3(1.025,.98,.97);
        c*=mix(vec3(1),blush,cheek+.45*underEye);
        c*=1.-.16*fold-.68*nostril-.18*smoothstep(.77,.96,speck)*cheek;
        float seam=falloff((p-vec3(0,1.581-.001*cos(p.x*352.),.159))/vec3(.022,.00135,.007));
        float philtrum=falloff((p-vec3(.001,1.595,.158))/vec3(.0036,.007,.013));
        float corner=falloff((p-vec3(.021,1.58,.15))/vec3(.0037,.003,.009));
        c*=1.-.13*philtrum-.27*corner-.51*seam;
        c=mix(c,vec3(dot(c,vec3(.32,.54,.14))),.138*(1.-lips));
        float eyelid=falloff((p-vec3(.032,1.659,.146))/vec3(.018,.004,.012));
        c+=expression.z*eyelid*vec3(.074,.042,.032);
        // Diffuse sky fill on eyelids, including the closed pose.
        float lid=falloff((p-vec3(.032,1.653,.143))/vec3(.021,.009,.021));
        c+=vec3(.013,.015,.013)*sockets+vec3(.041,.024,.018)*lid;
        // Thin tissue transmits warm light on the ears and nose wings.
        float thin=falloff((p-vec3(.075,1.635,.079))/vec3(.014,.036,.027))
                  +.16*falloff((p-vec3(.013,1.609,.163))/vec3(.008,.009,.009));
        c+=thin*access*sunlight*vec3(.14,.032,.012)*max(0.,-dot(n,sun))*pow(max(0.,-dot(v,sun)),2.);
        float rim=pow(1.-clamp(dot(n,v),0.,1.),3.);
        c+=vec3(.038,.024,.016)*rim*(1.-sockets);
        c*=1.-.58*nostril;
        float collar=falloff((p-vec3(.016,1.542,.112))/vec3(.084,.032,.064));
        float throat=falloff((p-vec3(.027,1.526,.088))/vec3(.042,.032,.046));
        c*=1.-.28*collar-.34*throat;
        float crease=falloff((p-vec3(.034,1.639,.14))/vec3(.015,.0021,.014));
        c*=1.-.13*crease;
        float tear=falloff((p-vec3(.018,1.648,.144))/vec3(.004,.002,.006));
        c+=tear*vec3(.064,.021,.017);
        float groove=falloff((p-vec3(.033,1.642+.115*(p.x-.032),.14))/vec3(.013,.00067,.017));
        c*=1.-.12*groove;
        // A soft orbit crease follows the rest surface through the blink.
        float span=(p.x-.032)/.016;
        float creaseY=1.6577-.0042*span*span+.00065*span;
        float arcMask=(1.-smoothstep(.59,1.04,abs(span)))*smoothstep(.122,.14,p.z);
        float creaseHeight=(p.y-creaseY)/.00078;
        float lidFold=exp(-creaseHeight*creaseHeight)*arcMask*(1.-expression.z);
        c*=1.-vec3(.22,.31,.33)*lidFold;
        c+=vec3(.012,.009,.006)*arcMask*exp(-.51*(creaseHeight+1.9)*(creaseHeight+1.9));
        float upper=falloff((p-vec3(.033,1.657-.12*abs(p.x-.032),.14))/vec3(.017,.002,.013));
        c*=1.-.34*upper;
        float shadow=falloff((p-vec3(.059,1.683,.108))/vec3(.023,.055,.042));
        c*=1.-.10*shadow;
        c+=vec3(.008,.003,.001)*cheek*(1.-max(0.,dot(n,v)));
    }
    if(mode==0 && detailParams.z>0.) {
        // Filter subpixel hair detail as the lock recedes from the camera.
        float coverage=1.-smoothstep(.24,1.15,fwidth(texcoord.x)*730.);
        float strands=mix(.5,noise(texcoord*vec2(730.,96.)),coverage);
        float strandShade=mix(.5,hash(vec2(floor(texcoord.x*1700.),0.)),coverage);
        if(fiberRibbon) {
            strandShade=floor(texcoord.x)/1023.;
            strands=.35+.33*strandShade+.13*sin(texcoord.y*12.+strandShade*37.);
        }
        // Break wide cards into coherent locks, then fade individual
        // filaments beyond their Nyquist limit. Both travel with the UVs.
        if(!fiberRibbon) {
            float u=texcoord.x+.002*noise(texcoord*vec2(41.,8.));
            float footprint=fwidth(u);
            float clump=(noise(vec2(u*73.,texcoord.y*3.))-.5)*(1.-smoothstep(.42,1.,footprint*73.));
            float fine=(noise(vec2(u*303.,texcoord.y*6.))-.5)*(1.-smoothstep(.42,1.,footprint*303.));
            c*=1.+.76*clump+.68*fine;
        }
        c*=.39+.43*strands+.64*strandShade;
        c*=mix(.32,1.1,smoothstep(.04,.77,bindPoint.w));
    }
#endif
    if(footShadows && mode==0 && N.y>.45) {
        for(int i=0;i<2;i++) {
            vec3 delta=world-contacts[i];
            float d=dot(delta,delta);
            if(delta.y<.075) c*=1.-.67*exp(-65.*d)-.24*exp(-5.*d);
        }
    }
    c*=contact;
    float fade=fadeDistance>0.?smoothstep(.59,1.,dist/fadeDistance):0.;
    vec3 aerial=fade>0.?sky(-v,0.):vec3(0);
    if(citySkyline && fade>0.) {
        // Below the skyline let the far street recede into the shaded
        // district instead of a bright strip of sky at asphalt height.
        vec3 street=mix(zenith*.31,horizon*.52,smoothstep(-.032,.034,-v.y));
        aerial=mix(street,aerial,smoothstep(.017,.087,-v.y));
    }
    float haze=1.-exp(-fog*max(dist-fogStart,0.)*(mode==2?.38:1.));
    if(contactShadows && dist>fogStart) {
        vec2 drift=world.xz*.105+vec2(time*.013,0);
        float bank=noise(drift)+.35*noise(drift*2.43);
        float low=exp(-.51*max(0.,world.y-.5));
        haze=clamp(haze*(.49+.72*bank*low),0.,1.);
        vec3 mist=horizon+sunlight*.073*pow(max(0.,dot(-v,sun)),5.);
        color=vec4(mix(mix(c,mist,haze),aerial,fade),1./gl_FragCoord.w);
        return;
    }
    color=vec4(mix(mix(c,horizon,haze),aerial,fade),1./gl_FragCoord.w);
}
