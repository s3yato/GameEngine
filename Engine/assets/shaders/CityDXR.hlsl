struct Mat {
    uint mesh,indices,tex,orm,gloss,finish,normal,flags;
    float4 base,glow,params;
    uint oldSlot,key,player,reproject;
    float4 oldTransform[3],head[3],bruise;
};
struct Config {
    float4 eye,right,up,forward,sun,power,sky,horizon,oldEye,oldRight,oldUp,oldForward;
    uint width,height,tick,reset;
    uint lights,lines,pass,skyMap;
    float4 positions[8],powers[8],starts[12],ends[12],radiance[12];
};
RaytracingAccelerationStructure world:register(t0);
StructuredBuffer<Mat> mats:register(t1);
StructuredBuffer<Config> config:register(t2);
ByteAddressBuffer data[]:register(t0,space1);
RWStructuredBuffer<float4> raw:register(u0);
RWStructuredBuffer<float4> guide:register(u1);
RWStructuredBuffer<float4> past:register(u2);
RWStructuredBuffer<float4> history:register(u3);
RWStructuredBuffer<uint> output:register(u4);
RWStructuredBuffer<float4> motion:register(u5);
RWStructuredBuffer<float4> volume:register(u6);
#define C config[0]
static const float PI=3.14159265;
float rand(inout uint x){
    x=x*747796405u+2891336453u;
    uint h=((x>>((x>>28u)+4u))^x)*277803737u;
    return float((h>>22u)^h)*2.3283064e-10;
}
float hash(float2 p){return frac(sin(dot(p,float2(41.47,73.125)))*13453.43);}
float patchNoise(float2 p){
    float2 i=floor(p),f=frac(p);
    f=f*f*(3-2*f);
    float4 x=dot(i,float2(1,317))+float4(0,1,317,318);
    float4 h=frac(x*.1031);h*=h+33.33;h=frac(h*(h+h));
    return lerp(lerp(h.x,h.y,f.x),lerp(h.z,h.w,f.x),f.y);
}
float3 basis(float3 n,float3 v){
    float3 t=normalize(cross(n,abs(n.y)<.98?float3(0,1,0):float3(1,0,0)));
    return v.x*t+v.y*cross(n,t)+v.z*n;
}
float3 cosine(float3 n,inout uint rng){
    float a=rand(rng)*2*PI,r=rand(rng);
    return basis(n,float3(sqrt(r)*float2(cos(a),sin(a)),sqrt(1-r)));
}
float4 fetch(uint slot,uint2 xy,uint2 size){
    uint v=data[NonUniformResourceIndex(slot)].Load(8+4*(xy.y*size.x+xy.x));
    return float4(v&255,(v>>8)&255,(v>>16)&255,v>>24)/255.;
}
float4 sampleMap(uint slot,float2 uv){
    uint2 size=data[NonUniformResourceIndex(slot)].Load2(0);
    float2 st=frac(uv)*size;
    uint2 a=min(uint2(st),size-1),b=(a+1)%size;
    float2 f=frac(st);
    return lerp(lerp(fetch(slot,a,size),fetch(slot,uint2(b.x,a.y),size),f.x),
        lerp(fetch(slot,uint2(a.x,b.y),size),fetch(slot,b,size),f.x),f.y);
}
float3 skyline(float3 sky,float3 d){
    if(d.y>.195)return sky;
    float turn=atan2(d.x,-d.z)*.15915494+.5;
    for(int layer=0;layer<2;layer++){
        float2 id=float2(floor(turn*(layer==0?117:82)),layer);
        float seed=hash(id);
        float2 uv=float2(frac(turn*(layer==0?117:82)),d.y);
        float h=(.034+.147*seed*seed)*(layer==0?1:.6);
        h-=.011*step(.29,abs(uv.x-.5))*step(.45,seed);
        if(uv.y>h || uv.x<.025)continue;
        float2 st=uv*float2(12,245);
        float2 f=abs(frac(st)-.5);
        float lit=step(.73,hash(floor(st)+id*19))*step(max(f.x,f.y),.28);
        float3 wall=C.horizon.rgb*(layer==0?.58:.35)+C.sky.rgb*.15;
        sky=lerp(sky,wall+float3(.15,.09,.04)*lit,smoothstep(-.012,.025,d.y));
    }
    return sky;
}
float3 atmosphere(float3 d){
    if(C.skyMap!=0){
        float2 uv=float2(atan2(d.x,-d.z)/(2*PI)+C.power.w,asin(clamp(d.y,-1.,1.))/PI+.5);
        uint2 size=data[C.skyMap].Load2(0);
        uint2 q=min(uint2(frac(uv)*size),size-1);
        uint2 h=data[C.skyMap].Load2(8+8*(q.x+q.y*size.x));
        float3 hdr=min(3.,f16tof32(uint3(h.x,h.x>>16,h.y)))*.42;
        return skyline(lerp(C.horizon.rgb*.54,hdr,smoothstep(.01,.12,d.y)),d);
    }
    return lerp(C.horizon.rgb,C.sky.rgb,saturate(d.y));
}
uint3 indices(Mat m,uint primitive){
    return data[NonUniformResourceIndex(m.mesh)].Load3(m.indices+12*primitive)*32;
}
float2 texcoords(uint mesh,uint3 ix,float3 b){
    ByteAddressBuffer buf=data[NonUniformResourceIndex(mesh)];
    return asfloat(buf.Load2(ix.x+24))*b.x+asfloat(buf.Load2(ix.y+24))*b.y+asfloat(buf.Load2(ix.z+24))*b.z;
}
float3 bary(float2 f){return float3(1-f.x-f.y,f);}
bool covered(uint id,uint tri,float2 b){
    Mat m=mats[id];
    if(!m.tex)return true;
    return sampleMap(m.tex,texcoords(m.mesh,indices(m,tri),bary(b))).a>=m.params.y;
}
RayDesc ray(float3 p,float3 d,float distance){
    RayDesc r;r.Origin=p;r.Direction=d;r.TMin=.0007;r.TMax=distance;return r;
}
bool clearRay(float3 p,float3 d,float distance){
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> q;
    q.TraceRayInline(world,0,255,ray(p,d,max(.001,distance)));
    while(q.Proceed()){
        if(covered(q.CandidateInstanceID(),q.CandidatePrimitiveIndex(),q.CandidateTriangleBarycentrics()))q.CommitNonOpaqueTriangleHit();
    }
    return q.CommittedStatus()==COMMITTED_NOTHING;
}
float3 brdf(float3 base,float metal,float rough,float3 n,float3 v,float3 l){
    float3 h=normalize(v+l);
    float nv=max(.001,dot(n,v)),nl=saturate(dot(n,l)),nh=saturate(dot(n,h));
    float a=max(.0001,pow(rough,4));
    float3 F=lerp(.04,base,metal);
    F+=(1-F)*pow(1-saturate(dot(v,h)),5);
    float D=a/(PI*pow(nh*nh*(a-1)+1,2));
    float g=.5/max(.0001,nl*sqrt(nv*nv*(1-a)+a)+nv*sqrt(nl*nl*(1-a)+a));
    return nl*((1-F)*(1-metal)*base/PI+F*D*g);
}
// World-anchored 2 m grid. One wave evaluates a spherical quadrature per cell.
float3 gridBase(){return float3(floor(C.eye.x*.5)-12,.25,floor(C.eye.z*.5)-12);}
uint address(uint3 cell){return cell.x+24*(cell.y+6*cell.z);}
groupshared float4 bins[32];
[numthreads(32,1,1)]
void probes(uint3 cell:SV_GroupID,uint lane:SV_GroupIndex){
    float3 o=(gridBase()+cell)*2;
    float y=(lane+.5)/16.-1;
    float a=lane*2.39996323;
    float3 d=float3(cos(a)*sqrt(1-y*y),y,sin(a)*sqrt(1-y*y));
    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(world,0,255,ray(o,d,32));
    while(q.Proceed()){
        if(covered(q.CandidateInstanceID(),q.CandidatePrimitiveIndex(),q.CandidateTriangleBarycentrics()))q.CommitNonOpaqueTriangleHit();
    }
    float3 L=0;
    float visibility=0;
    if(q.CommittedStatus()==COMMITTED_NOTHING){
        L=atmosphere(d)*saturate(d.y);
        visibility=1;
    }else{
        Mat m=mats[q.CommittedInstanceID()];
        uint3 ix=indices(m,q.CommittedPrimitiveIndex());
        ByteAddressBuffer buf=data[NonUniformResourceIndex(m.mesh)];
        float3 p0=asfloat(buf.Load3(ix.x));
        float3 local=cross(asfloat(buf.Load3(ix.y))-p0,asfloat(buf.Load3(ix.z))-p0);
        float3 n=normalize(mul(local,(float3x3)q.CommittedWorldToObject3x4()));
        if(dot(n,d)>0)n=-n;
        float3 p=o+d*q.CommittedRayT()+n*.006;
        float3 base=min(.7,m.base.rgb);
        if(m.tex){
            float2 uv=texcoords(m.mesh,ix,bary(q.CommittedTriangleBarycentrics()));
            if(m.params.x>0)uv=(abs(n.y)>.65?p.xz:abs(n.x)>.65?p.zy:p.xy)/m.params.x;
            base*=pow(sampleMap(m.tex,uv).rgb,2.2);
        }
        float3 e=C.horizon.rgb*.15;
        if(dot(n,C.sun.xyz)>0 && clearRay(p,C.sun.xyz,110))e+=C.power.rgb*dot(n,C.sun.xyz);
        for(uint i=0;i<C.lights;i++){
            float3 l=C.positions[i].xyz-p;
            float dist=max(.01,length(l));
            if(dist<12 && dot(n,l)>0 && clearRay(p,l/dist,dist-.1))
                e+=C.powers[i].rgb*dot(n,l/dist)/(.15+dist*dist);
        }
        L=base*e/PI+m.glow.rgb*(m.finish==7?.08:1.);
        visibility=saturate(q.CommittedRayT()/2);
    }
    bins[lane]=float4(min(L,1.3),visibility);
    GroupMemoryBarrierWithGroupSync();
    [unroll]for(uint stride=16;stride>0;stride>>=1){
        if(lane<stride)bins[lane]+=bins[lane+stride];
        GroupMemoryBarrierWithGroupSync();
    }
    if(lane==0)volume[address(cell)]=bins[0]/32;
}
float3 bounceLight(float3 p,float3 n){
    float3 st=(p+n*.42)*.5-gridBase();
    float3 border=min(st,float3(23,5,23)-st);
    float fade=saturate(min(border.x,border.z)*.5)*saturate(border.y+1);
    float3 sky=lerp(C.horizon.rgb,C.sky.rgb,.5)*(.24+.22*n.y);
    if(fade<=0)return sky;
    st=clamp(st,0,float3(22.999,4.999,22.999));
    float3 f=frac(st),sum=0;float total=0;
    [unroll]for(uint i=0;i<8;i++){
        uint3 off=uint3(i&1,(i>>1)&1,i>>2);
        float4 v=volume[address(uint3(st)+off)];
        float3 w=lerp(1-f,f,float3(off));
        float wt=w.x*w.y*w.z*(.1+v.a)*saturate(.64+dot(n,float3(off)-f));
        total+=wt;sum+=wt*v.rgb;
    }
    return lerp(sky,sky*.32+sum/max(.001,total)*(.86+.45*n.y),fade);
}
float3 directLighting(float3 p,float3 n,float3 v,float3 base,float rough,float metal,inout uint rng,bool gi){
    float3 light=0;
    float3 l=normalize(C.sun.xyz+.00465*cosine(C.sun.xyz,rng));
    if(gi)l=C.sun.xyz;
    if(dot(l,n)>0 && clearRay(p,l,180))light=C.power.rgb*brdf(base,metal,rough,n,v,l);
    // Reservoir sample finite emitters using a distance and cosine bound.
    float total=0,chosen=0,dist=0;
    float3 dir=0,power=0;
    float t=rand(rng);
    for(uint i=0;i<C.lights+C.lines;i++){
        float3 delta,e;
        if(i<C.lights){
            delta=C.positions[i].xyz-p;e=C.powers[i].xyz;
        }else{
            uint j=i-C.lights;
            float3 a=C.starts[j].xyz,b=C.ends[j].xyz;
            if(gi)t=clamp(dot(p-a,b-a)/max(.001,dot(b-a,b-a)),.08,.92);
            delta=lerp(a,b,t)-p;
            float len=length(b-a);
            // Integrate inverse-square falloff along the segment, avoiding
            // a point-like singularity when passing under long strips.
            float r=sqrt(dot(delta,delta)+.1);
            float effective=r*(atan(t*len/r)+atan((1-t)*len/r));
            e=C.radiance[j].xyz*(gi?effective*.68:len);
        }
        float r2=max(.02,dot(delta,delta));
        float w=dot(e,float3(.3,.55,.15))*saturate(dot(n,delta)*rsqrt(r2))/(r2+.1);
        if(gi){
            if(w>.006){
                float3 ld=delta*rsqrt(r2);
                float attenuation=smoothstep(.006,.025,w);
                if(i<C.lights && w>.15 && !clearRay(p,ld,sqrt(r2)-.16))attenuation*=1-smoothstep(.15,.55,w);
                light+=attenuation*e*brdf(base,metal,max(.26,rough),n,v,ld)/(r2+.1);
            }
            continue;
        }
        total+=w;
        if(w>0 && rand(rng)*total<w){
            chosen=w;dist=sqrt(r2);dir=delta/dist;power=e/(r2+.1);
        }
    }
    if(chosen>.00001 && clearRay(p,dir,dist-.16))light+=power*brdf(base,metal,max(.2,rough),n,v,dir)*(total/chosen);
    return light;
}
void renderPaths(uint3 tid,bool gi){
    uint2 xy=tid.xy;
    if(xy.x>=C.width || xy.y>=C.height)return;
    uint k=xy.y*C.width+xy.x;
    float3 accumulated=0;
    float4 features=0,velocity=0;
    float closest=301;
    // Two stratified subpixel samples, with independent scattering paths.
    uint samples=gi?1:2;
    // Pair the water and substrate samples so neither layer disappears.
    [loop] for(uint sampleID=0;sampleID<samples;sampleID++){
    uint rng=k*2654435761u+(C.tick*8+sampleID)*2246822519u;
    float2 jitter=frac(float2(.754877666,.569840296)*float(C.tick%1024)+
                       float2(.5,.5)*(sampleID&1)+float2(.25,.75)*(sampleID>>1))-.5;
    float2 st=(xy+.5+jitter)/float2(C.width,C.height)*2-1;
    float3 o=C.eye.xyz,d=normalize(C.forward.xyz+C.right.xyz*(st.x*C.right.w)+C.up.xyz*(st.y*C.up.w));
    float3 primary=d,sum=0,throughput=1,normal=0;
    float depth=300;
    float materialGuide=0;
    float4 movement=0;
    for(int bounce=0;bounce<5;bounce++){
        RayQuery<RAY_FLAG_NONE> q;
        q.TraceRayInline(world,0,255,ray(o,d,300));
        while(q.Proceed()){
            if(covered(q.CandidateInstanceID(),q.CandidatePrimitiveIndex(),q.CandidateTriangleBarycentrics()))q.CommitNonOpaqueTriangleHit();
        }
        if(q.CommittedStatus()==COMMITTED_NOTHING){
            sum+=throughput*atmosphere(d);break;
        }
        Mat m=mats[q.CommittedInstanceID()];
        uint3 ix=indices(m,q.CommittedPrimitiveIndex());
        float3 b=bary(q.CommittedTriangleBarycentrics());
        ByteAddressBuffer buf=data[NonUniformResourceIndex(m.mesh)];
        float3 p=o+d*q.CommittedRayT();
        float3 v0=asfloat(buf.Load3(ix.x)),v1=asfloat(buf.Load3(ix.y)),v2=asfloat(buf.Load3(ix.z));
        float3x3 nm=(float3x3)q.CommittedWorldToObject3x4();
        float3 gn=normalize(mul(cross(v1-v0,v2-v0),nm));
        if(dot(gn,d)>0)gn=-gn;
        float3 smoothN=asfloat(buf.Load3(ix.x+12))*b.x+asfloat(buf.Load3(ix.y+12))*b.y+asfloat(buf.Load3(ix.z+12))*b.z;
        float3 n=normalize(mul(smoothN,nm));
        if(dot(n,gn)<0)n=-n;
        if(!(dot(n,d)<-.001))n=gn;
        if(bounce==0){
            depth=q.CommittedRayT();normal=n;
            movement.w=m.player?float(m.key):-float(m.key);
            if(m.reproject){
                float3 oldLocal=v0*b.x+v1*b.y+v2*b.z;
                if(m.oldSlot){
                    ByteAddressBuffer oldV=data[NonUniformResourceIndex(m.oldSlot)];
                    oldLocal=asfloat(oldV.Load3(ix.x))*b.x+asfloat(oldV.Load3(ix.y))*b.y+asfloat(oldV.Load3(ix.z))*b.z;
                }
                float4 local=float4(oldLocal,1);
                movement.xyz=float3(dot(m.oldTransform[0],local),dot(m.oldTransform[1],local),dot(m.oldTransform[2],local))-p;
            }
        }
        float2 uv=texcoords(m.mesh,ix,b);
        float2 tc=uv;
        if(m.params.x>0)tc=(abs(n.y)>.65?p.xz:abs(n.x)>.65?p.zy:p.xy)/m.params.x;
        float3 base=m.base.rgb,emission=m.glow.rgb;
        float metal=m.base.w,rough=max(.035,m.glow.w);
        if(m.tex)base*=pow(sampleMap(m.tex,tc).rgb,2.2);
        if(m.orm){
            float3 orm=sampleMap(m.orm,tc).rgb;
            rough=max(.05,orm.y);metal=orm.z;base*=orm.r;
        }
        if(m.normal && bounce==0){
            float2 slope=sampleMap(m.normal,tc).rg*2-1;
            n=normalize(n+basis(n,float3(slope,0))*m.params.z*.55);
            if(dot(d,n)>-.001)n=gn;
        }
        if(m.finish==7){
            float sill=frac(uv.y);
            emission*=.035+.34*exp(-sill*10.);
        }
        float nv=saturate(-dot(n,d));
        if(m.flags&8){
            float3 pos=p-float3(m.head[0].w,m.head[1].w,m.head[2].w);
            float3 local=float3(dot(m.head[0].xyz,pos),dot(m.head[1].xyz,pos),dot(m.head[2].xyz,pos));
            float2 iris=(float2(abs(local.x),local.y)-float2(.0321,1.6512))/.00625;
            iris+=float2(sign(local.x)*dot(m.head[0].xyz,d),dot(m.head[1].xyz,d))*.11;
            float radius=length(iris);
            float angle=atan2(iris.y,iris.x);
            float fibers=.5+.3*sin(angle*67+radius*8)+.2*sin(angle*123-radius*18);
            float3 pigment=lerp(float3(.047,.021,.009),float3(.29,.145,.05),fibers);
            pigment*=smoothstep(.38,.47,radius)*(1-.72*smoothstep(.78,.97,radius));
            base=lerp(pigment,float3(.56,.47,.42),smoothstep(.94,1.045,radius));
            rough=.16;metal=0;
            float3 r=reflect(d,n);
            emission+=.065*atmosphere(r)+float3(1,.93,.81)*1.8*exp(-155*dot(iris-float2(.22*sign(local.x),.28),iris-float2(.22*sign(local.x),.28)));
        }
        if(m.flags&4){
            // Warm wrap from subsurface scattering near a skin terminator.
            float wrap=saturate((dot(n,C.sun.xyz)+.4)/1.4);
            emission+=base*float3(.15,.072,.044)*(.54+wrap);
            rough=clamp(rough,.39,.66);
        }
        if(m.flags&2){
            float sheen=pow(1-nv,3);
            emission+=sqrt(base)*float3(.105,.081,.063)*sheen;
            rough=max(.54,rough);
        }
        if(m.flags&16){
            emission+=sqrt(base)*(.018+.095*pow(1-nv,4));
            rough=max(.62,rough);
        }
        bool glass=m.finish==9;
        float film=0;
        if((m.finish==1 || m.finish==2 || m.finish==7) && abs(gn.y)<.2){
            float2 f=frac(uv),edge=min(f,1-f);
            float2 inset=uv.y<1?float2(.065,.098):m.finish==2?float2(.034,.079):float2(.178,.208);
            glass=all(edge>inset) && abs(f.x-.5)>.009 && abs(f.y-.71)>.01;
            if(glass){
                float seed=hash(floor(uv)+floor(gn.xz*37));
                float on=uv.y<1?1:step(.62,seed);
                float3 tint=seed>.88?float3(.56,.73,1):float3(1,.54,.24);
                float slats=step(.73,f.y)*step(.5,frac(f.y*37));
                // Continue the ray through the pane into the virtual room.
                float2 slope=float2(dot(d.xz,float2(gn.z,-gn.x)),d.y*.86)/max(.04,-dot(gn,d));
                float2 side=lerp(f,1-f,step(0.,slope))/max(abs(slope),.0001);
                float reach=min(1.,min(side.x,side.y));
                float2 hit=f+slope*reach;
                float2 wall=float2(reach==1?hit.x:reach,hit.y);
                float light=.045+.34*hit.y+.15*reach;
                if(hit.y>.995)light+=2.5*step(length(frac(float2(hit.x,reach)*2)-.5),.115);
                if(hit.y<.59)light*=.42+.4*hash(floor(wall*float2(9,5)));
                if(uv.y<1){
                    float2 shelf=frac(wall*float2(12,5));
                    float stock=hash(floor(wall*float2(12,5))+floor(uv));
                    float bottle=step(abs(shelf.x-.5),shelf.y>.47?.073:.24)*step(shelf.y,.48+.32*stock);
                    float rack=step(.16,hit.y)*step(hit.y,.65);
                    light*=1-rack*bottle*.81;
                    light+=rack*.45*step(.92,shelf.y);
                    light+=.28*exp(-20*abs(hit.y-.78));
                    light*=1-.8*step(abs(wall.x-.5),.015);
                }
                emission=tint*(.018+on*(.32+.59*seed))*light*(1-slats*.62);
            }
        }
        if(m.bruise.w>0){
            float radius=length(p-m.bruise.xyz)/m.bruise.w;
            float stain=1-smoothstep(.48,1.,radius+.24*(hash(floor(uv*134))-.5));
            base=lerp(base,base*float3(.39,.07,.08)+float3(.049,.003,.004),stain*.84);
            rough=lerp(rough,.43,stain);
        }
        base=clamp(base,.004,.96);
        if((m.flags&1) && gn.y>.8){
            if(m.finish==3){
                float2 axis=abs(frac(p.xz/48+.5)*48-24);
                float lane=min(axis.x,axis.y),along=max(axis.x,axis.y);
                float wear=1-smoothstep(.12,.27,abs(abs(lane-1.91)-.76));
                base*=1-.29*wear;
                float width=clamp(depth*.00058,.003,.055);
                float chips=.37+.48*patchNoise(p.xz*26);
                if(along>8.5){
                    float stripe=1-smoothstep(.053-width,.053+width,abs(lane-.116));
                    base=lerp(base,float3(.73,.38,.04),stripe*chips);
                    if(abs(lane-3.66)<.06 && frac(along*.2)<.52)base=lerp(base,.55,chips);
                }
                if(along>6.35 && along<8.48 && lane<5.85 && frac((lane+.16)/.91)<.58)
                    base=lerp(base,float3(.58,.58,.54),chips);
            }
            float2 ground=p.xz*float2(.86,.61);
            float pool=.58*patchNoise(ground)+.27*patchNoise(ground*3.1)+.15*patchNoise(ground*10.4);
            float wet=C.forward.w*smoothstep(.34,.71,pool);
            film=smoothstep(.29,.68,wet);
            float2 slope=.004*sin(p.xz*26+sin(p.zx*8.3)+C.sky.w*2)*C.horizon.w;
            float3 waterN=normalize(float3(slope.x,1,slope.y));
            float ci=saturate(-dot(d,waterN)),ct=sqrt(1-(1-ci*ci)/1.776889);
            float2 a=float2(ci,ci*1.333),z=float2(1.333*ct,ct);
            float2 r=(a-z)/(a+z);
            float R=.5*dot(r,r)*film;
            if(bounce==0)materialGuide=-.1-.22*film;
            bool surfaceRay=rand(rng)<R;
            if(gi){
                surfaceRay=R>.018 && bounce==0;
                if(surfaceRay){
                    float3 bed=base*.62*(bounceLight(p,gn)+C.power.rgb*saturate(dot(gn,C.sun.xyz))*.11);
                    sum+=throughput*(1-R)*bed;
                    throughput*=R;
                }
            }else if(bounce==0 && R>.012){
                surfaceRay=(sampleID&1)==0;
                throughput*=2*(surfaceRay?R:1-R);
            }
            if(surfaceRay){
                d=reflect(d,waterN);o=p+gn*.002;
                continue;
            }
            base*=lerp(float3(1,1,1),exp(-float3(.46,.395,.32)/ct),wet);
            rough=lerp(rough,.28,wet);
            n=normalize(lerp(n,waterN,wet*.7));
        }
        if(bounce==0){
            materialGuide=dot(base,float3(.21,.72,.07));
            if(glass)materialGuide=.45+min(.5,emission.x);
            if((m.flags&1) && gn.y>.8){
                materialGuide=-.1-.22*film;
            }
            if(m.finish==9)materialGuide=.82;
        }
        if(glass){
            n=gn;
            float ci=saturate(-dot(d,n)),ct=sqrt(1-(1-ci*ci)/2.3104);
            float2 a=float2(ci,ci*1.52),z=float2(1.52*ct,ct);
            float2 rr=(a-z)/(a+z);
            float F=dot(rr,rr)*.5;
            float R=2*F/(1+F);
            if(m.finish!=9){
                // Evaluate the room and reflected ray together to avoid
                // randomly switching a pixel between sky and dark interior.
                sum+=throughput*(1-R)*exp(-float3(.16,.06,.04)/ct)*emission;
                throughput*=R;
                d=reflect(d,n);o=p+n*.002;
            }else if(gi){
                float3 reflected=reflect(d,n);
                float3 outside=atmosphere(reflected);
                RayQuery<RAY_FLAG_CULL_NON_OPAQUE> windowRay;
                windowRay.TraceRayInline(world,0,255,ray(p+n*.004,reflected,65));
                while(windowRay.Proceed()){}
                if(windowRay.CommittedStatus()==COMMITTED_TRIANGLE_HIT){
                    Mat other=mats[windowRay.CommittedInstanceID()];
                    outside=min(.62,other.base.rgb)*.24+other.glow.rgb*(other.finish==7?.08:1.);
                }
                sum+=throughput*R*outside;
                throughput*=(1-R)*exp(-float3(.53,.36,.29)/ct);
                o=p+refract(d,n,1/1.52)*(.006/ct);
            }else if(rand(rng)<R){
                d=reflect(d,n);o=p+n*.002;
            }else{
                float3 absorption=exp(-(m.finish==9?float3(.53,.36,.29):float3(.16,.06,.04))/ct);
                sum+=throughput*absorption*emission;
                throughput*=absorption;
                // Second interface of parallel automotive glass.
                o=p+refract(d,n,1/1.52)*(.006/ct);
            }
            continue;
        }
        o=p+gn*.0013;
        sum+=throughput*emission;
        if(bounce<2)sum+=throughput*directLighting(o,n,-d,base,rough,metal,rng,gi);
        if(bounce==4)break;
        float3 f0=lerp(.04,base,metal);
        float3 F=f0+(1-f0)*pow(1-saturate(dot(n,-d)),5);
        if(gi){
            sum+=throughput*(1-F)*(1-metal)*base*bounceLight(p,n);
            if(bounce>0 || (metal<.14 && rough>.36))break;
            if(m.finish==8){
                float clear=.042+.958*pow(1-nv,5);
                F=clear+F*(1-clear)*(1-clear)*.68;
                rough*=.46;
            }
            throughput*=F*(1-.65*rough);
            d=reflect(d,n);
            if(dot(d,gn)<=0)break;
            continue;
        }
        float prob=clamp(max(F.x,max(F.y,F.z)),.08,.94);
        if(rand(rng)<prob){
            float a=rand(rng)*2*PI,t=rand(rng);
            float ct=sqrt((1-t)/(1+(pow(rough,4)-1)*t));
            float3 h=basis(n,float3(sqrt(saturate(1-ct*ct))*float2(cos(a),sin(a)),ct));
            float nv=max(.001,-dot(d,n)),vh=max(0.,-dot(d,h));
            d=reflect(d,h);
            float nl=dot(n,d);
            if(nl<=0)break;
            float alpha=pow(rough,4);
            float g=2*nl*nv/max(.00001,nl*sqrt(nv*nv*(1-alpha)+alpha)+nv*sqrt(nl*nl*(1-alpha)+alpha));
            throughput*=(f0+(1-f0)*pow(1-vh,5))*g*vh/max(.00001,prob*nv*ct);
        }else{
            d=cosine(n,rng);throughput*=base*(1-metal)*(1-F)/(1-prob);
        }
        if(dot(gn,d)<=0)break;
        if(bounce>=0){
            float survive=clamp(max(throughput.x,max(throughput.y,throughput.z)),bounce==0?.58:.1,.98);
            if(rand(rng)>survive)break;
            throughput/=survive;
        }
    }
    float fog=1-exp(-C.sun.w*min(110.,depth));
    sum=lerp(sum,C.horizon.rgb,fog*.72);
    if(!all(isfinite(sum)))sum=0;
    if(!gi && sampleID==0 && movement.w>0)samples=4;
    accumulated+=min(sum,5.);
    if(depth<closest){features=float4(normal,materialGuide);closest=depth;velocity=movement;}
    }
    raw[k]=float4(accumulated/float(samples),closest);
    guide[k]=features;
    motion[k]=velocity;
}

[numthreads(8,8,1)]
void trace(uint3 tid:SV_DispatchThreadID){renderPaths(tid,false);}
[numthreads(8,8,1)]
void traceGI(uint3 tid:SV_DispatchThreadID){renderPaths(tid,true);}
// Store positive half-depth and a surface key together in history alpha.
float depthOf(float packed){return f16tof32(asuint(packed)>>16);}
[numthreads(8,8,1)]
void filter(uint3 tid:SV_DispatchThreadID){
    uint2 xy=tid.xy;
    if(xy.x>=C.width || xy.y>=C.height)return;
    uint k=xy.y*C.width+xy.x;
    float4 center=raw[k],g=guide[k];
    float3 sum=0;float total=0;
    bool road=g.w<0;
    float4 mv=motion[k];
    bool moving=dot(mv.xyz,mv.xyz)>.000001;
    float falloff=road?.12:(mv.w>0?.46:.34);
    float3 moment=0;
    // Spatial weights depend on material, depth and surface orientation.
    int radius=C.pass?1:(road?4:2);
    for(int y=-radius;y<=radius;y++)for(int x=-radius;x<=radius;x++){
        int2 s=clamp(int2(xy)+int2(x,y),0,int2(C.width,C.height)-1);
        uint i=s.y*C.width+s.x;
        float4 tap=raw[i];
        float3 delta=guide[i].xyz-g.xyz;
        float dz=(tap.w-center.w)/(.012+(road?.06:.009)*center.w);
        float albedo=guide[i].w-g.w;
        float w=exp2(-falloff*(x*x+y*y)-5*dot(delta,delta)-.25*dz*dz-34*albedo*albedo);
        // Suppress isolated high-energy paths before blending with history.
        float lum=dot(tap.rgb,float3(.21,.72,.07));
        w/=1+lum*(road?3.5:1.35);
        total+=w;sum+=tap.rgb*w;
        moment+=w*tap.rgb*tap.rgb;
        // No albedo sharpening is fed into temporal history.
    }
    float3 col=sum/max(.00001,total);
    float3 sigma=sqrt(max(0.,moment/max(.00001,total)-col*col));
    if(!C.reset){
        float2 st=(xy+.5)/float2(C.width,C.height)*2-1;
        float3 rayDir=normalize(C.forward.xyz+C.right.xyz*st.x*C.right.w+C.up.xyz*st.y*C.up.w);
        float3 rel=C.eye.xyz+rayDir*center.w+mv.xyz-C.oldEye.xyz;
        float z=dot(rel,C.oldForward.xyz);
        float2 uv=.5+.5*float2(dot(rel,C.oldRight.xyz)/C.oldRight.w,dot(rel,C.oldUp.xyz)/C.oldUp.w)/max(.001,z);
        if(z>0 && all(uv>=0) && all(uv<1)){
            float2 pixel=uv*float2(C.width,C.height)-.5;
            int2 origin=int2(floor(pixel));
            float2 f=frac(pixel);
            float3 prev=0;float confidence=0;
            float target=length(rel);
            [unroll]for(int j=0;j<4;j++){
                int2 off=int2(j&1,j>>1);
                int2 old=clamp(origin+off,0,int2(C.width,C.height)-1);
                float4 value=past[old.y*C.width+old.x];
                float2 wt=lerp(1-f,f,float2(off));
                if((asuint(value.w)&65535u)!=uint(abs(mv.w)))continue;
                float dz=abs(depthOf(value.w)-target)/(.009+(road?.016:.004)*center.w);
                float w=wt.x*wt.y*(1-smoothstep(.35,1.25,dz));
                prev+=w*value.rgb;confidence+=w;
            }
            if(confidence>.01){
                prev/=confidence;
                float3 diff=abs(col-prev);
                float change=dot(diff,float3(.21,.72,.07))/(.055+dot(prev,float3(.21,.72,.07)));
                // Reject stale illumination even on the same road or windshield.
                float speed=length(pixel-float2(xy));
                float reactive=smoothstep(.25,1.5,change);
                float keep=C.pass?lerp(.81,.18,reactive):lerp(.945,.32,reactive);
                if(moving)keep=min(keep,.83);
                if(road)keep=min(keep,lerp(.91,.56,smoothstep(.7,12.,speed)));
                float3 radiusRGB=min(sigma*(moving?.78:1.05),.036+col*.85)+.009;
                prev=clamp(prev,col-radiusRGB,col+radiusRGB);
                col=lerp(col,prev,keep*smoothstep(.12,.8,confidence));
            }
        }
    }
    // Restore high-frequency reflectance without sharpening stochastic light.
    // Albedo detail is applied only at display time to avoid feedback.
    history[k]=float4(col,asfloat((f32tof16(center.w)<<16)|uint(abs(mv.w))));
}
// A second, wider reconstruction pass after reprojection. Work in a
// perceptual colour space to keep bright signs from bleeding into walls.
float luminance(float3 c){return dot(c,float3(.2126,.7152,.0722));}
[numthreads(8,8,1)]
void resolve(uint3 tid:SV_DispatchThreadID){
    uint2 xy=tid.xy;
    if(xy.x>=C.width || xy.y>=C.height)return;
    uint k=xy.y*C.width+xy.x;
    float4 center=history[k],g=guide[k];
    center.w=depthOf(center.w);
    float3 c=sqrt(max(0.,center.rgb)),total=0;
    float y0=luminance(c),weight=0;
    float3 nearColor=0;float nearWeight=0;
    float3 glow=0;
    float localPigment=0;
    int taps=C.pass?1:2;
    for(int y=-taps;y<=taps;y++)for(int x=-taps;x<=taps;x++){
        int r2=x*x+y*y;
        int2 off=int2(x,y)*(r2>=4?(g.w<0?3:2):1);
        int2 s=clamp(int2(xy)+off,0,int2(C.width,C.height)-1);
        uint i=s.y*C.width+s.x;
        float4 v=history[i];
        v.w=depthOf(v.w);
        float3 rgb=sqrt(max(0.,v.rgb));
        float dy=(luminance(rgb)-y0)/((g.w<0?.102:.074)+.32*y0);
        float dz=(v.w-center.w)/(.028+(g.w<0?.045:.012)*center.w);
        float4 delta=g-guide[i];
        float w=exp2(-.18*r2-.67*dy*dy-.32*dz*dz-2*dot(delta.xyz,delta.xyz)-18*delta.w*delta.w);
        total+=w*rgb;weight+=w;
        localPigment+=guide[i].w*w;
        if(r2==1){nearColor+=rgb*.25;nearWeight+=abs(luminance(rgb)-y0)*.25;}
        glow+=max(0.,v.rgb-.72)*(C.pass?.11:.04);
    }
    bool actor=motion[k].w>0;
    float3 col=lerp(total/max(.001,weight),c,actor?.27:.08);
    if(C.pass)col=lerp(col,c,.78);
    if(actor && !C.pass)col*=clamp(sqrt((g.w+.045)/(max(0.,localPigment/weight)+.045)),.8,1.24);
    // Suppress isolated bright subpixels and stair steps on silhouettes.
    float edge=smoothstep(.035,.22,nearWeight);
    float isolated=smoothstep(.08,.27,abs(luminance(nearColor)-y0));
    col=lerp(col,nearColor,edge*(.23+.46*isolated));
    col=col*col+.055*glow;
    col*=C.eye.w*1.08;
    col=saturate((col*(2.51*col+.03))/(col*(2.43*col+.59)+.14));
    uint3 rgb=uint3(pow(col,1/2.2)*255+.5);
    output[k]=rgb.x|(rgb.y<<8)|(rgb.z<<16)|0xff000000;
}
