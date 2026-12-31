#include "SceneBodies.hpp"
#include <atlas/scene/Woodland.hpp>
#include <atlas/graphics/Texture.hpp>
#include <atlas/render/RayVolume.hpp>
#include <random>
#include "Birch.hpp"
#include "TrailBed.hpp"

namespace atlas::woodland {
namespace {
struct Batch {
    std::vector<Vertex3D> vertices;
    std::vector<unsigned> indices;
    void quad(unsigned a,unsigned b,unsigned c,unsigned d) {
        indices.insert(indices.end(),{a,b,c,b,d,c});
    }
    void branch(Vec3 p,Vec3 q,Vec3 width,float u,float v,float u2,float v2) {
        auto n=width.cross(q-p).unit();
        unsigned k=vertices.size();
        vertices.insert(vertices.end(),{{p-width,n,u,v},{p+width,n,u2,v},
            {q-width,n,u,v2},{q+width,n,u2,v2}});
        quad(k,k+1,k+2,k+3);
    }
    // Shared ring topology for root flares and trunks.
    void ring(Vec3 p,float r,float yNormal,float v,float scale,int count,bool join) {
        for(int i=0;i<=count;i++) {
            float u=float(i)/count,a=u*6.283185f;
            Vec3 n{sinf(a),0,cosf(a)};
            float radius=r*(1+.085f*cosf(5*a+p.z)+.058f*sinf(3*a+p.x+v));
            unsigned k=vertices.size();
            float slope=-.425f*sinf(5*a+p.z)+.174f*cosf(3*a+p.x+v);
            Vec3 normal=n+Vec3{0,yNormal,0}-Vec3{n.z,0,-n.x}*(.73f*slope);
            vertices.push_back({p+n*radius,normal.unit(),scale*u,v});
            if(i && join) quad(k-count-2,k-count-1,k-1,k);
        }
    }
};
}

struct Forest::Data {
    atlas::detail::SceneBodies bodies;
    std::filesystem::path folder;
    RayVolume rays{{-54,-5,-54},{54,22,54},.375f};
    detail::TrailBed bed;
    Texture mud{(folder/"mud_forest_diff_2k.jpg").string(),(folder/"mud_forest_arm_2k.jpg").string(),1};
    Texture mudN{(folder/"mud_forest_nor_gl_2k.jpg").string(),(folder/"mud_forest_disp_2k.jpg").string(),0};
    Texture woodORM{(folder/"bark_brown_02_arm_2k.jpg").string()};
    Texture stoneORM{(folder/"rock_face_03_arm_2k.jpg").string()};
    Texture soil{(folder/"forest_floor_diff_2k.jpg").string()}, soilN{(folder/"forest_floor_nor_gl_2k.jpg").string()};
    Texture wood{(folder/"bark_brown_02_diff_2k.jpg").string()}, woodN{(folder/"bark_brown_02_nor_gl_2k.jpg").string()};
    Texture stone{(folder/"rock_face_03_diff_2k.jpg").string()}, stoneN{(folder/"rock_face_03_nor_gl_2k.jpg").string()};
    Texture moss{(folder/"mossy_rock_diff_1k.jpg").string()}, mossN{(folder/"mossy_rock_nor_gl_1k.jpg").string()};
    Texture fir{(folder/"fir_tree_01.png").string()}, fern{(folder/"fern_02.png").string()};
    struct Patch { std::unique_ptr<Mesh3D> mesh; Material3D mat; Vec3 center; float range; Vec3 box,extent; };
    std::vector<Patch> patches;
    std::vector<Obstacle> solid;
    std::mt19937 rng{3921};
    float random() {return std::generate_canonical<float,24>(rng);}
    Vec3 radial(float a) {return {sinf(a),0,cosf(a)};}
    // Intersect radial samples with a set of fracture planes. Six faces
    // share edge indices so the surface stays closed after displacement.
    void boulder(Batch& rock,Vec3 p,float r) {
        float seed=13.7f*p.x+4.12f*p.z;
        Vec3 axis=radial(seed),cross={axis.z,0,-axis.x};
        float height=.67f+.18f*sinf(1.7f*seed);
        float width=.83f+.11f*cosf(.57f*seed);
        Vec3 cut[11];
        for(int i=0;i<11;i++) {
            float a=seed*.4f+i*2.39996f;
            cut[i]=(radial(a)+Vec3{0,.84f*cosf(a*1.7f),0}).unit()*(1.09f+.18f*sinf(a*4));
        }
        const int steps=r>1?10:r>.48f?7:4,side=steps+1;
        std::vector<unsigned> grid(side*side*side);
        unsigned first=rock.vertices.size();
        float top=0,extent=0;
        for(int i=0;i<=steps;i++) for(int j=0;j<=steps;j++) for(int k=0;k<=steps;k++) {
            if(i%steps && j%steps && k%steps) continue;
            Vec3 d=Vec3{2.f*i/steps-1,2.f*j/steps-1,2.f*k/steps-1}.unit();
            float limit=std::max(1.f,1.15f*d.y+.24f*d.x-.19f*d.z);
            for(auto plane:cut) limit=std::max(limit,plane.dot(d));
            Vec3 q=d*(1/limit);
            float bed=q.y+.23f*q.x-.17f*q.z;
            float crack=.048f*expf(-powf(16*(bed-.26f-.13f*sinf(seed)),2));
            float chip=.031f*sinf(9*q.x+seed)*cosf(11*q.z+bed*5)+.023f*sinf(19*bed);
            Vec3 v=(axis*q.x+cross*(width*q.z))*(r*(1+chip-crack));
            v.y=r*(height*q.y+.064f*q.x+chip-.06f);
            extent=std::max(extent,hypotf(v.x,v.z));
            top=std::max(top,v.y);
            grid[(i*side+j)*side+k]=rock.vertices.size();
            rock.vertices.push_back({p+v,{},v.y/r,.5f+.5f*sinf(seed)});
        }
        auto triangle=[&](unsigned a,unsigned b,unsigned c) {
            auto& A=rock.vertices[a]; auto& B=rock.vertices[b]; auto& C=rock.vertices[c];
            auto n=(B.position-A.position).cross(C.position-A.position);
            if(n.dot(A.position-p)<0) {std::swap(b,c); n=n*(-1);}
            rock.indices.insert(rock.indices.end(),{a,b,c});
            for(auto idx:{a,b,c}) rock.vertices[idx].normal=rock.vertices[idx].normal+n;
        };
        int stride[]={1,side,side*side};
        for(int f=0;f<3;f++) for(int edge:{0,steps})
        for(int i=0;i<steps;i++) for(int j=0;j<steps;j++) {
            int u=stride[(f+1)%3],v=stride[(f+2)%3];
            int a=edge*stride[f]+i*u+j*v;
            triangle(grid[a],grid[a+u],grid[a+v]);
            triangle(grid[a+v],grid[a+u],grid[a+v+u]);
        }
        for(unsigned i=first;i<rock.vertices.size();i++)
            rock.vertices[i].normal=rock.vertices[i].normal.unit();
        solid.push_back({p,extent,top});
    }
    static constexpr int lightRes=1024;
    std::vector<unsigned char> transmission=std::vector<unsigned char>(lightRes*lightRes*4,255);
    std::unique_ptr<Texture> canopyLight;
    // Accumulate optical thickness at the actual branch locations.
    void shadeBranch(Vec3 p,float radius) {
        float scale=lightRes/mapSpan;
        float x=p.x*scale+lightRes*.5f-.5f,z=p.z*scale+lightRes*.5f-.5f;
        float r=std::max(1.f,radius*scale);
        int level=std::clamp(int(std::round(p.y/5.f)),0,3);
        for(int j=std::max(0,int(z-r));j<=std::min(lightRes-1,int(z+r));++j)
        for(int i=std::max(0,int(x-r));i<=std::min(lightRes-1,int(x+r));++i) {
            float d=((x-i)*(x-i)+(z-j)*(z-j))/(r*r);
            if(d<1) transmission[4*(j*lightRes+i)+level]*=1-.54f*(1-d);
        }
    }
    void pine(Batch& bark,Batch& needles,Vec3 p,float h) {
        float r=.023f*h;
        solid.push_back({p,r*1.17f,h});
        Vec3 lean=radial(random()*6.28f)*(.043f*h);
        float offset=random();
        // Keep the buttress centred on the collision cylinder. Vary the
        // lean above chest height, then let the leader turn towards the sky.
        Vec3 bow=radial(offset*14.61f)*(.041f*h);
        auto trunk=[&](float t){
            float s=std::max(0.f,t-.045f);
            float drift=s*s/(.12f+s);
            return p+lean*(t*t*(.67f+offset*2.35f))+
                   bow*(drift*(1-t)*3.2f)+Vec3{0,h*t,0};
        };
        for(float t:{-.06f,.005f,.036f,.087f,.15f,.28f,.42f,.59f,.74f,.91f,1.f}) {
            float radius=r*(t<.01f?1.64f:t<.04f?1.21f:1.04f-t);
            bark.ring(trunk(t),radius,t<.04f?.32f:.03f,offset+t*6,1,h>6?23:13,t>0);
        }
        // Taper each buttress into the surrounding slope.
        for(int i=0;i<6;i++) {
            Vec3 axis=radial(1.0472f*i+p.x),across={axis.z,0,-axis.x};
            for(int j=0;j<=5;j++) {
                float t=j*.2f;
                Vec3 c=p+axis*(r*(.8f+t*(2.2f+.62f*sinf(i+p.z))));
                c.y=ground(c.x,c.z)-.09f;
                for(int k=0;k<=6;k++) {
                    float a=3.141593f*k/6;
                    auto n=across*cosf(a)+Vec3{0,sinf(a),0};
                    Vec3 pt=c+across*(cosf(a)*r*(.68f-.47f*t));
                    pt.y+=sinf(a)*r*(.22f+1.94f*(1-t)*(1-t));
                    unsigned m=bark.vertices.size();
                    bark.vertices.push_back({pt,n,k*.049f,t*.63f});
                    if(j && k) bark.quad(m-8,m-7,m-1,m);
                }
            }
        }
        float low=h<6?.09f:.22f+random()*.32f;
        // Broken limbs beneath the live crown. Independent sampling keeps
        // the obstacle layout unchanged when branch density changes.
        if(h>6 && fabsf(p.x-path(p.z))<13) {
            std::mt19937 local(unsigned(offset*97531));
            auto rnd=[&](){return std::generate_canonical<float,24>(local);};
            for(float t=.085f+.09f*rnd();t<low;t+=.023f+.043f*rnd()) {
                auto a=radial(rnd()*6.283185f);
                auto dir=(a+Vec3{0,.74f*rnd()-.25f,0}).unit();
                Vec3 side{a.z,0,-a.x},up=dir.cross(side);
                float size=r*(.07f+.12f*rnd()),length=r*(.55f+1.67f*rnd());
                Vec3 base=trunk(t)+a*(r*(.73f-t));
                Vec3 kink=up*((rnd()-.55f)*length*.33f);
                for(int j=0;j<=3;j++) {
                    float f=j/3.f;
                    Vec3 c=base+dir*(length*f)+kink*(f*f);
                    for(int i=0;i<=7;i++) {
                        float angle=i*.897598f;
                        Vec3 n=side*cosf(angle)+up*sinf(angle);
                        float split=j==3?size*.54f*sinf(3*angle+p.x):0;
                        Vec3 pt=c+n*(size*(j==0?1.83f:1.04f-.69f*f))+dir*split;
                        unsigned k=bark.vertices.size();
                        bark.vertices.push_back({pt,(n+dir*.14f).unit(),i*.019f,offset+length*f*.39f});
                        if(i && j) bark.quad(k-9,k-8,k-1,k);
                        if(i>1 && j==3) bark.indices.insert(bark.indices.end(),{k-unsigned(i),k-1,k});
                    }
                }
            }
        }
        float a=random()*6;
        for(int i=0;i<65;i++) {
            float f=i/65.f,t=low+(1-low)*f;
            auto origin=trunk(t);
            a+=2.4f+random()*.52f;
            Vec3 dir=radial(a),across=radial(a+1.57f);
            float length=h*(.12f+.135f*random())*powf(1-f,.55f);
            Vec3 tip=origin+(dir+Vec3{0,.62f*f-.27f,0})*length;
            for(int j=1;j<=4;j++) shadeBranch(origin+(tip-origin)*(.22f*j),length*.24f);
            auto spray=[&](Vec3 start,Vec3 end,Vec3 half) {
                needles.branch(start,end,half,.61f,.162f,.998f,.605f);
            };
            spray(origin,tip,across*(length*.53f));
            for(float side:{-1.f,1.f}) {
                auto from=origin+(tip-origin)*.32f;
                spray(from,tip+(across*(side*.37f)+Vec3{0,-.21f,0})*length,
                    (across+Vec3{0,side*.64f,0})*(length*.29f));
            }
        }
    }
    std::vector<std::pair<Vec3,float>> plantShade;
    void understory(Batch& grass,Batch& plants,float x,float z) {
        float gap=fabsf(x-path(z));
        if(gap<.82f+.5f*random()) return;
        auto p=surface(x,z);
        float size=.34f+random()*.66f;
        if(random()<.22f && gap>1.45f) {
            plantShade.emplace_back(p,.64f*size);
            for(int j=0;j<12;j++) {
                // Three scans in the fern atlas. Follow the rachis with
                // a curved, twisting strip and lift both sides of the leaf.
                struct Frond { float left,right,base,tip; };
                constexpr Frond atlas[]={{.064f,.254f,.041f,.898f},{.292f,.472f,.232f,.985f},
                                         {.706f,.858f,.096f,.898f}};
                auto uv=atlas[j%3];
                float phase=j*2.4f+2.f*sinf(x*3+z);
                Vec3 dir=radial(phase),across={dir.z,0,-dir.x},up{0,1,0};
                float reach=.65f+.14f*cosf(phase*3);
                float rise=.66f+.56f*random(),droop=.43f+.16f*sinf(j*3.71f);
                float width=.095f+.012f*sinf(phase*4);
                for(int i=0;i<=5;i++) {
                    float t=i*.2f;
                    auto center=p+(dir*(reach*t*(.48f+.52f*t))+up*(t*(rise-droop*t)))*size;
                    auto tangent=(dir*(reach*(.48f+1.04f*t))+up*(rise-2*droop*t)).unit();
                    auto normal=tangent.cross(across);
                    float roll=.56f*t*sinf(phase+2.7f*t);
                    auto axis=across*cosf(roll)+normal*sinf(roll);
                    normal=tangent.cross(axis);
                    float fold=.21f+.23f*sinf(t*3.14159f);
                    unsigned k=plants.vertices.size();
                    for(float a:{-1.f,0.f,1.f}) {
                        auto point=center+(axis*a+normal*(fold*a*a))*(size*width);
                        auto n=(normal-axis*(a*fold*1.6f)).unit();
                        plants.vertices.push_back({point,n,std::lerp(uv.left,uv.right,.5f+.5f*a),
                                                   std::lerp(uv.base,uv.tip,t)});
                    }
                    if(i) for(int col=0;col<2;col++) plants.quad(k+col-3,k+col-2,k+col,k+col+1);
                }
            }
        }
        for(int j=0;j<13;j++) {
            Vec3 d=radial(random()*6.28f);
            Vec3 b=p+d*(random()*.26f);
            b.y=ground(b.x,b.z)-.02f;
            Vec3 w=Vec3{d.z,0,-d.x}*(.003f+.005f*random());
            Vec3 n=(d+Vec3{0,.75f,0}).unit();
            Vec3 tip=b+(d*random()*.22f+Vec3{0,.13f+.27f*random(),0})*size;
            unsigned k=grass.vertices.size();
            if(j%3!=0) {
                grass.vertices.insert(grass.vertices.end(),{{b-w,n},{b+w,n},{tip,n,0,1}});
                grass.indices.insert(grass.indices.end(),{k,k+1,k+2});
                continue;
            }
            Vec3 mid=b+(tip-b)*.54f+Vec3{0,.044f*size,0};
            auto bent=(n+Vec3{0,.63f,0}).unit();
            grass.vertices.insert(grass.vertices.end(),{{b-w,n},{b+w,n},
                {mid-w*.61f,bent,0,.51f},{mid+w*.61f,bent,1,.51f},{tip,bent,0,1}});
            grass.quad(k,k+1,k+2,k+3);
            grass.indices.insert(grass.indices.end(),{k+2,k+3,k+4});
        }
    }
    void deadfall(Batch& bark,Batch& moss,Batch& heart,Vec3 p,Vec3 q,float r) {
        Vec3 axis=(q-p).unit(),side=axis.cross({0,1,0}).unit(),up=side.cross(axis);
        auto rim=[&](float t,float a) {
            float split=.065f*sinf(a*7+p.x)+.045f*cosf(a*5+p.z);
            return p+(q-p)*t+(side*cosf(a)+up*sinf(a))*(r*(1-.28f*t+split))
                +axis*(split*(2*t-1));
        };
        for(int i=0;i<18;i++) {
            float a=6.283185f*i/18,b=6.283185f*(i+1)/18;
            auto& batch=(sinf(a)>.42f)?moss:bark;
            for(int j=0;j<=8;j++) {
                float t=j/8.f;
                unsigned k=batch.vertices.size();
                for(float f:{a,b}) batch.vertices.push_back({rim(t,f),side*cosf(f)+up*sinf(f),f*.2f,t*2});
                if(j) batch.quad(k-2,k-1,k,k+1);
            }
            for(float t:{0.f,1.f}) {
                unsigned k=heart.vertices.size();
                Vec3 n=axis*(2*t-1);
                heart.vertices.insert(heart.vertices.end(),{{p+(q-p)*t,n},{rim(t,a),n},{rim(t,b),n}});
                heart.indices.insert(heart.indices.end(),{k,k+1,k+2});
            }
        }
        for(int i=0;i<=12;i++) {
            Vec3 c=p+(q-p)*(i/12.f);
            solid.push_back({c,r*.91f,r});
        }
    }
    void flowers(Batch& stems,Batch& petals,Vec3 p,float h,float phase) {
        Vec3 up{0,1,0}, lean=radial(phase+p.x)*(.13f*h);
        auto stalk=[&](float t){return p+up*(h*t)+lean*(t*t);};
        for(int i=1;i<=6;++i) {
            float t=i/6.f;
            Vec3 q=stalk(t),prev=stalk(t-1.f/6);
            for(auto w:{Vec3{1,0,0},Vec3{0,0,1}})
                stems.branch(prev,q,w*(.0038f-.002f*t),0,t-1.f/6,1,t);
            if(i>3) continue;
            auto d=radial(phase+i*2.4f);
            Vec3 w=d.cross(up)*(.037f*(1-t));
            auto mid=q+d*(h*.138f)+up*.044f,tip=q+d*(h*.26f)+up*.026f;
            unsigned k=stems.vertices.size();
            stems.vertices.insert(stems.vertices.end(),{{q,up,0,t},{mid-w,(up-d*.31f).unit(),0,t},
                {mid+w,(up+d*.31f).unit(),1,t},{tip,up,1,t}});
            stems.quad(k,k+1,k+2,k+3);
        }
        // Bell-shaped foxgloves. The upper buds stay closed, the lower
        // corollas flare and droop more deeply under their own weight.
        for(int i=0;i<11;++i) {
            float t=.46f+.053f*i;
            Vec3 c=stalk(t),dir=radial(phase+i*2.4f);
            Vec3 across=dir.cross(up);
            float size=(.78f+.37f*h)*(1-.046f*i);
            float open=std::min(1.f,(10-i)*.37f);
            constexpr int sides=12;
            for(int j=0;j<=3;++j) {
                float u=j/3.f;
                Vec3 center=c+(dir*(u*.048f)+up*(.008f*u-.029f*u*u*open))*size;
                Vec3 normal=(up+dir*(u*.92f*open)).unit();
                float radius=(j==0?.002f:j==1?.010f:j==2?.014f:.003f+.014f*open)*size;
                unsigned k=petals.vertices.size();
                for(int l=0;l<sides;++l) {
                    float a=l*6.283185f/sides;
                    Vec3 out=across*sinf(a)+normal*cosf(a);
                    float lobe=j==3?open*(.19f*cosf(4*a)-.33f*cosf(a)):0;
                    Vec3 point=center+(out*(1+lobe)+dir*lobe)*radius;
                    petals.vertices.push_back({point,(out-dir*(.32f-.39f*u)).unit(),u,t});
                }
                if(j) for(int l=0;l<sides;++l) {
                    unsigned m=k+l,n=k+(l+1)%sides;
                    petals.quad(m-sides,n-sides,m,n);
                }
            }
        }
    }
    std::unique_ptr<Texture> skyAccess;
    static constexpr float mapSpan=112;
    // Bake separate visibility fields for the canopy and low occluders.
    // Green is ground contact, blue encodes slope height for vertical fade.
    void bakeSky() {
        constexpr int res=1536;
        constexpr float step=mapSpan/res;
        std::vector<unsigned char> data(res*res*4,255);
        for(int z=0;z<res;z++) for(int x=0;x<res;x++) {
            float y=ground((x+.5f)*step-mapSpan/2,(z+.5f)*step-mapSpan/2);
            data[4*(z*res+x)+2]=std::clamp(128.f+24.f*y,0.f,255.f);
        }
        for(const auto& o:solid) {
            float x=(o.root.x+mapSpan/2)/step-.5f,z=(o.root.z+mapSpan/2)/step-.5f;
            bool tree=o.height>2*o.radius;
            float crown=tree?std::min(5.f,o.height*.29f):o.radius*2.7f;
            int r=int(crown/step)+1;
            for(int j=std::max(0,int(z)-r);j<=std::min(res-1,int(z)+r);j++)
            for(int i=std::max(0,int(x)-r);i<=std::min(res-1,int(x)+r);i++) {
                float d=step*sqrtf((x-i)*(x-i)+(z-j)*(z-j));
                if(d>crown) continue;
                float u=d/crown;
                float falloff=(1-u*u)*(1-u*u);
                float gap=std::max(0.f,d-o.radius);
                float contact=expf(-gap/(.12f+.51f*o.radius));
                auto px=data.data()+4*(j*res+i);
                px[0]*=1-(tree?.36f:.13f)*falloff;
                px[1]*=1-.78f*contact;
            }
        }
        // Local sky occlusion under arching fronds and low shrubs.
        for(auto [root,radius]:plantShade) {
            float x=(root.x+mapSpan/2)/step-.5f,z=(root.z+mapSpan/2)/step-.5f;
            int r=int(radius/step)+1;
            for(int j=std::max(0,int(z)-r);j<=std::min(res-1,int(z)+r);j++)
            for(int i=std::max(0,int(x)-r);i<=std::min(res-1,int(x)+r);i++) {
                float d=((x-i)*(x-i)+(z-j)*(z-j))*step*step/(radius*radius);
                if(d<1) data[4*(j*res+i)+3]*=1-.63f*(1-d)*(1-d);
            }
        }
        plantShade.clear();
        skyAccess=std::make_unique<Texture>(res,res,data);
    }
    void trailDetail(Batch& gravel,Batch& twigs,Batch& grass,float x,float z,int seed) {
        std::mt19937 local(seed);
        auto rnd=[&](){return std::generate_canonical<float,24>(local);};
        for(int i=0;i<620;i++) {
            float px=x+rnd()*12,pz=z+rnd()*12;
            float gap=fabsf(px-path(pz));
            if(gap>4.6f || (gap<.81f && rnd()<.84f)) continue;
            auto p=surface(px,pz);
            float a=rnd()*6.28f;
            Vec3 d=radial(a),w={d.z,0,-d.x};
            if(i%6==0) {
                float width=.003f+.008f*rnd();
                p.y+=width;
                auto joint=[&](Vec3 center,float radius,bool join) {
                    unsigned base=twigs.vertices.size();
                    for(unsigned k=0;k<5;k++) {
                        float angle=k*1.256637f;
                        auto n=w*cosf(angle)+Vec3{0,sinf(angle),0};
                        twigs.vertices.push_back({center+n*radius,n,
                            .54f+.043f*cosf(angle),.8f*center.dot(d)});
                        unsigned i=base+k,next=base+(k+1)%5;
                        if(join) twigs.quad(i-5,next-5,i,next);
                    }
                };
                joint(p,width,false);
                for(int j=0;j<3;j++) {
                    Vec3 v=(d+w*(rnd()-.5f))*(.04f+.13f*rnd());
                    Vec3 q=surface(p.x+v.x,p.z+v.z);
                    width*=.73f;
                    q.y+=width;
                    Vec3 segment{v.x,0,v.z};
                    bed.shade((p+q)*.5f,segment.unit(),.83f*sqrtf(segment.dot(segment)),.017f+width*2,.68f);
                    joint(q,width,true);
                    p=q;
                }
            } else if(i%3==0 || gap<.94f) {
                for(int j=0;j<5;j++) {
                    float r=.009f+.054f*rnd()*rnd();
                    auto q=surface(px+.28f*(rnd()-.5f),pz+.28f*(rnd()-.5f));
                    float h=r*(.26f+.61f*rnd());
                    bed.shade(q,d,.017f+2.18f*r,.016f+1.79f*r,.89f);
                    unsigned start=gravel.vertices.size();
                    for(int k=0;k<6;k++) {
                        auto dir=radial(a+1.047198f*k);
                        float u=.64f+.37f*rnd();
                        auto b=dir*(r*u)+d*(.34f*r*dir.dot(d));
                        Vec3 uv=(q+b)*2.1f;
                        gravel.vertices.push_back({q+b-Vec3{0,.012f,0},dir,uv.x,uv.z});
                        uv=(q+b*.68f)*2.1f;
                        gravel.vertices.push_back({q+b*.68f+Vec3{0,h*u,0},(dir+Vec3{0,1,0}).unit(),uv.x,uv.z});
                        unsigned v=start+k*2,next=start+((k+1)%6)*2;
                        gravel.quad(v,next,v+1,next+1);
                        gravel.indices.insert(gravel.indices.end(),{v+1,next+1,start+12});
                    }
                    gravel.vertices.push_back({q+Vec3{0,h*1.14f,0},{0,1,0},2.1f*q.x,2.1f*q.z});
                }
            } else {
                float height=.051f+.19f*rnd();
                for(int j=0;j<26;j++) {
                    Vec3 dir=radial(a+j*2.4f);
                    auto root=p+dir*(.06f*rnd());
                    root.y=ground(root.x,root.z)-.013f;
                    auto across=Vec3{dir.z,0,-dir.x}*(.002f+.004f*rnd());
                    Vec3 tip=root+(dir*(.24f+.76f*rnd())+Vec3{0,.42f+.66f*rnd(),0})*height;
                    auto mid=root+(tip-root)*.43f+Vec3{0,.21f*height,0};
                    auto n=(dir+Vec3{0,.35f,0}).unit();
                    unsigned k=grass.vertices.size();
                    grass.vertices.insert(grass.vertices.end(),{{root-across,n},{root+across,n},
                        {mid-across*.62f,n,0,.54f},{mid+across*.62f,n,1,.54f},{tip,{0,1,0},0,1}});
                    grass.quad(k,k+1,k+2,k+3);
                    grass.indices.insert(grass.indices.end(),{k+2,k+3,k+4});
                }
            }
        }
    }
    // A quarter-metre grid with 3x refinement along the path and waterlines. Decisions
    // use global lattice coordinates, including the neighbours of a tile.
    static void terrain(Batch& earth,int x,int z) {
        constexpr int cells=48,side=cells*3+1;
        bool fine[cells+2][cells+2]{};
        if(x>=-12 && x<12) {
            for(int j=0;j<=cells+1;j++) for(int i=0;i<=cells+1;i++) {
                float px=x+(i-.5f)*.25f,pz=z+(j-.5f)*.25f;
                if(fabsf(px-path(pz))<2.6f) fine[j][i]=true;
                for(auto& basin:basins) {
                    if(fabsf(px-basin.center.x)<2.35f*basin.width+.18f &&
                       fabsf(pz-basin.center.z)<2.35f*basin.length+.18f) {
                        fine[j][i]=true;
                        break;
                    }
                }
            }
        }
        std::vector<int> lookup(side*side,-1);
        auto point=[&](int i,int j)->unsigned {
            int& index=lookup[j*side+i];
            if(index<0) {
                auto p=surface((x*12+i)/12.f,(z*12+j)/12.f);
                float dx=ground(p.x-.04f,p.z)-ground(p.x+.04f,p.z);
                float dz=ground(p.x,p.z-.04f)-ground(p.x,p.z+.04f);
                index=int(earth.vertices.size());
                earth.vertices.push_back({p,Vec3{dx,.08f,dz}.unit(),p.x*.31f,p.z*.31f});
            }
            return unsigned(index);
        };
        for(int j=1;j<=cells;j++) for(int i=1;i<=cells;i++) {
            int u=3*(i-1),v=3*(j-1);
            if(fine[j][i]) {
                for(int l=v;l<v+3;l++) for(int k=u;k<u+3;k++)
                    earth.quad(point(k,l),point(k,l+1),point(k+1,l),point(k+1,l+1));
                continue;
            }
            bool west=fine[j][i-1],south=fine[j+1][i],east=fine[j][i+1],north=fine[j-1][i];
            if(!(west || south || east || north)) {
                earth.quad(point(u,v),point(u,v+3),point(u+3,v),point(u+3,v+3));
                continue;
            }
            // Fan to exactly the same boundary vertices as the denser cell.
            unsigned center=point(u+1,v+1);
            auto edge=[&](int a,int b,int du,int dv,bool split) {
                int step=split?1:3;
                for(int k=0;k<3;k+=step)
                    earth.indices.insert(earth.indices.end(),{center,point(a+du*k,b+dv*k),
                        point(a+du*(k+step),b+dv*(k+step))});
            };
            edge(u,v,0,1,west); edge(u,v+3,1,0,south);
            edge(u+3,v+3,0,-1,east); edge(u+3,v,-1,0,north);
        }
    }
    void patch(Batch& b,Material3D m,float range,float x,float z) {
        if(b.indices.empty()) return;
        Vec3 low=b.vertices.front().position,high=low;
        for(auto& v:b.vertices) {
            auto p=v.position;
            low={std::min(low.x,p.x),std::min(low.y,p.y),std::min(low.z,p.z)};
            high={std::max(high.x,p.x),std::max(high.y,p.y),std::max(high.z,p.z)};
        }
        auto extent=(high-low)*.5f;
        if(m.foliage>0) extent=extent+Vec3{.37f,.25f,.30f};
        patches.push_back({std::make_unique<Mesh3D>(b.vertices,b.indices,Mesh3D::Layout::Spatial),m,{x+6,0,z+6},
                           range,(low+high)*.5f,extent});
    }

    detail::BirchMaps birch;
    void groves(Material3D bark) {
        bark.albedo=birch.paper.get(); bark.normalMap=birch.normal.get();
        bark.normalScale=.67f; bark.orm=nullptr;
        bark.color={1.37f,1.43f,1.49f};
        Material3D green{{2.42f,2.25f,1.07f},0,.83f,{},0,birch.leaf.get()};
        green.foliage=.018f;

        // Sample independently after placing all the conifers, boulders
        // and fallen logs. The clear corridor also allows for branch reach.
        for(int ix=-2;ix<2;ix++) for(int iz=-4;iz<4;iz++) {
            float x=ix*12,z=iz*12;
            Batch stems,leaves;
            unsigned seed=13579+301*(ix+2)+10459*(iz+4);
            detail::Sampler rng(seed);
            detail::Birch<Batch> tree{stems,leaves,detail::Sampler(seed+93)};
            bool edge=ix==-1 || ix==0;
            int groups=edge?4:1;
            for(int j=0;j<groups;j++) {
                float cx=x+rng.between(1,11),cz=z+rng.between(1,11);
                bool pioneer=edge && j>=2;
                float side=ix==-1?-1.f:1.f;
                if(pioneer) {
                    cz=z+6*(j-2)+rng.between(1,5);
                    cx=path(cz)+side*rng.between(3.2f,4.65f);
                }
                int siblings=2+int(3*rng());
                for(int l=0;l<siblings;l++) {
                    Vec3 d=radial(rng()*6.28f)*rng.between(.48f,2.52f);
                    if(pioneer) d=d*.69f;
                    auto root=surface(cx+d.x,cz+d.z);
                    float gap=fabsf(root.x-path(root.z));
                    if(gap<(side>0?3.2f:2.41f) || gap>18) continue;
                    float h=std::min(gap*1.38f,rng.between(2.2f,6.45f));
                    float r=h*rng.between(.012f,.026f);
                    bool clear=true;
                    for(const auto& o:solid) {
                        auto v=o.root-root;
                        float reach=o.radius+r+.41f;
                        if(v.x*v.x+v.z*v.z<reach*reach) { clear=false; break; }
                    }
                    if(!clear) continue;
                    solid.push_back({root,r+.045f,h});
                    tree.grow(root,h,r,[&](Vec3 p,float radius) { shadeBranch(p,radius); });
                }
            }
            bodies.mesh(stems);
            patch(stems,bark,37,x,z);
            patch(leaves,green,37,x,z);
        }
    }

    std::vector<std::unique_ptr<Mesh3D>> sheets;
    explicit Data(const std::filesystem::path& textures,std::shared_ptr<PhysicsWorld> physics):bodies(physics),folder(textures) {
        // Use the terrain lattice, including its diagonal. The boundary
        // lies inside the raised bank instead of spanning the downhill side.
        for(auto& basin:basins) {
            Batch b;
            int x0=int(roundf(basin.center.x*12)),z0=int(roundf(basin.center.z*12));
            constexpr int side=49;
            for(int j=-24;j<=24;j++) for(int i=-24;i<=24;i++) {
                float x=(x0+i)/12.f,z=(z0+j)/12.f;
                unsigned k=b.vertices.size();
                b.vertices.push_back({{x,0,z},{0,1,0},x,z});
                if(i>-24 && j>-24 && basin.radius(x-1.f/24,z-1.f/24)<1.11f)
                    b.quad(k-side-1,k-1,k-side,k);
            }
            sheets.push_back(std::make_unique<Mesh3D>(b.vertices,b.indices));
        }
        for(auto t:{&soil,&soilN,&wood,&woodN,&stone,&stoneN,&moss,&mossN,&mud,&mudN,&woodORM,&stoneORM}) t->repeat();
        for(auto t:{&soil,&soilN,&mud,&mudN}) t->anisotropy(4);
        fern.anisotropy(4);
        wood.anisotropy(2); stone.anisotropy(2);
        Material3D dirt{{1.65f,1.67f,1.55f},0,.84f,{},0,&mud,&mudN};
        dirt.puddles=true; dirt.finish=Finish3D::Trail;
        dirt.cover=&soil; dirt.coverNormal=&soilN;
        Material3D bark{{.67f,.66f,.59f},0,.86f,{},0,&wood,&woodN};
        bark.cover=&moss; bark.coverNormal=&mossN; bark.finish=Finish3D::Bark;
        Material3D rock{{.71f,.73f,.76f},0,.87f,{},0,&stone,&stoneN};
        rock.orm=&stoneORM; bark.orm=&woodORM;
        rock.cover=&moss; rock.coverNormal=&mossN;
        Material3D covered{{.65f,.8f,.55f},0,.89f,{},.34f,&moss,&mossN};
        Material3D fallen{{2.11f,.56f,.71f},0,.77f,{},.42f,birch.leaf.get()};
        Material3D leaves{{1.1f,1.3f,.82f},0,.9f,{},0,&fir};
        leaves.alphaCutoff=.29f; leaves.foliage=.075f;
        auto frond=leaves; frond.albedo=&fern; frond.color={2.2f,2.7f,1.45f}; frond.foliage=.037f; frond.translucency=.82f;
        Material3D blade{{.17f,.295f,.055f}}; blade.foliage=.042f; blade.translucency=.66f;
        for(int ix=-6;ix<6;ix++) for(int iz=-6;iz<6;iz++) {
            float x=ix*12,z=iz*12;
            Batch earth,trees,canopy,rocks,grass,plants,lichen,litter,shrubs,heart,petals;
            terrain(earth,ix*12,iz*12);
            for(int i=0;i<15;i++) {
                auto p=surface(x+12*random(),z+12*random());
                if(fabsf(p.x-path(p.z))<2.1f) continue;
                if(i<10) {
                    pine(trees,canopy,p,i<8?9+random()*11:2+random()*3);
                } else {
                    float r=.22f+random()*1.23f;
                    boulder(rocks,p,r);
                }
            }
            if(std::abs(ix+.5f)<4.5f && std::abs(iz+.5f)<4.5f)
                for(int i=0;i<670;i++) understory(grass,plants,x+12*random(),z+12*random());
            std::mt19937 scatter(3341+ix*35+iz);
            auto rnd=[&](){return std::generate_canonical<float,24>(scatter);};
            for(int l=0;l<520;l++) {
                float px=x+rnd()*12,pz=z+rnd()*12;
                float gap=fabsf(px-path(pz));
                if(gap>3 || (gap<.74f && rnd()<.84f)) continue;
                Vec3 dir=radial(6.28f*rnd()),w={dir.z,0,-dir.x};
                float size=.028f+.059f*rnd();
                bed.shade({px,0,pz},dir,.014f+.81f*size,.016f+.45f*size,.63f);
                unsigned first=litter.vertices.size();
                // Reuse the birch vein atlas, with curled edges and
                // a folded midrib that catches light along its length.
                float curl=.22f*sinf(px*28+pz*13);
                float hue=float(l%4);
                for(int k=0;k<=6;k++) {
                    float t=k/6.f,spread=sinf(t*3.14159f);
                    for(float side:{-1.f,0.f,1.f}) {
                        auto b=dir*(size*(t-.5f))+w*(side*size*.32f*spread);
                        auto q=surface(px+b.x,pz+b.z);
                        q.y+=.0035f+size*(.14f*spread+.07f*side*side*spread+curl*(t-.5f)*side*spread);
                        auto n=Vec3{0,1,0}-w*(side*.37f+curl*t)-dir*(.36f*cosf(t*3.14159f));
                        float u=(hue+.5f+.47f*side*spread)*.25f;
                        litter.vertices.push_back({q,n.unit(),u,t});
                    }
                    unsigned index=first+k*3;
                    if(k) for(int j=0;j<2;j++) litter.quad(index-3+j,index-2+j,index+j,index+1+j);
                }
            }
            // Arching canes with paired leaves. Keep the trail clear and
            // use the local seed so adding shrubs does not move colliders.
            if(std::abs(ix+.5f)<4.5f && std::abs(iz+.5f)<4.5f)
            for(int i=0;i<32;i++) {
                float px=x+rnd()*12,pz=z+rnd()*12;
                if(fabsf(px-path(pz))<1.42f) continue;
                auto root=surface(px,pz);
                float height=.34f+.64f*rnd();
                plantShade.emplace_back(root,.66f*height);
                for(int stem=0;stem<6;stem++) {
                    Vec3 axis=radial(stem*2.4f+rnd()),across={axis.z,0,-axis.x};
                    Vec3 prev=root;
                    float h=height*(.45f+.55f*rnd());
                    for(int node=1;node<=6;node++) {
                        float t=node/6.f;
                        auto joint=root+axis*(height*.65f*t*t)+Vec3{0,h*t,0};
                        shrubs.branch(prev,joint,across*.004f,0,(node-1)/6.f,1,t);
                        prev=joint;
                        if(node<2) continue;
                        for(float side:{-1.f,1.f}) {
                            auto dir=(axis*.52f+across*side+Vec3{0,.36f*rnd(),0}).unit();
                            Vec3 w={dir.z,0,-dir.x};
                            float size=.083f+.102f*rnd();
                            for(int l=0;l<=4;l++) {
                                float u=l*.25f,bend=sinf(3.14159f*u);
                                Vec3 q=joint+dir*(u*size)+Vec3{0,.038f*bend,0};
                                unsigned k=shrubs.vertices.size();
                                for(float a:{-1.f,0.f,1.f}) {
                                    auto n=(Vec3{0,1,0}+w*(a*.46f)+dir*(u-.5f)).unit();
                                    auto pt=q+w*(a*size*.24f*bend)+Vec3{0,.009f*a*a*bend,0};
                                    shrubs.vertices.push_back({pt,n,a,t});
                                }
                                if(l) for(int j=0;j<2;j++) shrubs.quad(k+j-3,k+j-2,k+j,k+j+1);
                            }
                        }
                    }
                }
            }
            if(std::abs(ix+.5f)<4.5f && std::abs(iz+.5f)<4.5f) {
                for(int i=0;i<3;i++) {
                    auto p=surface(x+12*rnd(),z+12*rnd());
                    auto d=radial(6.28f*rnd())*(2.1f+2.7f*rnd());
                    auto q=surface(p.x+d.x,p.z+d.z);
                    float a=p.x-path(p.z),b=q.x-path(q.z);
                    if(a*b<0 || std::min(fabsf(a),fabsf(b))<1.92f) continue;
                    float r=.12f+.13f*rnd();
                    p.y+=r*.64f; q.y+=r*.64f;
                    deadfall(trees,lichen,heart,p,q,r);
                }
                for(int i=0;i<26;i++) {
                    float px=x+rnd()*12,pz=z+rnd()*12;
                    float gap=fabsf(px-path(pz));
                    if(gap<1.23f || gap>4.5f) continue;
                    for(int j=0;j<7;j++) {
                        auto p=surface(px+rnd()*.6f-.3f,pz+rnd()*.6f-.3f);
                        flowers(shrubs,petals,p,.31f+.46f*rnd(),j*2.3f);
                    }
                }
            }
            auto add=[&](Batch& b,Material3D m,float range) { patch(b,m,range,x,z); };
            if(std::abs(ix)<=1 && std::abs(iz+.5f)<4.5f) {
                Batch gravel,twigs;
                trailDetail(gravel,twigs,grass,x,z,8473+ix*37+iz);
                Material3D pebbles{{.95f,.84f,.72f},0,.83f,{},.33f,&stone,&stoneN};
                pebbles.normalScale=.64f;
                add(gravel,pebbles,18);
                add(twigs,Material3D{{1.14f,.85f,.61f},0,.88f,{},.31f,&wood},18);
            }
            bodies.mesh(earth,.82f);
            bodies.mesh(trees);
            bodies.mesh(rocks,.67f);
            bodies.mesh(heart);
            rays.addTriangles(trees.vertices,trees.indices,{.128f,.071f,.043f});
            rays.addTriangles(rocks.vertices,rocks.indices,{.123f,.148f,.091f});
            add(earth,dirt,64); add(trees,bark,61); add(rocks,rock,48);
            add(lichen,covered,48); add(litter,fallen,22);
            auto bush=blade;
            bush.color={.123f,.231f,.052f}; bush.foliage=.024f; bush.translucency=.47f;
            add(shrubs,bush,19);
            auto violet=bush; violet.color={.68f,.18f,.34f}; violet.corolla=true;
            add(petals,violet,17);
            add(heart,Material3D{{.26f,.118f,.049f},0,.81f,{},.87f},37);
            add(canopy,leaves,46); add(plants,frond,25); add(grass,blade,23);
        }
        auto visibility=bed.bake();
        for(auto& patch:patches)
            if(patch.mat.finish==Finish3D::Trail) patch.mat.glossMap=visibility;
        groves(bark);
        rays.upload();
        bakeSky();
        canopyLight=std::make_unique<Texture>(lightRes,lightRes,transmission);
        transmission.clear();
        transmission.shrink_to_fit();
    }
    void submit(Scene3D& s,Vec3 p) {
        bed.update(s,p);
        s.rays=&rays;
        s.skyAccess=skyAccess.get();
        s.canopy=canopyLight.get();
        s.skyAccessSpan=mapSpan;
        auto view=(s.camera.target-s.camera.eye).unit();
        s.planarPuddles=false;
        s.secondaryMirror={};
        if(s.wetness>.02f) {
            Material3D water{{.17f,.13f,.073f},0,.26f};
            water.finish=Finish3D::ShallowWater;
            water.puddles=true;
            // At most two basins intersect this radius along the trail.
            constexpr float reach=6.55f;
            for(size_t index=0;index<sheets.size();index++) {
                auto& basin=basins[index];
                Vec3 c=basin.center;
                c.y-=.042f*(1-s.wetness);
                Vec3 d=c-p;
                float dist=hypotf(d.x,d.z);
                if(dist>23.f) continue;
                Vec3 size{1.58f*basin.width,.01f,1.41f*basin.length};
                auto model=Matrix4::translation(0,c.y,0);
                s.objects.push_back({*sheets[index],model,water,false,c,size,false});
                if(dist<reach && s.camera.eye.y>c.y && !s.aperture) {
                    float t=std::clamp((reach-dist)/2.2f,0.f,1.f);
                    float weight=t*t*(3-2*t);
                    if(s.planarPuddles) s.secondaryMirror={c,size,weight};
                    else {
                        s.puddleLevel=c.y;
                        s.planarCenter=c; s.planarExtent=size;
                        s.planarWeight=weight;
                        s.planarPuddles=true;
                    }
                }
            }
        }
        for(auto& batch:patches) {
            // Short vegetation beyond the rear plane cannot cast onto the
            // foreground. Retain the canopy for off-camera shadows.
            auto offset=batch.center-s.camera.eye;
            if(batch.range<=25 && view.x*offset.x+view.z*offset.z < -10) continue;
            auto d=batch.center-p; d.y=0;
            if(d.dot(d)<batch.range*batch.range)
                s.objects.push_back({*batch.mesh,Matrix4::identity(),batch.mat,true,batch.box,batch.extent,batch.range>25});
        }
    }
};

Forest::Forest(const std::filesystem::path& textures,std::shared_ptr<PhysicsWorld> physics)
    :data(std::make_unique<Data>(textures,physics)),solid(data->solid) {}
Forest::~Forest()=default;
void Forest::submit(Scene3D& scene,Vec3 observer) const {
    data->submit(scene,observer);
}
}
