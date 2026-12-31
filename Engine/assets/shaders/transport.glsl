// Sample neighboring surfaces in camera-relative space. Prefer the smaller
// depth difference on each axis to avoid bridging silhouette edges.
vec3 directionAt(vec2 st,mat4 inv) {
    vec4 farPoint=inv*vec4(st*2.-1.,1,1);
    return farPoint.xyz-eye*farPoint.w;
}
vec3 positionAt(vec2 st,mat4 inv) {
    return directionAt(st,inv)*textureLod(source,st,0.).a;
}
vec3 tangentAt(vec3 p,vec2 offset,mat4 inv) {
    vec3 a=positionAt(uv+offset,inv)-p,b=p-positionAt(uv-offset,inv);
    return dot(a,a)<dot(b,b)?a:b;
}
uniform bool indirectLight;
vec3 diffuseTransport(vec3 center) {
    float z=texture(source,uv).a;
    if(z>26.) return center;
    mat4 inv=inverse(vp);
    vec2 d=1./vec2(textureSize(source,0));
    vec3 p=directionAt(uv,inv)*z;
    if(lens.y>0.) d*=3.;
    vec3 bounce=vec3(0);
    vec3 n=cross(tangentAt(p,vec2(d.x,0),inv),tangentAt(p,vec2(0,d.y),inv));
    n*=inversesqrt(max(dot(n,n),1e-20));
    float radius=min(.53,z*.065);
    float sum=0.;
    vec2 dir=vec2(1.,0.);
    for(int i=1;i<=16;i++) {
        dir=mat2(-.73737,.67549,-.67549,-.73737)*dir;
        vec2 st=uv+dir*d*(1.5+float(i)*.047*radius/(d.y*z));
        // Reuse the same HDR sample for the depth test and bounced light.
        vec4 incoming=textureLod(source,st,0.);
        vec3 delta=directionAt(st,inv)*incoming.a-p;
        float r=max(length(delta),1e-5);
        float cosine=max(0.,dot(n,delta)/r-.13);
        float weight=cosine*(1.-smoothstep(.1,1.,r/radius));
        sum+=weight;
        // Test a segment in screen space. Eye depth is reciprocal-linear
        // along its projection, especially important near silhouettes.
        if(indirectLight && weight>0. && all(lessThan(abs(st-.5),vec2(.5)))) {
            float transmission=1.;
            for(int j=1;j<=3;j++) {
                float t=.25*float(j);
                float segment=z*incoming.a/max(.0001,mix(incoming.a,z,t));
                float obstacle=textureLod(source,mix(uv,st,t),0.).a;
                transmission=min(transmission,1.-smoothstep(.012,.026+.08*r,segment-obstacle));
            }
            // Reject back-facing senders. Use one-sided differences toward
            // the receiver and discard derivatives that cross depth edges.
            vec2 stepUV=sign(uv-st)*d;
            vec3 dx=positionAt(st+vec2(stepUV.x,0),inv)-(p+delta);
            vec3 dy=positionAt(st+vec2(0,stepUV.y),inv)-(p+delta);
            vec3 sender=cross(dx,dy)*sign(stepUV.x*stepUV.y);
            float facing=clamp(-dot(sender,delta)/(r*max(length(sender),1e-10)),0.,1.);
            float reliable=1.-smoothstep(.06,.18,max(abs(dx.z),abs(dy.z)));
            float geometry=mix(.5,facing,reliable);
            bounce+=min(incoming.rgb,vec3(3.))*weight*transmission*geometry;
        }
    }
    float fade=1.-smoothstep(14.,26.,z);
    float ao=lens.y>0.?0.:min(.46,sum*.097);
    // Approximate receiver reflectance from the forward pass.
    vec3 tint=clamp(sqrt(max(center,vec3(0.)))*1.8,.12,1.);
    float gain=(lens.y>0.?.044:.16)/max(1.,sum*.16);
    return center*(1.-fade*ao)+bounce*tint*fade*gain;
}

uniform vec3 plane; // level, blend weight, restrict to shallow water
uniform sampler2D planarMap;
uniform vec4 mirrorRect,region;
uniform float mirrorScale;
uniform vec3 secondPlane;
uniform sampler2D secondMap;
uniform vec4 secondRect,secondRegion;

float mirrorWeight(vec3 point,bool sheet,vec3 settings,vec4 patchXZ) {
    if(settings.y<=0.) return 0.;
    if(settings.z>0. && (!sheet || any(greaterThan(abs(point.xz-patchXZ.xy),patchXZ.zw)))) return 0.;
    return settings.y*(1.-smoothstep(.005,.021,abs(point.y-settings.x)));
}

vec3 mirrorSample(sampler2D image,vec4 rect,vec2 st,inout float weight) {
    vec2 border=min(st-rect.xy,rect.zw-st);
    weight*=smoothstep(.006,.039,min(border.x,border.y));
    if(weight<=0.) return vec3(0);
    vec2 d=.63/vec2(textureSize(image,0));
    return .25*(textureLod(image,st+d,0.).rgb+textureLod(image,st-d,0.).rgb+
                textureLod(image,st+vec2(d.x,-d.y),0.).rgb+
                textureLod(image,st+vec2(-d.x,d.y),0.).rgb);
}
// Approximate the bed locally by a horizontal plane. Reject samples
// that cross a boot, leave the water or miss the visible depth layer.
vec3 throughWater(vec3 bed,vec3 point,vec3 incoming,vec3 normal,float depth) {
    vec3 bent=refract(incoming,normal,1./1.333);
    float path=min(.55,depth/max(.15,-bent.y));
    vec4 projected=vp*vec4(point+bent*path,1.);
    vec2 st=.5+.5*projected.xy/max(.001,projected.w);
    vec4 hit=textureLod(source,st,0.);
    float edge=max(abs(st.x-.5),abs(st.y-.5));
    float valid=(1.-smoothstep(.47,.5,edge))*(1.-smoothstep(.026,.12,abs(hit.a-projected.w)));
    if(textureLod(film,st,0.).g>=0.) valid=0.;
    vec3 transmitted=mix(bed,hit.rgb,valid);
    vec3 attenuation=exp(-vec3(12.,9.,7.)*path);
    return mix(vec3(.019,.025,.021),transmitted,attenuation);
}

// March reflected rays against linear eye depth. Fade at the viewport edge.
vec3 reflectGround(vec3 c) {
    vec4 layer=texture(film,uv);
    if(layer.a<.02) return c;
    vec4 farPoint=inverse(vp)*vec4(uv*2.-1.,1,1);
    vec3 ray=farPoint.xyz-eye*farPoint.w;
    bool sheet=layer.g<0.;
    vec3 n=normalize(sheet?vec3(layer.x,1.,layer.z):layer.xyz*2.-1.);
    vec3 dir=reflect(normalize(ray),n);
    float floorZ=textureLod(source,uv,0.).a;
    float surfaceZ=sheet?-layer.g:floorZ;
    vec3 origin=eye+ray*surfaceZ+n*.035;
    float fresnel=interfacePower(dot(-normalize(ray),n),1.333);
    // A mirrored camera includes objects beyond the main viewport. Use
    // the true projection of horizontal pavement, with small deviations
    // for the wave normal. Raised surfaces retain their own depth trace.
    vec3 surfacePoint=origin-.035*n;
    if(sheet) {
        float depth=clamp(-ray.y*(floorZ-surfaceZ),0.,.22);
        float coverage=smoothstep(.0002,.005,depth)*smoothstep(.02,.31,layer.a);
        c=mix(c,throughWater(c,surfacePoint,normalize(ray),n,depth),coverage);
        layer.a=coverage;
    }
    float first=mirrorWeight(surfacePoint,sheet,plane,region);
    float second=mirrorWeight(surfacePoint,sheet,secondPlane,secondRegion);
    float weight=max(first,second);
    vec3 mirror=vec3(0);
    if(weight>0.) {
        vec4 q=vp*vec4(surfacePoint+vec3(dir.x,-dir.y,dir.z)*3.,1.);
        vec2 st=q.xy/max(q.w,.001)*.5+.5;
        if((second>first?secondPlane.z:plane.z)>0.) st=.5+(st-.5)*mirrorScale;
        if(second>first) mirror=mirrorSample(secondMap,secondRect,st,weight);
        else mirror=mirrorSample(planarMap,mirrorRect,st,weight);
        if(weight>=1.) return mix(c,mirror,layer.a*fresnel);
    }
    vec3 reflection=canopyParams.x>0.?canopyRadiance(origin,dir,.145):
        (probeParams.x>0.?environment(origin,dir,.145):vec3(.11,.16,.19));
#ifdef HAS_VOLUME
    // Fill offscreen gaps before resolving the finer on-screen hit.
    if(gridParams.x>0. && dir.y>0. && surfaceZ<23.) {
        vec4 hit=traceGrid(origin+dir*(.55/gridParams.x),dir,16.);
        if(hit.a>0.) {
            float visibility=gridParams.y*(1.-smoothstep(10.,16.,hit.a))
                *(1.-smoothstep(15.,23.,surfaceZ))*smoothstep(0.,.09,dir.y);
            vec3 tint=hit.rgb*(canopyHorizon*.73+canopyLight*.036);
            reflection=mix(reflection,tint,.8*visibility);
        }
    }
#endif
    float last=0.;
    for(int i=1;i<=26;i++) {
        float t=float(i)*(.045+.024*float(i));
        vec4 q=vp*vec4(origin+dir*t,1.);
        vec2 st=q.xy/q.w*.5+.5;
        float edge=max(abs(st.x-.5),abs(st.y-.5));
        if(edge>.5 || q.w<.01) break;
        vec4 tap=textureLod(source,st,0.);
        if(q.w>tap.a) {
            // Refine the crossing before rejecting a ray near a depth edge.
            float lo=last,hi=t;
            for(int j=0;j<5;j++) {
                float mid=.5*(lo+hi);
                vec4 projected=vp*vec4(origin+dir*mid,1.);
                vec2 hit=projected.xy/projected.w*.5+.5;
                vec4 sampleHit=textureLod(source,hit,0.);
                if(projected.w>sampleHit.a) {
                    hi=mid; st=hit; tap=sampleHit; q=projected;
                } else lo=mid;
            }
            edge=max(abs(st.x-.5),abs(st.y-.5));
            float confidence=1.-smoothstep(.035,.12+.015*hi,q.w-tap.a);
            reflection=mix(reflection,tap.rgb,confidence*(1.-smoothstep(.41,.5,edge)));
            break;
        }
        last=t;
    }
    return mix(c,mix(reflection,mirror,weight),layer.a*fresnel);
}

// A narrow reconstruction filter follows the projected ribbon tangent.
// The MSAA resolve has already accounted for geometric coverage. Keep the
// existing depth and reject taps on distant backgrounds.
vec3 filterFiber(vec3 center,vec2 axis) {
    vec2 d=1./vec2(textureSize(source,0));
    vec4 raw=textureLod(source,uv,0.);
    bool strand=dot(axis,axis)>.1;
    vec2 along=strand?axis*1.04:vec2(.57,.57);
    vec2 across=vec2(-along.y,along.x)*(strand?.50:1.);
    vec3 sum=center*2.;
    float total=2.;
    for(int i=0;i<4;i++) {
        vec2 st=uv+d*(i<2?along:across)*(i%2==0?1.:-1.);
        vec4 tap=textureLod(source,st,0.);
        float w=(1.-smoothstep(.04,.26,abs(tap.a-raw.a)))*(strand && i<2?1.2:.69);
        sum+=w*tap.rgb;
        total+=w;
    }
    return sum/total;
}

// Integrate a triangular aperture kernel on each side of the eye.
// Subpixel eyelash fragments can interrupt the line before it reaches
// skin. Count only the actual skin layer as a blocker.
float lidCoverage(vec2 start,vec2 span) {
    float sum=0.;
    for(int i=0;i<24;i++) {
        float t=(float(i)+.5)/24.;
        float layer=textureLod(film,start+span*t,0.).r;
        sum+=step(.99,layer)*(1.-t);
    }
    return sum/12.;
}
vec3 lidContact(vec3 center,vec2 direction) {
    vec2 resolution=vec2(textureSize(source,0));
    float z=textureLod(source,uv,0.).a;
    float pxPerMM=.0005*length(vec3(vp[0][1],vp[1][1],vp[2][1]))*resolution.y/max(.1,z);
    if(pxPerMM<.7) return center;
    vec2 axis=direction*resolution;
    vec2 up=axis/max(length(axis),.001);
    vec2 stepUV=up*pxPerMM/resolution;
    vec2 across=vec2(-up.y,up.x)*pxPerMM/resolution;
    float top=0.,bottom=0.,tear=0.;
    for(int i=-1;i<=1;i++) {
        vec2 st=uv+across*(.32*float(i));
        float a=lidCoverage(st,stepUV*5.2);
        float b=lidCoverage(st,-stepUV*2.35);
        top+=a;
        bottom+=b;
        float h=(b-.76)/.15;
        tear+=exp(-h*h)*(1.-smoothstep(.42,.91,a));
    }
    vec3 shaded=center*exp(-vec3(.39,.42,.45)*top-.25*bottom);
    shaded+=vec3(.014,.014,.013)*tear*(.38+2.7*sqrt(max(center.g,0.)));
    return mix(center,shaded,smoothstep(.7,2.1,pxPerMM));
}

// Screen-space skin diffusion. Profile widths in metres differ per
// wavelength. Reject non-skin samples and large depth discontinuities.
vec3 scatterSkin(vec3 center) {
    vec4 tag=texture(film,uv);
    if(tag.r< -1.5 && tag.r> -2.5 && tag.g>=0. && lens.y>0.) return filterFiber(center,tag.gb*2.-1.);
    if(tag.r<-.5 && tag.r> -1.5 && tag.g>=0.) return lidContact(center,tag.gb*2.-1.);
    if(tag.r<.99 || tag.g>.01 || tag.a>0. || tag.b<=0.) return center;
    float depth=textureLod(source,uv,0.).a;
    float reach=tag.b*32.;
    vec2 resolution=vec2(textureSize(source,0));
    float focal=length(vec3(vp[0][1],vp[1][1],vp[2][1]))*.5;
    vec2 scale=focal*vec2(resolution.y/resolution.x,1.)/max(.1,depth);
    if(scale.y*resolution.y*.0042*reach<.8) return center;
    vec3 sum=center,weight=vec3(1);
    float hairOcclusion=0.;
    vec2 axis=vec2(1,0);
    for(int i=1;i<=20;i++) {
        axis=mat2(-.73737,.67549,-.67549,-.73737)*axis;
        float radius=.00021*float(i);
        vec2 st=uv+axis*scale*radius*reach;
        vec4 mask=textureLod(film,st,0.);
        vec4 tap=textureLod(source,st,0.);
        float dz=abs(depth-tap.a)/reach;
        // The large cards cast a baked shadow. Only accumulate moving
        // filaments close to the skin, tapering from 2 to 14 mm.
        float fiber=step(-2.5,mask.r)*(1.-step(-1.5,mask.r));
        hairOcclusion+=fiber*(1.-smoothstep(.002,.014,dz))*(1.-radius*180.);
        float valid=(1.-step(.001,mask.a))*step(.99,mask.r)*(1.-step(.01,mask.g))*(1.-smoothstep(.002,.006,dz));
        vec3 w=valid*exp(-vec3(126000.,490000.,840000.)*(radius*radius+.4*dz*dz));
        sum+=w*tap.rgb;
        weight+=w;
    }
    vec3 diffuse=mix(center,sum/weight,vec3(.69,.49,.37));
    return diffuse*exp(-vec3(.039,.049,.054)*hairOcclusion);
}

uniform sampler2DShadow shadowMap;
uniform mat4 lightVP;
uniform vec3 sun,sunlight;
uniform float shafts,shaftPhase;
// March the camera ray once per output pixel, using linear view depth.
vec3 scattering(float jitter) {
    vec4 farPoint=inverse(vp)*vec4(uv*2.-1.,1,1);
    vec3 ray=farPoint.xyz-eye*farPoint.w;
    float lengthToSurface=min(20.,textureLod(source,uv,0.).a*length(ray));
    vec3 stepDir=normalize(ray)*lengthToSurface/16.;
    vec3 advance=(lightVP*vec4(stepDir,0)).xyz*.5;
    vec3 q=(lightVP*vec4(eye,1)).xyz*.5+.5+advance*jitter;
    float integral=0.;
    for(int i=0;i<16;i++,q+=advance) {
        float fade=1.-smoothstep(.42,.5,max(abs(q.x-.5),abs(q.y-.5)));
        integral+=texture(shadowMap,q)*fade;
    }
    float angle=pow(max(0.,dot(normalize(ray),sun)),6.);
    return shafts*sunlight*(.07+angle)*integral*lengthToSurface/16.;
}
vec3 transport(vec3 c) {
    if(wet) c=scatterSkin(c);
    if(occlusion && (lens.y==0. || indirectLight)) c=diffuseTransport(c);
    if(wet) c=reflectGround(c);
    // Stratify the ray samples over eight frames before reprojection.
    if(shafts>0.) {
        float noise=52.982*fract(dot(gl_FragCoord.xy,vec2(.06711,.005837)));
        c+=scattering(fract(noise+shaftPhase));
    }
    return c;
}
