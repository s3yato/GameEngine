#include <atlas/physics/CrushFrame.hpp>
#include "SceneBodies.hpp"
#include <atlas/physics/PhysicsProps.hpp>
#include <map>
#include <unordered_map>
#include <set>
#include <atlas/scene/CityDistrict.hpp>
#include <atlas/scene/WorldStream.hpp>
#include <atlas/graphics/Texture.hpp>
#include <array>
#ifdef ATLAS_HAS_ASSIMP
#include "Promenade.hpp"
#endif
#include <random>
#include <utility>

namespace atlas {
namespace {
struct Batch {
    std::vector<Vertex3D> vertices;
    std::vector<unsigned> indices;
    void quad(unsigned a,unsigned b,unsigned c,unsigned d) {
        indices.insert(indices.end(),{a,b,c,b,d,c});
    }
};
// Shared alpha-tested frond. The same coverage drives the main draw,
// reflection probes and shadows. Both sides grow from a continuous midrib.
Texture frondMap() {
    constexpr int w=256,h=1024;
    std::vector<unsigned char> pixels(w*h*4);
    for(int y=0;y<h;y++) for(int x=0;x<w;x++) {
        float t=(y+.5f)/h,u=(x+.5f)/w*2-1;
        float r=fabsf(u);
        float row=(t-.072f*r-.027f*r*r)*43+(u<0?.42f:0);
        float id=floorf(row),f=row-id;
        float length=.82f+.15f*sinf(id*27.3f+copysignf(3.9f,u));
        if(sinf(id*19.7f+copysignf(1.7f,u))>.93f) length*=.48f;
        float vein=.68f+.16f*cosf(f*6.28f)+.09f*sinf(id*17.53f);
        bool stem=r<.059f*(1-t)+.014f;
        bool blade=r<length && fabsf(f-.5f)<.45f-.31f*r;
        int k=(y*w+x)*4;
        pixels[k]=stem?197:174*vein;
        pixels[k+1]=stem?221:234*vein;
        pixels[k+2]=stem?102:132*vein;
        pixels[k+3]=stem || blade?255:0;
    }
    return Texture(w,h,pixels);
}
// Four age classes in one atlas. Blade outlines are geometric, so the
// silhouette stays intact in the shadow map and at coarse mip levels.
Texture broadLeaves() {
    constexpr int width=128,height=256;
    std::vector<unsigned char> pixels(width*4*height*4);
    constexpr Vec3 shades[]={{122,152,92},{133,182,95},{176,198,92},{212,201,107}};
    for(int y=0;y<height;y++) for(int x=0;x<width*4;x++) {
        float a=fabsf((x%width+.5f)*2/width-1),t=(y+.5f)/height;
        float rib=std::max(0.f,1.f-23.f*a);
        float side=.5f+.5f*cosf((t-.18f*a-.054f*a*a)*56.55f);
        float vein=powf(side,14.f)*(1-a);
        float mottle=sinf(71*t+13*a)*sinf(a*35-t*8);
        Vec3 c=shades[x/width]*(.74f+.22f*t+.05f*mottle+.087f*vein)+Vec3{41,27,9}*rib;
        auto k=(y*width*4+x)*4;
        pixels[k]=c.x; pixels[k+1]=c.y; pixels[k+2]=c.z; pixels[k+3]=255;
    }
    return Texture(width*4,height,pixels);
}
struct Maps {
    Texture diffuse,normal,orm;
    Maps(const std::string& root,const std::string& name,const std::string& size)
        :diffuse(root+name+"_diff_"+size+".jpg"),normal(root+name+"_nor_gl_"+size+".jpg"),
         orm(root+name+"_arm_"+size+".jpg") {
        for(auto* tex:{&diffuse,&normal,&orm}) {
            tex->repeat();
            tex->anisotropy(4);
        }
    }
    void apply(Material3D& m,float tile,float strength) const {
        m.tileMetres=tile;
        m.albedo=&diffuse;
        m.normalMap=&normal;
        m.orm=&orm;
        m.normalScale=strength;
    }
};
}
struct CityDistrict::Impl {
    Maps asphalt,paving,brick,plaster,lime,terrazzo,palmSkin;
    Texture fronds=frondMap(),broad=broadLeaves();
    Texture panorama{std::string(ATLAS_URBAN_DIR)+"/industrial_sunset_puresky_4k.hdr"};
    enum Surface { Road,Walk,Stucco,Coral,Glass,Trim,Steel,Amber,Blue,Red,Bark,Leaf,Paint,Tyre,Chrome,Window,Canvas,Hydrant,Frond,Peach,Ice,Orchid,Marble,Gold,Rose,Mint,Trunk,Ocean,Pearl,WhiteLED,FrontSpokes,RearSpokes,Glazing,Crown,Wheels,Count=Wheels+16 };
    struct Block { Vec3 center,half; };
    struct Parking { Vec3 pos; bool reverse; Surface paint; int style; };
    struct Fixture {Vec3 base;float sign;int type;BodyHandle body{};};
    struct Data {
        std::array<Batch,Count> batches;
        std::vector<Fixture> fixtures;
        std::vector<Block> blocks;
        std::vector<PointLight> lights;
        std::vector<LineLight> strips;
        std::vector<Parking> parked;
        Vec3 origin{};
        bool coarse=false;
        void face(Surface type,Vec3 p,Vec3 u,Vec3 v,float cols=1,float rows=1) {
            Batch& b=batches[type];
            Vec3 n=u.cross(v).unit();
            unsigned i=b.vertices.size();
            p=p+origin;
            b.vertices.insert(b.vertices.end(),{{p,n,0,0},{p+u,n,cols,0},{p+v,n,0,rows},{p+u+v,n,cols,rows}});
            b.quad(i,i+1,i+2,i+3);
        }
        void box(Surface type,Vec3 c,Vec3 size,int floors=0,bool solid=false) {
            if(solid) blocks.push_back({origin+c,size*.5f});
            Vec3 p=c-size*.5f,x{size.x,0,0},y{0,size.y,0},z{0,0,size.z};
            float a=floors?roundf(size.x/2.6f):1,b=floors?roundf(size.z/2.6f):1,h=std::max(1,floors);
            face(type,p+z,x,y,a,h); face(type,p+x,x*(-1),y,a,h);
            face(type,p+x+z,z*(-1),y,b,h); face(type,p,z,y,b,h);
            face(type,p+y,z,x); face(type,p,x,z);
        }
        void tube(Surface type,Vec3 a,Vec3 b,float r,float end,int sides=8) {
            if(coarse) sides=std::max(5,sides/2);
            Vec3 axis=(b-a).unit();
            Vec3 u=axis.cross(fabsf(axis.y)>.9f?Vec3{1,0,0}:Vec3{0,1,0}).unit(),v=axis.cross(u);
            Batch& batch=batches[type];
            unsigned first=batch.vertices.size();
            for(int i=0;i<=sides;i++) {
                float t=6.283185f*i/sides;
                auto n=u*cosf(t)+v*sinf(t);
                batch.vertices.push_back({origin+a+n*r,n,float(i)/sides,0});
                batch.vertices.push_back({origin+b+n*end,n,float(i)/sides,type==Trunk?axis.dot(b-a)*.79f:1.f});
                unsigned j=first+2*i;
                if(i) batch.quad(j-2,j,j-1,j+1);
            }
        }
        void palm(Vec3 p,float height,float phase) {
            Vec3 lean{.47f*cosf(phase),0,.57f*sinf(phase)};
            auto stem=[&](float t) {
                return p+Vec3{0,height*t,0}+lean*(t+.36f*sinf(t*3.141593f));
            };
            Vec3 crown=stem(1);
            for(int j=0;j<5;j++)
                tube(Trunk,stem(j*.2f),stem((j+1)*.2f),.219f-.021f*j,.198f-.021f*j,10);
            tube(Trunk,stem(.92f),crown,.121f,.242f,10);
            blocks.push_back({origin+p+Vec3{0,height*.5f,0},{.21f,height*.5f,.21f}});
            int count=18+int(phase)%6;
            for(int i=0;i<count;++i) {
                float a=i*2.39996f+phase+.23f*sinf(i*7.9f);
                float age=float(i)/count;
                float lift=1.28f-1.66f*age+.19f*sinf(a*4.73f);
                float length=2.16f+.84f*sinf(3.14f*age)+.56f*cosf(8*a);
                Vec3 dir{cosf(a),0,sinf(a)},side{dir.z,0,-dir.x};
                auto point=[&](float t){
                    float hang=age*age*t*t;
                    return crown+dir*(t*length-.97f*hang)+side*(.33f*t*t*sinf(6*a))
                        +Vec3{.32f*t*t,3.48f*lift*t-2.28f*t*t+.076f*sinf(6*t+a),.16f*t*t};
                };
                auto& b=batches[Frond];
                for(int j=0;j<=8;j++) {
                    float t=j/8.f;
                    auto q=point(t);
                    float radius=.015f+(.49f+.145f*cosf(3.8f*a))*powf(std::max(0.f,sinf(3.141593f*t)),.61f);
                    auto axis=(point(t+.001f)-q).unit();
                    auto normal=axis.cross(side).unit();
                    if(normal.y<0) normal=normal*(-1);
                    unsigned k=b.vertices.size();
                    for(int i=-1;i<=1;i++) {
                        auto pos=q+side*(i*radius)-Vec3{0,(.69f+.43f*i*sinf(5*t+a))*radius*abs(i),0};
                        auto n=(normal+side*(i*.52f)).unit();
                        b.vertices.push_back({origin+pos,n,(i+1)*.5f,t});
                    }
                    if(j) {
                        b.quad(k-3,k-2,k,k+1);
                        b.quad(k-2,k-1,k+1,k+2);
                    }
                }
            }
        }
        void sign(Vec3 c,Vec3 normal,Surface color,int style) {
            // Neon tubing follows strokes on a 3 x 5 grid.
            static const char* words[]={"HOTEL","CAFE","CLUB","LOFT","BAR","MOTEL"};
            auto strokes=[](char ch) {
                switch(ch) {
                    case 'H':return "0C 2E 68";
                    case 'O':return "02EC0";
                    case 'T':return "02 1D";
                    case 'E':return "20CE 68";
                    case 'L':return "0CE";
                    case 'C':return "20CE";
                    case 'A':return "C02E 68";
                    case 'F':return "20C 68";
                    case 'U':return "0CE2";
                    case 'B':return "0C 01576 67BDC";
                    case 'M':return "C072E";
                    case 'R':return "C01576 7E";
                    default:return "C072E";
                }
            };
            std::string word=words[style%6];
            Vec3 right{normal.z,0,-normal.x};
            box(Steel,c,{.15f+fabsf(right.x)*5.26f,1.19f,.15f+fabsf(right.z)*5.26f});
            for(int i=0;i<int(word.size());i++) {
                Vec3 last{};
                bool pen=false;
                for(char ch:std::string(strokes(word[i]))) {
                    if(ch==' ') { pen=false;continue; }
                    int v=ch<='9'?ch-'0':ch-'A'+10;
                    Vec3 pt=c+normal*.105f+right*((i-(word.size()-1)*.5f)*.85f+(v%3-1)*.24f)
                        +Vec3{0,.192f*(2-v/3),0};
                    if(pen) tube(color,last,pt,.035f,.035f,5);
                    pen=true; last=pt;
                }
            }
        }
        void wheel(Vec3 hub,float s) {
            int index=(hub.z<0?0:2)+(s>0);
            auto exchange=[&] {
                int slot=Wheels+index*4;
                for(auto m:{Tyre,Chrome,Steel,Hydrant}) std::swap(batches[m],batches[slot++]);
            };
            exchange();
            Vec3 out{s,0,0};
            tube(Tyre,hub-out*.208f,hub,.327f,.327f,24);
            Vec3 inside=hub-out*.208f;
            for(int k=0;k<16;k++) {
                auto ray=[](int i) { return Vec3{0,.327f*sinf(i*.39269908f),.327f*cosf(i*.39269908f)}; };
                auto& b=batches[Tyre];
                unsigned start=b.vertices.size();
                for(auto v:{Vec3{},ray(k),ray(k+1)}) b.vertices.push_back({origin+inside+v,out*(-1)});
                b.indices.insert(b.indices.end(),{start,start+1,start+2});
            }
            // Separate sidewall, machined lip, recessed rotor and hub.
            auto ring=[&](Surface m,float inner,float outer,float offset) {
                Batch& b=batches[m];
                unsigned start=b.vertices.size();
                for(int k=0;k<=24;k++) {
                    float t=k*6.283185f/24;
                    Vec3 d{0,sinf(t),cosf(t)};
                    for(float radius:{inner,outer})
                        b.vertices.push_back({origin+hub+out*offset+d*radius,out});
                    unsigned i=start+2*k;
                    if(k) b.quad(i-2,i-1,i,i+1);
                }
            };
            ring(Tyre,.207f,.328f,.001f);
            ring(Chrome,.192f,.212f,.011f);
            ring(Tyre,0,.194f,-.039f);
            ring(Steel,.039f,.145f,-.03f);
            ring(Chrome,0,.049f,.017f);
            tube(Chrome,hub-out*.041f,hub+out*.011f,.19f,.197f,24);
            auto rotary=Chrome;
            int pairs=coarse?5:7;
            for(int k=0;k<pairs;k++) {
                float t=k*6.283185f/pairs;
                Vec3 r{0,sinf(t),cosf(t)},a=out.cross(r);
                Vec3 root=hub+out*.014f+r*.036f;
                for(float side:{-1.f,1.f}) {
                    Vec3 v=r*.159f+a*(.032f*side)-out*.011f;
                    Vec3 start=root+a*(side*.005f-.009f);
                    face(rotary,start,v,a*.018f);
                    face(rotary,start,v,out*(-.024f));
                    face(rotary,start+a*.018f,out*(-.024f),v);
                }
                if(!coarse) tube(rotary,root,root+out*.007f,.009f,.006f,6);
            }
            if(!coarse) {
                patch(Tyre,40,7,out,[&](float u,float v) {
                    float t=u*6.283185f;
                    float rad=.212f+.115f*v;
                    return hub+Vec3{0,sinf(t)*rad,cosf(t)*rad}
                        +out*(.004f+.018f*sinf(v*3.141593f));
                });
                box(Hydrant,hub+Vec3{0,.023f,.115f}-out*.019f,{.025f,.125f,.053f});
            }
            exchange();
        }
        void park(Vec3 p,bool reverse,Surface paint,int style) {
            parked.push_back({origin+p,reverse,paint,style});
            float h=style==2?.846f:style==1?.65f:.737f;
            blocks.push_back({origin+p+Vec3{0,h,0},{.966f,h,2.27f}});
        }
        // A parametric patch has one analytic position function, shared
        // samples and smooth normals. Discontinuities use separate patches.
        template<class F>
        void patch(Surface m,int cols,int rows,Vec3 outward,F sample) {
            if(coarse) {
                cols=std::min(cols,std::max(4,cols/3));
                rows=std::max(1,rows/3);
            }
            auto& b=batches[m];
            for(int j=0;j<=rows;j++) for(int i=0;i<=cols;i++) {
                float u=float(i)/cols,v=float(j)/rows;
                Vec3 p=sample(u,v);
                Vec3 du=sample(std::min(1.f,u+.002f),v)-sample(std::max(0.f,u-.002f),v);
                Vec3 dv=sample(u,std::min(1.f,v+.002f))-sample(u,std::max(0.f,v-.002f));
                Vec3 n=du.cross(dv);
                float norm=n.dot(n);
                if(norm<1.e-23f) n=outward;
                else n=n*((n.dot(outward)<0?-1.f:1.f)/sqrtf(norm));
                unsigned k=b.vertices.size();
                b.vertices.push_back({p,n,u,v});
                if(i && j) b.quad(k-cols-2,k-cols-1,k-1,k);
            }
        }
        // Local -Z is forward. 0 fastback, 1 open roadster, 2 estate.
        void coachwork(int style) {
            bool open=style==1,estate=style==2;
            float belt=estate?1.027f:open?.809f:.886f;
            float roof=estate?1.695f:open?1.248f:1.442f;
            float tail=estate?1.962f:open?.69f:1.64f;
            float back=estate?1.44f:open?-.285f:.737f;
            constexpr float half=2.27f;
            auto sq=[](float x){return x*x;};
            auto flank=[&](float z) {
                return .928f+.038f*expf(-sq((fabsf(z)-1.41f)*2.65f))-.028f*expf(-sq(z));
            };
            auto level=[&](float z) {
                return belt+.045f*expf(-sq((fabsf(z)-1.41f)*2.1f))-.156f*sq(std::min(0.f,z)/half);
            };
            auto outline=[&](float z,float h) {
                return flank(z)-.072f*sq(1-h)-.037f*powf(h,7.f)+.012f*sinf(h*8.15f);
            };
            auto ledge=[&](float z) {
                float d=fabsf(fabsf(z)-1.41f);
                return std::max(.19f,.327f+sqrtf(std::max(0.f,.381f*.381f-d*d))-std::max(0.f,d-.381f)*3.2f);
            };
            auto tip=[](float x){return half-.098f*x*x-.19f*powf(fabsf(x),8.f);};
            // Lower chassis, inset wheel wells and moulded rocker panels.
            box(Tyre,{0,.239f,0},{1.45f,.142f,4.22f});
            for(float s:{-1.f,1.f}) {
                auto edge=[&](float z,float t) {
                    float y=std::lerp(ledge(z),level(z),t);
                    float h=(y-.19f)/(level(z)-.19f);
                    return Vec3{s*outline(z,h),y,z};
                };
                patch(Paint,128,12,{s,0,0},[&](float u,float v){return edge((u*2-1)*tip(1),v);});
                patch(Tyre,128,1,{s,-.5f,0},[&](float u,float v) {
                    return edge((u*2-1)*tip(1),0)-Vec3{s*v*.186f,0,0};
                });
                for(float a:{-1.f,1.f}) {
                    wheel({s*.962f,.327f,1.41f*a},s);
                    if(coarse) continue;
                    for(int i=0;i<20;i++) {
                        auto lip=[&](int k) {
                            float t=k*.15707963f;
                            float z=1.41f*a+.381f*cosf(t);
                            return edge(z,0)+Vec3{s*.004f,.381f*sinf(t)+.327f-ledge(z),0};
                        };
                        tube(estate?Tyre:Paint,lip(i),lip(i+1),.018f,.018f,6);
                    }
                }
                tube(Steel,{.868f*s,.196f,-.986f},{.868f*s,.196f,.986f},.046f,.046f);
                for(float seam:{-.931f,open?.61f:.12f,.924f}) {
                    if(open && seam>.8f) continue;
                    for(int j=0;j<7;j++) {
                        auto line=[&](float t){return edge(seam-.048f*(1-t),t)+Vec3{.003f*s,0,0};};
                        tube(Tyre,line(j/7.f),line((j+1)/7.f),.004f,.004f,4);
                    }
                    if(seam>0) tube(Chrome,edge(seam-.23f,.82f),edge(seam-.053f,.82f),.018f,.018f);
                }
                tube(Steel,{s*.8f,belt,-.78f},{s*1.024f,belt+.109f,-.722f},.03f,.031f);
                patch(Paint,16,8,{s,1,0},[&](float u,float v) {
                    float a=6.283185f*u,t=3.141593f*v;
                    return Vec3{s*(1.015f+.127f*cosf(t)),belt+.126f+.061f*sinf(t)*cosf(a),-.729f+.083f*sinf(t)*sinf(a)};
                });
            }
            // Bonnet / rear deck. Sweep the bumper back into each fender.
            for(float a:{-1.f,1.f}) {
                auto end=[&](float x,float t) {
                    float z=a*tip(x);
                    return Vec3{x*outline(z,t),std::lerp(.19f,level(z),t),z};
                };
                patch(Paint,36,12,{0,0,a},[&](float u,float v){return end(2*u-1,v);});
                patch(Paint,36,12,{0,1,0},[&](float u,float v) {
                    float x=2*u-1;
                    float z=std::lerp(a<0?-1.16f:tail,a*tip(x),v);
                    float relief=.045f*(1-x*x)+.021f*expf(-sq((fabsf(x)-.71f)*15.f));
                    return Vec3{x*outline(z,1),level(z)+relief*(1-v),z};
                });
                auto band=[&](Surface m,float x0,float x1,float h0,float h1,float depth) {
                    patch(m,20,2,{0,0,a},[&](float u,float v) {
                        float x=std::lerp(x0,x1,u);
                        return end(x,std::lerp(h0,h1,v))+Vec3{0,0,a*depth};
                    });
                };
                band(Tyre,-1,1,.005f,.145f,.009f);
                band(Chrome,-.978f,.978f,.127f,.148f,.016f);
                if(a<0) {
                    band(Tyre,-.535f,.535f,.163f,.605f,.01f);
                    for(int j=0;j<5;j++) band(Steel,-.51f,.51f,.18f+.087f*j,.205f+.087f*j,.019f);
                    for(float s:{-1.f,1.f}) {
                        band(Tyre,s*.58f,s*.93f,.194f,.487f,.021f);
                        band(Window,s*.481f,s*.985f,.65f,.929f,.016f);
                        band(WhiteLED,s*.521f,s*.956f,.824f,.877f,.023f);
                        band(WhiteLED,s*.601f,s*.752f,.717f,.781f,.023f);
                        band(Gold,s*.93f,s*.972f,.703f,.807f,.027f);
                    }
                } else {
                    if(!open && !estate) {
                        band(Window,-.98f,.98f,.665f,.904f,.012f);
                        band(Red,-.948f,.948f,.78f,.808f,.021f);
                    }
                    // Separate trunk shut line, lip and inset badge.
                    band(Tyre,-.59f,.59f,.61f,.622f,.009f);
                    band(Chrome,-.32f,.32f,.623f,.642f,.014f);
                    if(!coarse) {
                        band(Tyre,-.78f,.78f,.964f,.983f,.013f);
                        band(Paint,-.82f,.82f,.981f,1.016f,.021f);
                        for(int j=0;j<20;j++) {
                            auto mark=[&](int k) {
                                float t=k*.31415926f;
                                return end(.068f*cosf(t),.787f+.061f*sinf(t))+Vec3{0,0,.033f};
                            };
                            tube(Chrome,mark(j),mark(j+1),.006f,.006f,5);
                        }
                    }
                    for(float s:{-1.f,1.f}) {
                        if(open) {
                            // Two inset circular lamps follow the curvature
                            // of the deck panel rather than a flat decal.
                            for(float x:{.537f,.784f}) {
                                auto lens=[&](Surface m,float in,float outer,float offset) {
                                    patch(m,28,2,{0,0,1},[&](float u,float v) {
                                        float t=u*6.283185f,r=std::lerp(in,outer,v);
                                        return end(s*(x+r*cosf(t)),.768f+1.46f*r*sinf(t))+Vec3{0,0,offset};
                                    });
                                };
                                lens(Tyre,0,.121f,.011f);
                                lens(Chrome,.107f,.117f,.018f);
                                lens(Red,.069f,.088f,.024f);
                                lens(Window,0,.067f,.018f);
                                lens(Chrome,0,.024f,.021f);
                            }
                            if(!coarse) {
                                band(Steel,s*.51f,s*.82f,.235f,.437f,.011f);
                                for(int j=0;j<4;j++) band(Tyre,s*.52f,s*.81f,.25f+j*.047f,.277f+j*.047f,.016f);
                            }
                        } else if(estate) {
                            band(Window,s*.62f,s*.962f,.487f,.961f,.014f);
                            band(Red,s*.81f,s*.934f,.533f,.918f,.023f);
                            band(Red,s*.642f,s*.83f,.783f,.904f,.023f);
                            band(Chrome,s*.648f,s*.872f,.664f,.738f,.026f);
                        } else {
                            band(Red,s*.524f,s*.945f,.718f,.754f,.023f);
                            band(Red,s*.647f,s*.945f,.832f,.865f,.023f);
                        }
                        tube(Chrome,{s*.569f,.236f,2.173f},{s*.569f,.236f,2.322f},.055f,.054f,14);
                        patch(Tyre,14,1,{0,0,1},[&](float u,float v) {
                            return Vec3{s*.569f+v*.046f*cosf(6.283185f*u),.236f+v*.046f*sinf(6.283185f*u),2.323f};
                        });
                    }
                    band(Steel,-.292f,.292f,.262f,.62f,.018f);
                    band(Pearl,-.234f,.234f,.322f,.559f,.026f);
                    if(!coarse) {
                        // Stamped digits on the flat part of the rear plate.
                        constexpr int numbers[]={674290,836471,295037};
                        constexpr int segments[]={63,6,91,79,102,109,125,7,127,111};
                        float y=std::lerp(.19f,level(half),.435f);
                        int number=numbers[style];
                        for(int j=0;j<6;++j,number/=10) {
                            float x=.141f-.056f*j;
                            auto bar=[&](int bit,float dx,float dy,float w,float h) {
                                if(segments[number%10] & (1<<bit))
                                    face(Tyre,{x+dx-w*.5f,y+dy-h*.5f,half+.028f},{w,0,0},{0,h,0});
                            };
                            bar(0,0,.044f,.039f,.009f);
                            bar(3,0,-.044f,.039f,.009f);
                            bar(6,0,0,.039f,.009f);
                            for(int k=0;k<2;k++) {
                                bar(1+k,.016f,.022f-.044f*k,.009f,.044f);
                                bar(5-k,-.016f,.022f-.044f*k,.009f,.044f);
                            }
                        }
                    }
                }
            }
            // Continuous glazing. The same rail curves locate the pillars.
            // The footwell stays clear of the seat and dashboard.
            box(Tyre,{0,belt-.147f,-.946f},{1.56f,.214f,.41f});
            for(float x:{-.384f,.384f}) {
                box(Tyre,{x,.372f,-.112f},{.512f,.142f,.51f});
                if(!open) {
                    box(Tyre,{x,.755f,.205f},{.486f,.644f,.143f});
                    for(float u:{-.081f,.081f})
                        tube(Steel,{x+u,1.06f,.205f},{x+u,1.18f,.223f},.011f,.011f);
                    tube(Tyre,{x-.126f,1.19f,.223f},{x+.126f,1.19f,.223f},.102f,.102f,12);
                }
                if(!coarse) for(float u:{-.217f,.217f})
                    tube(Tyre,{x+u,.463f,.087f},{x+u,1.029f,.166f},.061f,.042f);
            }
            if(!open) {
                box(Tyre,{0,.438f,.771f},{1.46f,.19f,.51f});
                box(Tyre,{0,.732f,1.023f},{1.46f,.61f,.142f});
            }
            if(!coarse) {
                Vec3 hub{-.384f,.867f,-.555f};
                tube(Tyre,{-.384f,.68f,-.85f},hub,.041f,.063f);
                auto rim=[&](int i) {
                    float a=i*.26179939f;
                    return hub+Vec3{.179f*cosf(a),.164f*sinf(a),-.069f*sinf(a)};
                };
                for(int i=0;i<24;i++) tube(Tyre,rim(i),rim(i+1),.018f,.018f);
                for(int i:{0,12,18}) tube(Steel,hub,rim(i),.028f,.014f);
            }
            auto rail=[&](float t,float h) {
                float z=std::lerp(std::lerp(-1.16f,-.35f,h),std::lerp(tail,back,h),t);
                float y=std::lerp(level(z),roof-.071f+.022f*sinf(t*3.141593f),h);
                return Vec3{std::lerp(outline(z,1),.665f,h)+.037f*sinf(h*3.141593f),y,z};
            };
            auto screen=[&](float x,float h,float t) {
                auto p=rail(t,h);
                p.x*=x;
                p.y+=std::lerp(.045f,.071f,h)*(1-x*x);
                p.z+=(t>.5f?1.f:-1.f)*.078f*(1-x*x)*sinf(h*3.141593f);
                return p;
            };
            patch(Glazing,24,7,{0,1,-1},[&](float u,float v){return screen(u*2-1,v,0);});
            if(!coarse) {
                for(float s:{-1.f,1.f}) {
                    auto wiper=[&](float t) {
                        return screen(.48f*s-.35f+.72f*t,.086f+.068f*t,0)+Vec3{0,.008f,-.009f};
                    };
                    tube(Steel,wiper(.52f),screen(.48f*s-.23f,.016f,0),.009f,.015f,6);
                    for(int i=0;i<5;i++) tube(Tyre,wiper(i*.2f),wiper((i+1)*.2f),.011f,.011f,5);
                }
                Vec3 mirror=screen(0,.841f,0);
                box(Tyre,mirror+Vec3{0,.029f,-.008f},{.033f,.11f,.026f});
                box(Steel,mirror+Vec3{0,0,-.021f},{.24f,.069f,.031f});
            }
            if(!open) {
                patch(Glazing,24,7,{0,1,1},[&](float u,float v){return screen(u*2-1,v,1);});
                patch(Paint,24,14,{0,1,0},[&](float u,float v){return screen(u*2-1,1,v);});
            } else {
                box(Tyre,{0,belt-.088f,.545f},{1.55f,.164f,.29f});
                for(float s:{-1.f,1.f}) {
                    patch(Paint,18,18,{0,1,0},[&](float u,float v) {
                        float z=.694f+1.13f*v;
                        float x=s*(.413f+(u-.5f)*.69f);
                        float h=.026f+.094f*(1-v)*(1-v)*sinf(3.141593f*u);
                        return Vec3{x,level(z)+h+.028f*(1-v),z};
                    });
                    if(!coarse) {
                        for(int j=0;j<6;j++) {
                            float z=.841f+.047f*j;
                            float y=level(z)+.055f+.094f*sq(1-(z-.694f)/1.13f);
                            tube(Steel,{.328f*s,y,z},{.498f*s,y,z},.011f,.011f,5);
                        }
                    }
                }
                for(int i=0;i<16;++i)
                    tube(Steel,screen(i/8.f-1,1,0),screen((i+1)/8.f-1,1,0),.033f,.033f);
                for(float s:{-1.f,1.f}) {
                    box(Tyre,{.407f*s,belt+.092f,.29f},{.486f,.423f,.164f});
                    tube(Steel,{.407f*s,belt+.205f,.31f},{.407f*s,belt+.423f,.35f},.066f,.084f);
                    tube(Tyre,{.289f*s,belt+.389f,.36f},{.536f*s,belt+.389f,.36f},.091f,.091f,12);
                    for(int i=0;i<12;i++) {
                        auto hoop=[&](int k) {
                            float t=k*3.141593f/12.f;
                            return Vec3{.409f*s+.234f*cosf(t),belt+.264f*sinf(t),.564f};
                        };
                        tube(Chrome,hoop(i),hoop(i+1),.036f,.036f);
                    }
                }
            }
            for(float s:{-1.f,1.f}) {
                auto side=[&](float t,float h){auto p=rail(t,h);p.x*=s;return p;};
                if(!open) patch(Glazing,22,9,{s,.3f,0},side);
                for(int i=0;i<16;++i) {
                    float a=i/16.f,b=(i+1)/16.f;
                    tube(Chrome,side(a,0),side(b,0),.017f,.017f,5);
                    if(!open) tube(Paint,side(a,1),side(b,1),.043f,.043f);
                }
                for(float t:{0.f,.44f,1.f}) {
                    if(open && t>0) break;
                    float r=t==0?.039f:t==1?.069f:.048f;
                    for(int i=0;i<7;i++)
                        tube(t==.44f?Steel:Paint,side(t,i/7.f),side(t,(i+1)/7.f),r,r);
                }
                if(estate) tube(Steel,{.59f*s,roof+.017f,-.23f},{.59f*s,roof+.017f,1.39f},.023f,.028f);
            }
        }
        // A forked street tree. Independent seed so adding a tree never
        // changes nearby architecture, parking or the pedestrian routes.
        void streetTree(Vec3 p,float sign,unsigned seed) {
            std::mt19937 gen(seed);
            auto rnd=[&](){return float(gen()>>8)/16777216.f;};
            auto radial=[](float a){return Vec3{cosf(a),0,sinf(a)};};
            Vec3 up{0,1,0},road{sign,0,0};
            p.y=.143f;
            float size=.86f+.28f*rnd();
            box(Bark,p,{.88f,.012f,1.36f});
            for(float b:{-1.f,1.f}) {
                box(Steel,p+road*(b*.442f),{.043f,.028f,1.42f});
                box(Steel,p+Vec3{0,0,b*.689f},{.884f,.028f,.041f});
                for(int k=-5;k<=5;k++) {
                    float gap=abs(k)<2?.214f:.017f;
                    box(Steel,p+road*(b*(.21f+gap*.5f))+Vec3{0,.008f,.117f*k},
                        {.42f-gap,.016f,.081f});
                }
            }
            blocks.push_back({origin+p+up*1.17f,{.198f,1.17f,.188f}});
            Vec3 base=p+up*.35f,fork=p+up*(2.08f+.23f*rnd())+road*.124f;
            tube(Trunk,p,base,.238f,.162f,13);
            tube(Trunk,base,fork,.162f,.121f,13);
            auto& foliage=batches[Crown];
            auto spray=[&](Vec3 start,Vec3 axis,float angle,float light) {
                for(int k=0;k<11;k++) {
                    float a=angle+k*2.39996f;
                    float t=(k+.5f)/11.f;
                    Vec3 root=start+axis*t;
                    Vec3 dir=(radial(a)+up*(1.12f*t-.96f+.63f*rnd())+axis*1.4f).unit();
                    Vec3 across=up.cross(dir).unit();
                    Vec3 n=dir.cross(across).unit();
                    float length=size*(.145f+.117f*rnd());
                    Vec3 tip=root+dir*length-up*(length*.23f);
                    Vec3 mid=root+dir*(length*.46f);
                    Vec3 side=across*(length*(.23f+.093f*rnd()));
                    int age=std::min(3,int(light+.63f*t+1.54f*rnd()));
                    unsigned id=foliage.vertices.size();
                    auto point=[&](Vec3 pos,Vec3 normal,float u,float v) {
                        foliage.vertices.push_back({origin+pos,normal,(age+u)*.25f,v});
                    };
                    point(root,n,.5f,0);
                    point(mid-side+n*(length*.055f),(n+across*.42f).unit(),.03f,.46f);
                    point(mid,n,.5f,.46f);
                    point(mid+side+n*(length*.055f),(n-across*.42f).unit(),.97f,.46f);
                    point(tip,(n+dir*.46f).unit(),.5f,1);
                    foliage.quad(id,id+1,id+2,id+4);
                    foliage.quad(id,id+2,id+3,id+4);
                }
            };
            for(int i=0;i<6;i++) {
                float a=i*2.39996f+.4f*rnd();
                Vec3 limb=radial(a);
                Vec3 elbow=fork+limb*(.36f+.32f*rnd())+up*(.68f+.28f*i)+road*.18f;
                tube(Trunk,fork-up*.078f,elbow,.084f,.056f);
                for(int j=0;j<4;j++) {
                    Vec3 out=radial(a+1.54f*(rnd()-.5f));
                    Vec3 end=elbow+out*(size*(.52f+.83f*rnd()))+up*(.21f+.81f*rnd())+road*.24f;
                    tube(Trunk,elbow,end,.047f,.018f,6);
                    for(int k=0;k<6;k++) {
                        Vec3 fan=radial(a+k*2.39996f);
                        Vec3 twig=end+fan*(.32f+.36f*rnd())+up*(.85f*rnd()-.22f);
                        tube(Trunk,end,twig,.019f,.007f,5);
                        for(int l=0;l<4;l++) {
                            Vec3 axis=(radial(a+l*1.57f+rnd())+up*(rnd()-.25f)+fan*.38f).unit()*.39f;
                            tube(Bark,twig,twig+axis,.006f,.002f,3);
                            spray(twig,axis,a+k+l,.11f*i+.43f*rnd());
                        }
                    }
                }
            }
        }
        void streetCorner(Vec3 corner,float i,float j) {
            Vec3 up{0,1,0},along{i,0,0},side{0,0,j};
            Vec3 hydrant=corner-along*.66f-side*3.1f+up*.136f;
            fixtures.push_back({origin+hydrant,1,2});
            // Cast curb stones, storm drain, expansion joints and tree pit.
            for(int k=0;k<2;k++) {
                auto a=k?side:along,b=k?along:side;
                Vec3 rim=corner-b*9.f-a*.092f;
                box(Trim,rim+up*.075f,k?Vec3{18,.15f,.184f}:Vec3{.184f,.15f,18});
                for(int n=1;n<14;n++) {
                    auto joint=corner-b*(n*1.2857f)-a*.091f;
                    box(Steel,joint+up*.076f,k?Vec3{.013f,.152f,.186f}:Vec3{.186f,.152f,.013f});
                }
                auto drain=corner-b*2.52f+a*.236f;
                box(Tyre,drain,k?Vec3{.83f,.013f,.437f}:Vec3{.437f,.013f,.83f});
                for(int n=-6;n<=6;n++)
                    box(Steel,drain+b*(n*.063f)+up*.009f,k?Vec3{.028f,.011f,.432f}:Vec3{.432f,.011f,.028f});
            }
            Vec3 soil=corner-along*.96f-side*9.77f;
            box(Bark,soil+up*.137f,{1.14f,.013f,1.42f});
            for(float t:{-1.f,1.f})
                box(Steel,soil+up*.145f+along*(t*.582f),{.042f,.033f,1.51f});
        }
        void frontage(Vec3 wall,Vec3 out,int variant) {
            Vec3 along{out.z,0,-out.x},up{0,1,0};
            auto slab=[&](Surface m,Vec3 c,float w,float h,float depth,bool solid=false) {
                box(m,c,out.x?Vec3{depth,h,w}:Vec3{w,h,depth},0,solid);
            };
            if(variant%3!=0) for(float side:{-1.f,1.f}) {
                Vec3 end=wall+along*(side*3.94f)+up*3.04f;
                Vec3 slope=out*1.52f-up*.54f;
                for(int k=-5;k<=5;k++) {
                    Vec3 a=end+along*(.448f*(k-.5f));
                    Surface cloth=variant%2?Canvas:Steel;
                    if(variant%4==1 && k%2) cloth=Trim;
                    face(cloth,a,slope,along*.448f);
                    face(cloth,a+slope,up*(-.18f),along*.448f);
                }
                for(float s:{-1.f,1.f}) {
                    Vec3 a=end+along*(s*2.39f);
                    tube(Steel,a-up*.95f,a+slope,.023f,.023f,5);
                }
            }
            Vec3 base=wall+out*3.03f+along*((variant%2?1.f:-1.f)*3.19f);
            if(variant%3==1) {
                for(float side:{-1.f,1.f})
                    slab(Steel,base+along*(side*.79f)+up*.34f,.09f,.43f,.48f);
                for(int k=0;k<4;k++) {
                    slab(Bark,base+up*.59f+out*(.14f*k-.21f),2.14f,.062f,.119f);
                    slab(Bark,base+up*(.71f+.113f*k)+out*(.26f+.018f*k),2.14f,.094f,.052f);
                }
                for(float s:{-1.f,1.f})
                    slab(Steel,base+up*.82f+along*(s*.79f)+out*.34f,.05f,.56f,.06f);
                slab(Steel,base+up*.54f,2.1f,.08f,.52f,true);
            } else {
                slab(Trim,base+up*.41f,2.12f,.55f,.65f,true);
                slab(Steel,base+up*.69f,2.16f,.055f,.68f);
                slab(Bark,base+up*.72f,2.03f,.03f,.56f);
                for(int k=0;k<80;k++) {
                    float a=2.4f*k+variant;
                    Vec3 stem=base+up*.73f+along*(.023f*k-.92f);
                    Vec3 tip=along*(.32f*cosf(a))+out*(.39f*sinf(a))+up*(.36f+.25f*cosf(4*a));
                    Vec3 width=up.cross(tip).unit()*.086f;
                    face(Leaf,stem,tip*.53f+width,tip*.47f-width);
                }
            }
        }
        // South-facing letters on a double-sided blade, read down the street.
        void blade(Vec3 base,float height,Surface neon,const std::string& name) {
            Vec3 up{0,1,0};
            box(Marble,base+up*(height*.5f),{1.36f,height,.56f});
            for(float side:{-1.f,1.f}) {
                box(Steel,base+up*(height*.5f)+Vec3{0,0,.29f*side},{1.19f,height-.16f,.059f});
                box(neon,base+up*(height*.5f)+Vec3{.63f*side,0,0},{.042f,height-.23f,.59f});
                float step=std::min(1.59f,(height-.25f)/name.size());
                for(int index=0;index<int(name.size());index++) {
                    const char* path="";
                    switch(name[index]) {
                        case 'A':path="U5139Y FJ";break;
                        case 'B':path="U038CGF HDINYU";break;
                        case 'C':path="415PVY";break;
                        case 'E':path="40UY FI";break;
                        case 'I':path="04 2W UY";break;
                        case 'L':path="0UY";break;
                        case 'M':path="U0H4Y";break;
                        case 'N':path="U0Y4";break;
                        case 'O':path="139TXVP51";break;
                        case 'R':path="U039DIF GY";break;
                        case 'S':path="415AGITXU";break;
                        case 'T':path="04 2W";break;
                        case 'V':path="0KWO4";break;
                    }
                    Vec3 last{};
                    bool pen=false;
                    for(char ch:std::string(path)) {
                        if(ch==' ') {pen=false;continue;}
                        int k=ch<='9'?ch-'0':ch-'A'+10;
                        Vec3 pt=base+Vec3{(k%5-2)*side*.165f,
                            height*.5f+step*((name.size()-1)*.5f-index+(3-k/5)*.107f),side*.37f};
                        if(pen) tube(neon,last,pt,.039f,.039f,6);
                        pen=true;
                        last=pt;
                    }
                }
            }
        }
        void cafe(Vec3 center,Vec3 out,Surface canopy) {
            Vec3 up{0,1,0},side{out.z,0,-out.x};
            tube(Steel,center,center+up*2.83f,.034f,.028f);
            tube(Marble,center+up*.86f,center+up*.915f,.48f,.48f,24);
            tube(Steel,center+up*.14f,center+up*.185f,.31f,.31f,16);
            blocks.push_back({origin+center+up*.52f,{.52f,.42f,1.08f}});
            for(int i=0;i<12;++i) {
                auto rim=[](int k){return Vec3{1.21f*cosf(.523599f*k),2.32f,1.21f*sinf(.523599f*k)};};
                auto a=rim(i),b=rim(i+1);
                auto m=(a+b)*.5f+up*.078f;
                auto top=up*2.79f;
                auto& cloth=batches[canopy];
                unsigned start=cloth.vertices.size();
                for(auto pt:{a,m,b,top}) cloth.vertices.push_back({origin+center+pt,up});
                cloth.indices.insert(cloth.indices.end(),{start,start+3,start+1,start+1,start+3,start+2});
                face(canopy,center+a,up*(-.14f),b-a);
                tube(Chrome,center+a,center+top,.012f,.012f,4);
            }
            for(float s:{-1.f,1.f}) {
                Vec3 p=center+side*(s*.78f);
                box(Bark,p+up*.59f,{.47f,.048f,.44f});
                for(float a:{-1.f,1.f}) for(float b:{-1.f,1.f}) {
                    auto foot=p+out*(a*.194f)+side*(b*.18f);
                    tube(Steel,foot+up*.14f,foot+up*(b==s?1.06f:.58f),.021f,.017f,5);
                }
                for(int k=0;k<3;k++) box(Bark,p+side*(s*.18f)+up*(.83f+k*.094f),{.46f,.069f,.034f});
            }
            tube(Amber,center+out*.24f+up*.916f,center+out*.24f+up*1.065f,.052f,.036f);
        }
        // A continuous veranda wraps two street faces. The arc shares both
        // endpoints with the straight slabs, rail and concealed strip below.
        void veranda(Vec3 center,Vec3 out,Vec3 side,float y,bool balcony,bool lit) {
            Vec3 up{0,1,0},pivot=center+(out+side)*5.97f+up*y;
            constexpr float radius=2.44f;
            for(int i=0;i<2;++i) {
                Vec3 normal=i?side:out,along=i?out:side;
                auto slab=[&](Surface m,Vec3 pos,float w,float h,float d) {
                    box(m,pos,normal.x?Vec3{d,h,w}:Vec3{w,h,d});
                };
                Vec3 line=pivot+normal*radius-along*6.37f;
                slab(Trim,line-up*.13f-normal*(radius*.5f),12.74f,.26f,radius);
                slab(Steel,line-up*.202f,12.74f,.028f,.03f);
                if(lit) slab(Amber,line-up*.24f,12.74f,.026f,.036f);
                if(!balcony) continue;
                Vec3 edge=line-normal*.12f;
                for(float h:{.11f,.86f,1.035f})
                    slab(Steel,edge+up*h,12.74f,.046f,.059f);
                for(int j=-4;j<=4;j++) {
                    Vec3 anchor=edge+along*(1.412f*j);
                    slab(Steel,anchor+up*.52f,.054f,1.04f,.068f);
                    for(int n=-3;n<=3;n++) if(n)
                        slab(Steel,anchor+up*.49f+along*(n*.199f),.021f,.79f,.024f);
                }
            }
            auto radial=[&](int i) {
                float t=1.570796327f*i/20;
                return out*cosf(t)+side*sinf(t);
            };
            for(int i=0;i<20;i++) {
                auto a=radial(i),b=radial(i+1);
                auto band=[&](Surface surface,float r,float lo,float hi) {
                    auto& mesh=batches[surface];
                    unsigned k=mesh.vertices.size();
                    for(float h:{lo,hi}) for(auto n:{a,b})
                        mesh.vertices.push_back({origin+pivot+n*r+up*h,n});
                    mesh.quad(k,k+1,k+2,k+3);
                };
                band(Trim,radius,-.26f,0);
                band(Steel,radius+.015f,-.216f,-.188f);
                if(lit) band(Amber,radius+.018f,-.253f,-.227f);
                for(float sign:{-1.f,1.f}) {
                    auto& mesh=batches[Trim];
                    auto k=unsigned(mesh.vertices.size());
                    for(auto p:{Vec3{},a*radius,b*radius})
                        mesh.vertices.push_back({origin+pivot+up*(sign<0?-.26f:0)+p,up*sign});
                    mesh.indices.insert(mesh.indices.end(),{k,k+1,k+2});
                }
                if(!balcony) continue;
                auto x=pivot+a*(radius-.12f),z=pivot+b*(radius-.12f);
                for(float h:{.11f,.86f,1.035f})
                    tube(Steel,x+up*h,z+up*h,.026f,.026f,5);
                tube(Steel,x+up*.097f,x+up*(i%5==0?1.035f:.87f),.014f,.014f,4);
            }
        }
        void planter(Vec3 base,Vec3 out,float seed) {
            Vec3 up{0,1,0},along{out.z,0,-out.x};
            box(Bark,base+up*.205f,out.x?Vec3{.41f,.41f,1.83f}:Vec3{1.83f,.41f,.41f});
            box(Steel,base+up*.39f,out.x?Vec3{.433f,.065f,1.89f}:Vec3{1.89f,.065f,.433f});
            for(int j=0;j<56;j++) {
                float a=j*2.39996f+seed;
                auto root=base+up*.42f+along*(.78f*sinf(j*3.7f));
                auto dir=along*cosf(a)+out*sinf(a);
                float rise=.23f+.16f*sinf(9*a);
                auto mid=root+up*rise+dir*.24f;
                auto tip=mid+dir*.31f-up*(.34f+.32f*cosf(5*a));
                auto width=dir.cross(up)*.077f;
                auto& mesh=batches[Leaf];
                auto k=unsigned(mesh.vertices.size());
                for(auto p:{root,mid-width,mid+width,tip})
                    mesh.vertices.push_back({origin+p,(up+dir*.82f).unit()});
                mesh.quad(k,k+1,k+2,k+3);
            }
        }
        void residences(Vec3 center,Vec3 out,Vec3 side,int floors) {
            Vec3 up{0,1,0};
            float h=floors*3.23f;
            box(Stucco,center+up*(h*.5f),{13.87f,h,13.87f},floors,true);
            for(int floor=1;floor<=floors;floor++) {
                float y=3.23f*floor;
                veranda(center,out,side,y,true,floor==1 || floor==floors);
                for(int i=0;i<2;i++) {
                    auto n=i?side:out,t=i?out:side;
                    Vec3 wall=center+n*6.935f+up*y;
                    if(floor<floors) {
                        float offset=(floor%2?1.f:-1.f)*2.774f;
                        for(int j=0;j<12;j++) {
                            auto at=wall+t*(offset+.164f*(j-5.5f))+up*1.49f+n*.4f;
                            box(Bark,at,n.x?Vec3{.28f,2.98f,.062f}:Vec3{.062f,2.98f,.28f});
                        }
                        for(float edge:{-1.f,1.f}) {
                            auto at=wall+n*.71f+t*(edge*5.55f);
                            tube(Trim,at,at+up*3.01f,.097f,.097f,10);
                        }
                    }
                    planter(wall+n*1.05f+t*((floor+i)%2?-4.1f:3.85f),n,floor+5*i);
                    if(floor%2==1) planter(wall+n*1.05f+t*.47f,n,floor+11*i);
                }
            }
            box(Glass,center-out*1.2f+up*(h+1.6f),{9.12f,3.2f,10.81f},1);
            box(Trim,center-out*1.2f+up*(h+3.26f),{10.81f,.23f,11.38f});
            for(int i=0;i<2;i++) {
                auto n=i?side:out,t=i?out:side;
                Vec3 wall=center+n*6.935f;
                for(int j=-2;j<=2;j++) {
                    auto base=wall+t*(2.774f*j)+n*1.04f;
                    if(j%2==0) {
                        tube(Trim,base,base+up*3.f,.165f,.128f,12);
                        blocks.push_back({origin+base+up*1.5f,{.165f,1.5f,.165f}});
                    }
                    tube(Amber,base+up*2.93f,base+up*2.965f,.15f,.15f,12);
                }
                Vec3 line=origin+wall+n*1.16f+up*2.84f;
                strips.push_back({line-t*6.39f,line+t*6.39f,{1.9f,1.31f,.71f},.23f,12});
                for(float end:{-1.f,1.f}) {
                    Vec3 at=wall+t*(end*4.06f)+n*.42f+up*.136f;
                    planter(at,n,4.f*end);
                    blocks.push_back({origin+at+up*.21f,n.x?Vec3{.22f,.21f,.95f}:Vec3{.95f,.21f,.22f}});
                }
            }
        }
        void hotel(float x,float z,float signX,float signZ,int style) {
            static const int heights[]={4,7,5,3,6,4,5,8};
            static const char* names[]={"LUMEN","SOL","COVE","TERRA","VISTA","MIRA","NOVA","ALTO"};
            static const Surface bands[]={Gold,Rose,Mint,Rose,Mint,Gold,Rose,Mint};
            auto neon=bands[style];
            auto finish=neon==Gold?Peach:neon==Mint?Ice:Orchid;
            auto wash=neon==Gold?Vec3{2.8f,.68f,.13f}:neon==Mint?Vec3{.11f,1.52f,2.4f}:Vec3{2.65f,.059f,.88f};
            int floors=heights[style];
            float height=floors*3.23f;
            Vec3 up{0,1,0},out{signX,0,0},side{0,0,signZ},center{x,0,z};
            Vec3 front=center+out*6.935f;
            box(finish,center+up*(height*.5f),{13.87f,height,13.87f},floors,true);
            box(Marble,center+up*height,{14.54f,.24f,14.54f});
            box(Trim,center+up*(height+.42f),{13.42f,.77f,13.42f});
            for(int j=0;j<3;j++)
                box(Trim,center+side*(style%2?3.9f:0.f)+up*(height+.81f+j*.52f),{10.f-2*j,.54f,5.9f-1.42f*j});
            box(Steel,center-out*3.81f+up*(height+1.6f),{2.43f,1.7f,3.8f});
            for(int k=1;k<=floors;k++) {
                float y=k*3.23f;
                float w=k==1?16.11f:style%2?14.38f:14.81f;
                if(style==0 && (k==floors || k==1))
                    veranda(center,out,side,y,k==floors,true);
                box(Marble,center+up*(y-.084f),{w,.177f,w});
                if(k==floors || k==1 || style%3==1)
                    box(neon,center+up*(y+.032f),{w-.076f,.048f,w-.076f});
                if(k==floors || k==1)
                    box(Marble,center+up*(y-.24f),{w-.28f,.089f,w-.28f});
                if(k==floors) break;
                for(int bay=-2;bay<=2;bay++) {
                    Vec3 sill=front+side*(2.774f*bay)+up*(y+.64f);
                    box(Marble,sill+out*.092f,{.32f,.11f,2.04f});
                    for(float end:{-1.f,1.f})
                        box(style%2?Trim:Steel,sill+out*.052f+up*.96f+side*(.91f*end),{.13f,1.93f,.072f});
                    if(style%3==2 || (style%3==0 && abs(bay)==2)) {
                        Vec3 ledge=sill-up*.21f+out*.52f;
                        box(Marble,ledge,{1.14f,.155f,2.39f});
                        box(Steel,ledge+up*.96f+out*.55f,{.058f,.059f,2.39f});
                        if((k+bay+style)%3==0)
                            planter(ledge+out*.24f+up*.086f,out,k*7.f+bay);
                        for(int bar=-5;bar<=5;bar++)
                            box(Steel,ledge+up*.5f+out*.55f+side*(bar*.227f),{.024f,.91f,.025f});
                        for(float end:{-1.f,1.f})
                            box(Steel,ledge+up*.95f+side*(1.17f*end),{1.14f,.059f,.057f});
                    }
                }
            }
            // Recessed entry, brass handles, pilasters, canopy downlights.
            for(int k=-2;k<=3;k++) {
                float a=std::clamp(k*2.774f-1.387f,-6.8f,6.8f);
                Vec3 pier=front+side*a;
                box(Marble,pier+up*1.6f,{.46f,3.2f,.34f});
                box(Steel,pier+up*.32f,{.53f,.43f,.39f});
                box(Amber,pier+out*.246f+up*2.16f,{.068f,.51f,.11f});
                if(k<3) box(Amber,pier+side*1.387f+out*.69f+up*2.936f,{.21f,.043f,.31f});
            }
            for(float b:{-1.f,1.f}) {
                // Ceramic planters and folded lance-shaped leaves at the doors.
                Vec3 pot=front+side*(b*1.648f)+out*.49f;
                tube(Marble,pot+up*.136f,pot+up*.719f,.192f,.283f,16);
                tube(Steel,pot+up*.686f,pot+up*.738f,.285f,.289f,16);
                tube(Bark,pot+up*.73f,pot+up*.736f,.278f,0,16);
                blocks.push_back({origin+pot+up*.44f,{.274f,.302f,.274f}});
                for(int k=0;k<36;++k) {
                    float a=2.4f*k+style,spread=.14f+.16f*(k%4);
                    Vec3 radial=side*cosf(a)+out*sinf(a),across=up.cross(radial)*.061f;
                    Vec3 start=pot+up*.719f+radial*.112f;
                    Vec3 mid=radial*spread*.23f+up*(.64f-spread*.48f+.12f*sinf(9*a));
                    Vec3 end=radial*spread*.46f+up*(.29f-spread*.93f);
                    face(Leaf,start,mid+across,mid-across);
                    face(Leaf,start+mid*2,end+across,end-across);
                }
                box(Steel,front+side*(b*1.04f)+up*1.34f+out*.078f,{.16f,2.44f,.083f});
                box(Chrome,front+side*(b*.149f)+up*1.25f+out*.125f,{.066f,.62f,.046f});
                box(Trim,front+out*.22f+side*(b*5.56f)+up*(height*.5f+1.65f),{.46f,height-3.1f,.32f});
            }
            Vec3 fin=front+side*(style%2?5.56f:0.f);
            float length=std::min(9.4f,height-1.66f);
            Vec3 base=fin+out*1.21f+up*(height-length+1.96f);
            blade(base,length,style%2?Amber:neon,names[style]);
            for(int k=-1;k<=1;k++)
                box(Marble,fin+out*.28f+side*(k*.37f)+up*(height*.5f+2.42f),{.66f,height-1.55f,.29f});
            sign(front+out*1.23f+up*3.76f+side*(style%2?0.f:-3.71f),out,style%2?neon:Amber,style%4);
            if(style==0) {
                for(int level=1;level<floors;level++) {
                    Vec3 back=center+side*6.935f+up*(level*3.23f);
                    for(int bay=-2;bay<=2;bay++) {
                        Vec3 sill=back+out*(2.774f*bay)+up*.64f;
                        box(Trim,sill,{2.04f,.16f,.48f});
                        if((level+bay)%2==0) planter(sill+side*.208f+up*.08f,side,level+bay);
                        for(int a:{-1,1}) {
                            Vec3 shutter=sill+out*(1.105f*a)+up*1.01f+side*.079f;
                            box(Steel,shutter,{.38f,1.98f,.122f});
                            for(int j=-7;j<=7;j++)
                                box(Bark,shutter+up*(j*.12f)+side*.069f,{.373f,.076f,.069f});
                        }
                    }
                }
            }
            if(style%3!=2) for(float b:{-1.f,1.f})
                cafe(front+out*1.42f+side*(b*3.94f),out,style%2?Canvas:Steel);
            frontage(center+side*6.94f,side,style);
            Vec3 line=origin+front+out*1.04f+up*2.86f;
            strips.push_back({line-side*6.55f,line+side*6.55f,wash,.17f,15});
            line=origin+front+out*.41f+up*6.58f;
            strips.push_back({line-side*6.8f,line+side*6.8f,wash*.54f,.16f,11});
            strips.push_back({origin+base,origin+base+up*length,wash*.78f,.36f,12});
            lights.push_back({origin+front+out*1.72f+up*2.27f,{6.8f,3.94f,2.15f}});
        }
        void fixture(int type) {
            if(type==2) {
                Vec3 hydrant{},up{0,1,0},side{0,0,1};
                Vec3 top=hydrant+up*.627f;
                tube(Hydrant,hydrant,top,.131f,.123f,12);
                tube(Hydrant,top,top+up*.106f,.149f,.051f,12);
                tube(Steel,top+up*.106f,top+up*.145f,.039f,.039f,6);
                for(float h:{.052f,.56f,.62f})
                    tube(Hydrant,hydrant+up*h,hydrant+up*(h+.034f),.153f,.153f,12);
                for(float sign:{-1.f,1.f}) {
                    auto p=hydrant+up*.41f;
                    tube(Hydrant,p,p+side*(sign*.18f),.078f,.069f);
                    tube(Steel,p+side*(sign*.18f),p+side*(sign*.207f),.081f,.081f);
                }
                return;
            }
            float i=1,j=1;
            Vec3 post{};
            if(type==0) {
                tube(Steel,post,post+Vec3{0,6,0},.098f,.054f);
                tube(Steel,post+Vec3{0,6,0},post+Vec3{2*i,6.42f,0},.062f,.054f);
                box(Steel,post+Vec3{2*i,6.42f,0},{1.06f,.135f,.39f});
                box(Amber,post+Vec3{2*i,6.32f,0},{.98f,.078f,.36f});
            } else {
                Vec3 pole{};
                tube(Steel,pole,pole+Vec3{0,5.64f,0},.123f,.083f);
                tube(Steel,pole+Vec3{0,5.56f,0},pole+Vec3{5.7f*i,5.56f,0},.083f,.058f);
                for(float span:{3.36f,5.42f}) {
                    Vec3 lamp=pole+Vec3{span*i,5.14f,0};
                    box(Steel,lamp,{.436f,1.08f,.31f});
                    for(int k=-1;k<=1;k++) {
                        Vec3 bulb=lamp+Vec3{0,k*.327f,-.161f*j};
                        tube(k==1?Red:Tyre,bulb,bulb+Vec3{0,0,-.045f*j},.132f,0,14);
                        box(Steel,bulb+Vec3{0,.137f,-.076f*j},{.29f,.024f,.19f});
                    }
                }
            }
        }
        Data()=default;
        explicit Data(Cell key) {
            origin={48.f*key.x,0,48.f*key.z};
            std::mt19937 rng(unsigned(key.x)*731559u+unsigned(key.z)*87213u+13982u);
            // Leave out asphalt hidden by the pavement and buildings.
            for(float offset:{0.f,42.f}) {
                face(Road,{offset,0,0},{0,0,48},{6,0,0});
                face(Road,{6,0,offset},{0,0,6},{36,0,0});
            }
            box(Walk,{24,.068f,24},{36,.136f,36});
            for(float i:{-1.f,1.f}) for(float j:{-1.f,1.f}) {
                streetCorner({24+18*i,0,24+18*j},i,j);
                float x=24+i*7.14f,z=24+j*7.14f;
                bool promenade=(key.x==-1 || key.x==0) && (key.z==-1 || key.z==0)
                                && (key.x==-1 ? i>0 : i<0);
                if(promenade) {
                    int style=(key.x==0?4:0)+(key.z==0?2:0)+(j<0?1:0);
                    if(style==4 || style==3)
                        residences({x,0,z},{i,0,0},{0,0,j},style==4?5:3);
                    else hotel(x,z,i,j,style);
                } else {
                    int floors=3+rng()%6;
                    if(rng()%5==0) floors+=8+rng()%12;
                    float h=floors*3.23f;
                    auto wall=floors>10?Glass:rng()%3?Stucco:Coral;
                    box(wall,{x,h*.5f,z},{13.87f,h,13.87f},floors,true);
                    box(Trim,{x,h,z},{14.27f,.32f,14.27f});
                    box(Steel,{x,h+1,z},{5,2,4});
                    box(Trim,{x,3.17f,z},{15.92f,.23f,15.92f});
                    auto neon=rng()%2?Blue:Red;
                    if(floors<=5) box(neon,{x,3.29f,z},{15.95f,.054f,15.95f});
                    int brand=(int(rng()%6)+int(i+1)+int((j+1)*1.5f))%6;
                    if(floors<8) sign({x+7.13f*i,4.27f,z},{i,0,0},neon,brand);
                    if(floors%3==2) sign({x,4.27f,z+7.13f*j},{0,0,j},Amber,(brand+2)%6);
                    for(int k=2;k<floors;k++) {
                        float w=wall==Glass?13.97f:14.26f;
                        box(Trim,{x,k*3.23f,z},{w,.143f,w});
                        if(wall!=Glass && k%2==0) for(float s:{-1.f,1.f}) {
                            box(Trim,{x+7.36f*i,k*3.23f,z+s*3.19f},{1.05f,.17f,4.56f});
                            box(Steel,{x+7.86f*i,k*3.23f+.89f,z+s*3.19f},{.045f,.055f,4.56f});
                            for(int b=-2;b<=2;b++) box(Steel,{x+7.86f*i,k*3.23f+.44f,z+s*3.19f+b*1.115f},{.037f,.9f,.04f});
                        }
                    }
                    for(int k=-2;k<=2;k++)
                        box(Trim,{x+6.97f*i,1.66f,z+k*2.75f},{.26f,3.16f,.19f});
                    for(float side:{-1.f,1.f}) {
                        box(Steel,{x+7.04f*i,1.46f,z+.74f*side},{.12f,2.66f,.058f});
                        box(Chrome,{x+7.13f*i,1.24f,z+.13f*side},{.09f,.48f,.041f});
                        box(Steel,{x+7.045f*i,.51f,z+4.27f*side},{.16f,.77f,4.29f});
                    }
                    box(Steel,{x+7.04f*i,2.79f,z},{.13f,.073f,1.54f});
                    lights.push_back({origin+Vec3{x+8.13f*i,2.9f,z},neon==Red?Vec3{9,.88f,.34f}:Vec3{.22f,4,9}});
                    frontage({x+6.94f*i,0,z},{i,0,0},brand);
                    frontage({x,0,z+6.94f*j},{0,0,j},(brand+3)%7);
                }
                fixtures.push_back({origin+Vec3{24+17.54f*i,.136f,24+14.76f*j},i,0});
                if(i==j) fixtures.push_back({origin+Vec3{24+17.58f*i,.136f,24+17.55f*j},i,1});
                palm({24+17.04f*i,0,24+8.23f*j},6.52f+.22f*(rng()%17),rng()%24);
                palm({24+9.42f*i,0,24+17.1f*j},6.12f+.21f*(rng()%16),rng()%24);
                if(promenade) {
                    bool hero=i>0 && j>0 && key.z==-1;
                    float offset=i==j?3.68f:11.94f;
                    streetTree({24+i*17.34f,0,24+j*offset},i,
                        unsigned(key.x)*541u+unsigned(key.z)*431u+(j>0?78u:687u));
                    float lane=24+i*19.22f;
                    park({lane,0,24+j*6.79f},i>0,hero?Pearl:j>0?Ocean:Paint,hero?0:j>0?1:2);
                    park({lane+.083f*i,0,24+j*12.69f-.41f*i},i>0 && !hero,hero?Ocean:j>0?Paint:Pearl,hero?1:j>0?0:2);
                } else if(rng()%4) park({24+i*19.22f,0,24+j*6.79f},i>0,rng()%2?Paint:Pearl,int(rng()%3));
            }
        }
    };
    struct Resident {
        std::vector<PathTriangle> paths;
        std::array<std::unique_ptr<Mesh3D>,Count> mesh;
        std::array<Block,Count> bounds{};
        std::vector<Fixture> fixtures;
        std::vector<Block> blocks;
        std::vector<PointLight> lights;
        std::vector<LineLight> strips;
        std::vector<Parking> parked;
        detail::SceneBodies bodies;
        explicit Resident(Data&& d,std::shared_ptr<PhysicsWorld> physics={}):fixtures(std::move(d.fixtures)),blocks(std::move(d.blocks)),lights(std::move(d.lights)),strips(std::move(d.strips)),parked(std::move(d.parked)),bodies(physics) {
            if(physics) for(auto& car:parked) {
                float h=car.style==2?.846f:car.style==1?.65f:.737f;
                bodies.box(car.pos+Vec3{0,h,0},{1.932f,2*h,4.54f});
            }
            if(physics) for(auto& f:fixtures) {
                float i=f.sign;
                std::vector<BoxPart> parts;
                if(f.type==2) {
                    parts={{{0,.38f,0},{.145f,.38f,.154f}}};
                } else if(f.type==1) {
                    parts={{{0,2.82f,0},{.119f,2.82f,.119f}},{{2.85f*i,5.56f,0},{2.85f,.082f,.082f}}};
                    for(float span:{3.36f,5.42f}) parts.push_back({{span*i,5.14f,0},{.22f,.54f,.16f}});
                } else {
                    parts={{{0,3,0},{.098f,3,.098f}},{{i,6.21f,0},{1,.14f,.07f}},{{2*i,6.4f,0},{.53f,.11f,.195f}}};
                }
                f.body=physics->breakaway(f.base,parts,f.type==2?56:f.type?168:92,f.type==2?1150:f.type?4200:1750);
                bodies.ids.push_back(f.body);
            }
            for(int i=0;i<Count;i++) {
                auto& b=d.batches[i];
                if(b.indices.empty()) continue;
                // Keep hard surfaces, including kerbs, shopfronts and street furniture.
                if(i!=Leaf && i!=Frond && i!=Crown)
                    bodies.mesh(b,i==Road?.85f:.62f);
                Vec3 lo=b.vertices.front().position,hi=lo;
                for(auto& v:b.vertices) for(auto a:{&Vec3::x,&Vec3::y,&Vec3::z}) {
                    lo.*a=std::min(lo.*a,v.position.*a);
                    hi.*a=std::max(hi.*a,v.position.*a);
                }
                float pad=i==Frond?.31f:i==Leaf?.18f:i==Crown?.06f:.01f;
                bounds[i]={(hi+lo)*.5f,(hi-lo)*.5f+Vec3{pad,pad,pad}};
                mesh[i]=std::make_unique<Mesh3D>(b.vertices,b.indices);
                if(Renderer3D::supportsDxr()) continue;
                // Retain static opaque geometry. Omit alpha cards and
                // sub-decimetre trim, but preserve small emissive signs.
                if(i==Frond || i==Leaf || i==Crown) continue;
                for(size_t j=0;j+2<b.indices.size();j+=3) {
                    Vec3 a=b.vertices[b.indices[j]].position;
                    Vec3 u=b.vertices[b.indices[j+1]].position;
                    Vec3 v=b.vertices[b.indices[j+2]].position;
                    Vec3 area=(u-a).cross(v-a);
                    float limit=(i==Amber || i==Blue || i==Red || i==WhiteLED)?.0001f:.16f;
                    if(area.dot(area)>limit) paths.push_back({a,u,v,i});
                }
            }
        }
    };
#ifdef ATLAS_HAS_ASSIMP
    Promenade promenade;
#endif
    detail::SceneBodies moving;
    WorldStream<Data,Resident> stream{48,3,[](Cell key){return Data(key);},
        [this](Cell,Data&& data){return Resident(std::move(data),moving.world);}};
    std::array<Material3D,Count> mat{};
    PathScene paths;
    int pathX=-99999,pathZ=-99999;
    size_t arrivals=0,evictions=0;
    void updatePaths(Scene3D& s,Vec3 p) {
        s.paths=&paths;
        int x=int(floorf(p.x/24)),z=int(floorf(p.z/24));
        if(pathX==x && pathZ==z && arrivals==stream.arrivals && evictions==stream.evictions) return;
        pathX=x; pathZ=z; arrivals=stream.arrivals; evictions=stream.evictions;
        paths.triangles.clear();
        paths.materials.assign(mat.begin(),mat.end());
        // Textured materials use the mean diffuse reflectance for secondary hits.
        paths.materials[Road].color={.085f,.094f,.11f};
        paths.materials[Walk].color={.32f,.31f,.29f};
        paths.materials[Trim].color={.55f,.52f,.47f};
        paths.materials[Stucco].color={.53f,.45f,.37f};
        paths.materials[Coral].color={.46f,.23f,.16f};
        for(auto& [key,cell]:stream.cells()) {
            if(std::abs(key.x*48+24-(x*24+12))>84 || std::abs(key.z*48+24-(z*24+12))>84) continue;
            paths.triangles.insert(paths.triangles.end(),cell.paths.begin(),cell.paths.end());
        }
        ++paths.revision;
    }
    struct Vehicle { Vec3 pos; float speed,dir; bool initialized=false; float roll=0; };
    std::array<Vehicle,6> traffic{};
    std::array<std::shared_ptr<CrushFrame>,6> frames{};
    BodyHandle playerCar{};
    #include "VehicleBody.inl"
    std::map<uint64_t,std::unique_ptr<Coach>> cars;
    std::set<std::pair<float,float>> vacated;
    std::unique_ptr<PhysicsProps> debris;
    void adopt(BodyHandle h,int style,Material3D paint,std::shared_ptr<CrushFrame> frame={}) {
        auto& world=*moving.world;
        if(!debris) debris=std::make_unique<PhysicsProps>(moving.world,8500000);
        if(cars.contains(h.value)) return;
        auto& car=cars[h.value];
        car=std::make_unique<Coach>(h,style,paint);
        if(frame) car->frame=std::move(frame);
        car->install(world);
        world.fitCarNodes(h,car->frame,style,car->mass);
    }
    void takeTraffic(int lane) {
        auto h=moving.ids.at(lane);
        auto color=mat[lane%3==1?Ocean:Paint];
        if(lane%3==2) color.color={.027f,.069f,.145f};
        adopt(h,lane%3,color,std::move(frames[lane]));
        moving.world->drive(h,0,0,1,1);
        moving.ids[lane]={};
    }
    void clearCars() {
        if(debris) debris->clear();
        for(auto& [key,c]:cars) {
            c->removeParts(*moving.world);
            if(moving.world->contains(c->id)) moving.world->remove(c->id);
        }
        cars.clear();
        vacated.clear();
    }
    ~Impl(){ clearCars(); }
    std::array<float,6> streets{};
    void drawCar(Scene3D& s,BodyHandle id,Vec3 p,int lane,bool reset) {
        auto& world=*moving.world;
        auto model=world.transform(id)*Matrix4::translation(0,-.65f,0);
        auto d=world.position(id)-p;
        auto& mesh=(d.dot(d)>28*28?distantFleet:fleet)[lane%3]->mesh;
        for(int i=0;i<Count;i++) if(mesh[i]) {
            auto m=mat[i];
            if(i==Paint && lane%3==1) m=mat[Ocean];
            if(i==Paint && lane%3==2) m.color={.027f,.069f,.145f};
            auto t=model;
            if(i>=Wheels) {
                int k=(i-Wheels)/4;
                t=world.wheel(id,k)*Matrix4::translation(k%2?-.858f:.858f,-.327f,k<2?1.41f:-1.41f);
            }
            s.objects.push_back({*mesh[i],t,m,d.dot(d)<34*34});
            s.objects.back().motionId=reset?0u:unsigned(10000+lane*Count+i);
        }
    }
    std::array<std::unique_ptr<Resident>,3> furniture;
    std::array<std::unique_ptr<Resident>,3> fleet,distantFleet;
    explicit Impl(const std::string& root)
        :asphalt(root,"worn_asphalt","2k"),paving(root,"concrete_pavement_03","2k"),
         brick(root,"brick_wall_02","1k"),plaster(root,"rough_plaster_03","1k"),
         lime(root,"white_plaster_02","1k"),terrazzo(root,"terrazzo_tiles","1k"),
         palmSkin(root,"palm_bark","1k") {
        for(int i=0;i<3;i++) {
            Data fixture;
            fixture.fixture(i);
            furniture[i]=std::make_unique<Resident>(std::move(fixture));
            Data model;
            model.coachwork(i);
            fleet[i]=std::make_unique<Resident>(std::move(model));
            Data distant;
            distant.coarse=true;
            distant.coachwork(i);
            distantFleet[i]=std::make_unique<Resident>(std::move(distant));
        }
        mat[WhiteLED]={{.88f,.95f,1},.05f,.24f,{7.4f,7.85f,8.7f}};
        mat[Canvas]={{.39f,.059f,.041f},0,.83f};
        mat[Canvas].grain=.33f;
        mat[Hydrant]={{.53f,.041f,.016f},.31f,.38f};
        mat[Road]={{.77f,1.04f,1.34f},0,.81f};
        mat[Road].puddles=true;
        mat[Road].finish=Finish3D::Asphalt;
        mat[Walk]={{1.5f,1.53f,1.58f},0,.81f};
        mat[Walk].finish=Finish3D::Concrete;
        mat[Walk].puddles=true;
        mat[Stucco]={{1.32f,1.39f,1.47f},0,.81f};
        mat[Coral]={{.86f,.65f,.54f},0,.83f};
        mat[Coral].finish=mat[Stucco].finish=Finish3D::Stucco;
        asphalt.apply(mat[Road],2.65f,.45f);
        paving.apply(mat[Walk],2.1f,.72f);
        brick.apply(mat[Coral],1.85f,.85f);
        plaster.apply(mat[Stucco],1.65f,.7f);
        mat[Glass]={{.098f,.169f,.227f},.39f,.39f};
        mat[Glass].finish=Finish3D::CurtainWall;
        mat[Trim]={{1.5f,1.53f,1.52f},.08f,.63f};
        plaster.apply(mat[Trim],2.4f,.33f);
        mat[Steel]={{.061f,.069f,.074f},.53f,.41f};
        mat[Amber]={{.8f,.59f,.26f},0,.44f,{6,3.8f,1.56f}};
        mat[Blue]={{.04f,.6f,.81f},0,.4f,{.04f,1.54f,2.18f}};
        mat[Red]={{.8f,.03f,.05f},0,.4f,{3.4f,.08f,.075f}};
        mat[Bark]={{.15f,.083f,.043f},0,.94f};
        mat[Bark].grain=.33f;
        mat[Leaf]={{.056f,.145f,.034f},0,.81f};
        mat[Leaf].foliage=.12f;
        mat[Frond]={{.29f,.52f,.18f},0,.67f};
        mat[Frond].foliage=.21f;
        mat[Frond].albedo=&fronds;
        mat[Frond].alphaCutoff=.41f;
        mat[Crown]={{.49f,.69f,.29f},0,.59f};
        mat[Crown].albedo=&broad;
        mat[Crown].foliage=.036f;
        mat[Paint]={{.31f,.031f,.016f},.47f,.24f};
        mat[Gold]={{1,.51f,.18f},0,.28f,{6.3f,1.63f,.38f}};
        mat[Mint]={{.17f,.91f,.89f},0,.28f,{.14f,4.2f,3.8f}};
        mat[Rose]={{1,.082f,.33f},0,.28f,{5.1f,.075f,1.46f}};
        mat[Peach]={{1,.87f,.79f},0,.69f,{1.f,.26f,.061f}};
        mat[Ice]={{.74f,.95f,1},0,.69f,{.034f,.63f,.88f}};
        mat[Orchid]={{1,.79f,.91f},0,.69f,{1,.036f,.34f}};
        for(auto finish:{Peach,Ice,Orchid}) {
            mat[finish].finish=Finish3D::Deco;
            lime.apply(mat[finish],2.65f,.52f);
        }
        mat[Marble]={{.92f,1,1.08f},0,.44f};
        terrazzo.apply(mat[Marble],1.85f,.48f);
        mat[Trunk]={{1.12f,1.03f,.89f},0,.87f};
        palmSkin.apply(mat[Trunk],0,.84f);
        mat[Ocean]={{.012f,.46f,.58f},.39f,.21f};
        mat[Pearl]={{.77f,.76f,.72f},.24f,.23f};
        for(auto coat:{Ocean,Paint,Pearl}) mat[coat].finish=Finish3D::Automotive;
        mat[Tyre]={{.021f,.02f,.02f},0,.84f};
        mat[Chrome]={{.49f,.52f,.54f},.64f,.28f};
        mat[FrontSpokes]=mat[RearSpokes]=mat[Chrome];
        for(int i=0;i<4;i++) {
            int slot=Wheels+i*4;
            for(auto m:{Tyre,Chrome,Steel,Hydrant}) mat[slot++]=mat[m];
        }
        mat[Glazing]={{.019f,.027f,.035f},.12f,.098f};
        mat[Glazing].finish=Finish3D::VehicleGlass;
        mat[Window]={{.024f,.041f,.058f},.41f,.14f};
    }
    static float ground(float x,float z) {
        auto rise=[](float v){return std::clamp((fabsf(remainderf(v,48.f))-5.85f)*6.67f,0.f,1.f);};
        return .136f*rise(x)*rise(z);
    }
    template<class F> void nearby(Vec3 p,F fn) const {
        for(auto& [key,c]:cars) if(moving.world->contains(c->id)) {
            auto m=moving.world->transform(c->id);
            auto extent=[&](int i){return .94f*fabsf(m.at(i,0))+2.22f*fabsf(m.at(i,2));};
            fn(Block{moving.world->position(c->id),{extent(0),.74f,extent(2)}});
        }
        for(auto& car:traffic) if(car.initialized)
            fn(Block{car.pos+Vec3{0,.65f,0},{2.26f,.65f,.94f}});
        for(auto& [key,cell]:stream.cells())
            if(std::abs(key.x*48+24-p.x)<34 && std::abs(key.z*48+24-p.z)<34) {
                for(auto& f:cell.fixtures) {
                    if(f.type==2) {
                        auto pos=f.body.value?moving.world->position(f.body):f.base;
                        fn(Block{pos+Vec3{0,.38f,0},{.15f,.38f,.19f}});
                    } else if(!f.body.value || moving.world->mounted(f.body)) fn(Block{f.base+Vec3{0,3,0},{.12f,3,.12f}});
                    else {
                        auto m=moving.world->transform(f.body);
                        Vec3 axis{m.at(0,1),m.at(1,1),m.at(2,1)};
                        for(float t=.12f;t<5.9f;t+=.24f) fn(Block{moving.world->position(f.body)+axis*t,{.12f,.12f,.12f}});
                    }
                }
                for(auto& b:cell.blocks) {
                    if(b.half.z==2.27f && vacated.contains({b.center.x,b.center.z})) continue;
                    fn(b);
                }
            }
    }
    void collide(Vec3& p,Vec3& speed) const {
        nearby(p,[&](const Block& b) {
            if(p.y>b.center.y+b.half.y) return;
            auto d=p-b.center;
            float x=b.half.x+.29f-fabsf(d.x),z=b.half.z+.29f-fabsf(d.z);
            if(x<=0 || z<=0) return;
            if(x<z) { p.x+=copysignf(x,d.x); speed.x=0; }
            else { p.z+=copysignf(z,d.z); speed.z=0; }
        });
    }
    float camera(Vec3 focus,Vec3 delta) const {
        float fraction=1;
        nearby(focus,[&](const Block& b){
            auto q0=focus-b.center;
            if(fabsf(q0.x)<=b.half.x+.16f && fabsf(q0.y)<=b.half.y+.16f && fabsf(q0.z)<=b.half.z+.16f) return;
            float enter=0,exit=fraction;
            for(auto axis:{&Vec3::x,&Vec3::y,&Vec3::z}) {
                float d=delta.*axis,q=b.center.*axis-focus.*axis,r=b.half.*axis+.16f;
                if(fabsf(d)<.00001f) { if(fabsf(q)>r) return; continue; }
                float a=(q-r)/d,h=(q+r)/d;
                enter=std::max(enter,std::min(a,h)); exit=std::min(exit,std::max(a,h));
            }
            if(enter<exit) fraction=std::max(.03f,enter);
        });
        return fraction;
    }
    static Vec3 parkColor(int seed) {
                        static constexpr Vec3 paint[]={{.166f,.021f,.017f},{.025f,.033f,.046f},
                            {.29f,.32f,.34f},{.093f,.158f,.182f},{.024f,.062f,.109f},
                            {.35f,.29f,.221f},{.69f,.67f,.59f},{.064f,.14f,.102f}};
        return paint[(seed/7)%8];
    }
    void submit(Scene3D& s,Vec3 p,float dt) {
        if(s.citySkyline && !s.skyPanorama) s.skyPanorama=&panorama;
        stream.update(p.x,p.z);
        // Retire abandoned dynamic vehicles before their supporting cells unload.
        std::erase_if(cars,[&](auto& entry) {
            auto& c=*entry.second;
            if(c.id==playerCar) return false;
            auto d=moving.world->position(c.id)-p;
            if(d.dot(d)<120*120) return false;
            if(c.parking.x!=0) {
                auto pos=c.parking;
                if(stream.cells().contains({int(floorf(pos.x/48)),int(floorf(pos.z/48))})) return false;
                vacated.erase({pos.x,pos.z});
            }
            c.removeParts(*moving.world);
            moving.world->remove(c.id);
            return true;
        });
        if(s.indirectLight && !Renderer3D::supportsDxr()) updatePaths(s,p);
        else s.paths=nullptr;
#ifdef ATLAS_HAS_ASSIMP
        promenade.submit(s,p,dt);
#endif
        std::vector<PointLight> lamps;
        std::vector<std::pair<float,LineLight>> candidates;
        auto& contacts=s.vehicleContacts;
        contacts.clear();
        auto contact=[&](Vec3 center,float angle,float lights=1.f) {
            auto d=center-p;
            if(d.dot(d)<43*43) contacts.push_back({center.x,center.z,angle,.94f,2.25f,.855f,1.41f,lights});
        };
        for(auto& [key,cell]:stream.cells()) {
            Vec3 center{key.x*48.f+24,0,key.z*48.f+24};
            float dist=hypotf(center.x-p.x,center.z-p.z);
            if(dist>167) continue;
            if(dist<110) for(auto& parked:cell.parked) {
                auto pos=parked.pos;
                if(vacated.contains({pos.x,pos.z})) {
                    auto old=cell.bodies.ids[size_t(&parked-cell.parked.data())];
                    if(moving.world->contains(old)) moving.world->remove(old);
                    continue;
                }
                // Keep paint, parking angle and ignition state tied to the
                // space as cells stream out and back in.
                int seed=std::abs(int(std::round(pos.x*101))+int(std::round(pos.z*179)));
                float turn=(parked.reverse?180.f:0.f)+(seed%11-5)*.51f;
                bool showcase=pos.x<0 && pos.x>-6 && pos.z<-8 && pos.z>-19;
                bool on=showcase || seed%5==1;
                if(playerCar.value && (pos-p).dot(pos-p)<144) {
                    auto index=size_t(&parked-cell.parked.data());
                    auto old=cell.bodies.ids[index];
                    if(moving.world->contains(old)) moving.world->remove(old);
                    auto h=moving.world->sedan(pos,turn);
                    auto paint=mat[parked.paint];
                    if(!showcase) paint.color=parkColor(seed);
                    adopt(h,parked.style,paint);
                    cars.at(h.value)->parking=pos;
                    moving.world->drive(h,0,0,1,1);
                    vacated.emplace(pos.x,pos.z);
                    continue;
                }
                contact(pos,turn*.017453293f,on?1.f:0.f);
                auto delta=pos-p;
                if(delta.dot(delta)>78*78) continue;
                auto model=Matrix4::translation(pos.x,0,pos.z)*Matrix4::rotationY(turn);
                auto& mesh=(delta.dot(delta)>28*28?distantFleet:fleet)[parked.style]->mesh;
                for(int i=0;i<Count;i++) if(mesh[i]) {
                    auto material=mat[i==Paint?int(parked.paint):i];
                    if(i==Paint && !showcase) {
                        material.color=parkColor(seed);
                    }
                    if(!on && (i==Red || i==Gold || i==WhiteLED)) {
                        material.emission={};
                        material.metallic=.42f;
                        material.roughness=.15f;
                        material.color=i==Red?Vec3{.31f,.009f,.006f}:material.color*.29f;
                    }
                    s.objects.push_back({*mesh[i],model,material,delta.dot(delta)<34*34,
                        pos+Vec3{0,.87f,0},{1.28f,.88f,2.44f},delta.dot(delta)<36*36});
                }
            }
            if(dist<60) for(auto& line:cell.strips) {
                auto d=line.end-line.start;
                auto q=p+Vec3{0,1.6f,0}-line.start;
                auto offset=q-d*std::clamp(q.dot(d)/d.dot(d),0.f,1.f);
                float distance=sqrtf(offset.dot(offset));
                if(distance<36) candidates.emplace_back(distance,line);
            }
            for(auto& f:cell.fixtures) {
                bool on=!f.body.value || moving.world->mounted(f.body);
                auto model=on?Matrix4::translation(f.base.x,f.base.y,f.base.z):moving.world->transform(f.body);
                if(f.sign<0) model=model*Matrix4::rotationY(180);
                auto& mesh=furniture[f.type]->mesh;
                for(int i=0;i<Count;i++) if(mesh[i]) {
                    auto material=mat[i];
                    if(!on) material.emission={};
                    s.objects.push_back({*mesh[i],model,material,dist<60});
                }
                if(on && !f.type && dist<60) lamps.push_back({f.base+Vec3{2*f.sign,6.2f,0},{43,25,11}});
            }
            if(dist<60) lamps.insert(lamps.end(),cell.lights.begin(),cell.lights.end());
            for(int i=0;i<Count;i++) if(cell.mesh[i]) {
                if(dist>96 && i>Bark && i<Frond) continue;
                auto bounds=cell.bounds[i];
                s.objects.push_back({*cell.mesh[i],Matrix4::identity(),mat[i],i!=Road,
                    bounds.center,bounds.half,dist<76});
            }
        }
        std::sort(candidates.begin(),candidates.end(),[](auto& a,auto& b){return a.first<b.first;});
        s.strips.clear();
        float limit=candidates.size()>12 ? candidates[12].first : 36.f;
        for(auto [distance,line]:candidates) {
            if(s.strips.size()==12) break;
            float w=std::clamp((limit-distance)*.2f,0.f,1.f);
            line.intensity=line.intensity*(w*w*(3-2*w));
            s.strips.push_back(line);
        }
        // Two opposing lanes on the nearest three cross streets. Wrap only
        // outside the playable foreground, keeping a stable motion ID per car.
        if(debris) debris->submit(s);
        for(auto& [key,c]:cars) if(moving.world->contains(c->id)) {
            c->draw(*this,s,p);
            auto m=moving.world->transform(c->id);
            auto pos=moving.world->position(c->id);
            contact(pos,atan2f(m.at(0,2),m.at(2,2)),c->id==playerCar?1.f:0.f);
            if(c->id==playerCar) lamps.push_back({pos-Vec3{m.at(0,2),0,m.at(2,2)}*2.88f,{3.6f,2.7f,1.79f}});
        }
        int row=int(roundf(p.z/48));
        for(int lane=0;lane<6;lane++) {
            auto& car=traffic[lane];
            float dir=lane%2?1.f:-1.f;
            int street=row+(lane/2-(row%3+3)%3+4)%3-1;
            float z=street*48.f+dir*1.95f;
            float cruise=6.9f+.47f*lane;
            if(moving.world) {
                auto& w=*moving.world;
                bool reset=!car.initialized || !moving.ids[lane].value || streets[lane]!=z || fabsf(car.pos.x-p.x)>76 || car.pos.y<-6;
                if(reset) {
                    auto spawn=Vec3{p.x-dir*(car.initialized?74.f:18.f+lane*10.f),0,z};
                    if(!car.initialized) moving.ids.push_back({});
                    else if(moving.ids[lane].value) w.remove(moving.ids[lane]);
                    moving.ids[lane]=w.sedan(spawn,-90*dir,cruise);
                    frames[lane]=std::make_shared<CrushFrame>();
                    w.fitCarNodes(moving.ids[lane],frames[lane],lane%3,1460);
                    streets[lane]=z;
                    car.initialized=true;
                }
                auto id=moving.ids[lane];
                auto m=w.transform(id);
                car.pos=w.position(id)-Vec3{0,.65f,0};
                float ahead=(p.x-car.pos.x)*dir;
                float target=fabsf(p.z-z)<2.79f && ahead>0?std::clamp((ahead-4.f)*1.46f,0.f,cruise):cruise;
                float err=target-w.velocity(id).x*dir;
                float steer=dir*((z-car.pos.z)*.18f+m.at(2,2)*1.6f);
                w.drive(id,std::clamp(err*.35f,0.f,1.f),std::clamp(steer,-1.f,1.f),std::clamp(-err*.35f,0.f,1.f));
                contact(car.pos,atan2f(m.at(0,2),m.at(2,2)));
                drawCar(s,id,p,lane,reset);
                lamps.push_back({car.pos+Vec3{dir*2.88f,.72f,0},{3.6f,2.7f,1.79f}});
                continue;
            }
            bool reset=!car.initialized || z!=car.pos.z || fabsf(car.pos.x-p.x)>76;
            if(reset) car={{p.x-dir*(car.initialized?74.f:18.f+lane*10.f),0,z},cruise,dir,true};
            float ahead=(p.x-car.pos.x)*dir;
            bool crossing=fabsf(p.z-z)<2.79f && ahead>0;
            float target=crossing?std::clamp((ahead-4.f)*1.46f,0.f,cruise):cruise;
            car.speed+=std::clamp(target-car.speed,-8.f*dt,3.f*dt);
            float travel=car.speed*dt;
            if(crossing) travel=std::min(travel,std::max(0.f,ahead-3.52f));
            car.pos.x+=dir*travel;
            car.roll=fmodf(car.roll-travel*57.29578f/.327f,360.f);
            contact(car.pos,-dir*1.57079633f);
            auto model=Matrix4::translation(car.pos.x,0,z)*Matrix4::rotationY(-90*dir);
            auto delta=car.pos-p;
            auto& sedan=(delta.dot(delta)>28*28?distantFleet:fleet)[lane%3];
            for(int i=0;i<Count;i++) if(sedan->mesh[i]) {
                auto material=mat[i];
                if(i==Paint && lane%3==1) material=mat[Ocean];
                if(i==Paint && lane%3==2) material.color={.027f,.069f,.145f};
                auto transform=model;
                if(i>=Wheels) {
                    float axle=i<Wheels+8?-1.41f:1.41f;
                    transform=model*Matrix4::translation(0,.327f,axle)*Matrix4::rotationX(car.roll)
                        *Matrix4::translation(0,-.327f,-axle);
                }
                s.objects.push_back({*sedan->mesh[i],transform,material,delta.dot(delta)<34*34,
                    car.pos+Vec3{0,.73f,0},{2.4f,.82f,1.16f},false,
                    reset?0u:unsigned(10000+lane*Count+i)});
            }
            lamps.push_back({car.pos+Vec3{dir*2.88f,.72f,0},{3.6f,2.7f,1.79f}});
        }
        auto distance=[&](VehicleFootprint v) {
            float x=v.x-p.x,z=v.z-p.z;
            return x*x+z*z;
        };
        std::sort(contacts.begin(),contacts.end(),[&](auto a,auto b){return distance(a)<distance(b);});
        if(contacts.size()>12) contacts.resize(12);
        auto score=[&](PointLight a){ auto d=a.position-p;return d.dot(d); };
        std::sort(lamps.begin(),lamps.end(),[&](auto a,auto b){return score(a)<score(b);});
        // The last selected light must approach zero before ranks swap.
        if(s.lights.size()>=8) return;
        size_t slots=8-s.lights.size();
        float cutoff=lamps.size()>slots?sqrtf(score(lamps[slots])):32.f;
        for(auto lamp:lamps) {
            if(s.lights.size()>=8) break;
            float margin=std::min(28.f,cutoff)-sqrtf(score(lamp));
            float u=std::clamp(margin/3.f,0.f,1.f);
            lamp.intensity=lamp.intensity*(u*u*(3-2*u));
            s.lights.push_back(lamp);
        }
    }
};

CityDistrict::CityDistrict(const std::string& dir,std::shared_ptr<PhysicsWorld> physics)
    :data(std::make_unique<Impl>((dir.empty()?std::string(ATLAS_URBAN_DIR):dir)+"/")) { data->moving.world=std::move(physics); }
CityDistrict::~CityDistrict()=default;
void CityDistrict::setPlayerCar(BodyHandle car) {
    if(!data->moving.world || !data->moving.world->contains(car)) throw std::invalid_argument("Unknown sedan");
    data->adopt(car,0,data->mat[Impl::Paint]);
    data->playerCar=car;
}
BodyHandle CityDistrict::nearestCar(Vec3 p,float range) {
    auto& w=*data->moving.world;
    float best=range*range;
    BodyHandle result{};
    int lane=-1;
    auto consider=[&](BodyHandle id,int slot) {
        if(!w.contains(id)) return;
        auto v=w.velocity(id);
        if(v.dot(v)>4) return;
        auto delta=p-w.position(id);
        float dist=delta.dot(delta);
        if(dist<best) {best=dist;result=id;lane=slot;}
    };
    for(auto& [key,c]:data->cars) consider(c->id,-1);
    for(size_t i=0;i<data->moving.ids.size();i++) consider(data->moving.ids[i],int(i));
    if(lane>=0) data->takeTraffic(lane);
    return result;
}
void CityDistrict::selectCar(BodyHandle h) {
    if(!data->cars.contains(h.value)) throw std::invalid_argument("Car not in district");
    data->playerCar=h;
}
bool CityDistrict::hasFrontDoor(BodyHandle h,float side) const {
    return data->moving.world->load(data->cars.at(h.value)->hinges[side>0]).attached;
}
void CityDistrict::openDoor(float side,float degrees) {
    auto& c=*data->cars.at(data->playerCar.value);
    auto joint=c.hinges[side>0];
    auto& w=*data->moving.world;
    if(w.load(joint).attached) w.driveHinge(joint,degrees,degrees>0?420:1600,degrees>0?6:12);
}
CityDistrict::PanelBinding CityDistrict::panel(BodyHandle h,Panel name) const {
    auto& car=*data->cars.at(h.value);
    auto k=static_cast<size_t>(name);
    if(k<car.trim.size()) return {car.trim[k].body,car.trim[k].joint};
    k-=car.trim.size();
    return {car.doors.at(k),car.hinges.at(k)};
}
void CityDistrict::breakPart(BodyHandle h,CarPart part,unsigned index) {
    if(index>=(part==CarPart::Glass?6u:4u)) throw std::out_of_range("Unknown part");
    data->cars.at(h.value)->separate(*data->moving.world,*data->debris,int(part),index);
}
CityDistrict::Damage CityDistrict::damage(BodyHandle h) const {
    auto& car=*data->cars.at(h.value);
    Damage d;
    d.brokenBeams=car.frame->fractures;
    d.tornPatches=car.tears;
    for(size_t i=0;i<car.hull.size();i++) {
        auto off=car.hull[i]-car.restHull[i];
        d.crushMetres=std::max(d.crushMetres,sqrtf(off.dot(off)));
    }
    auto& w=*data->moving.world;
    for(auto& a:car.trim) if(a.present) d.lostPanels+=!w.load(a.joint).attached;
    for(auto hinge:car.hinges) if(hinge.value) d.lostPanels+=!w.load(hinge).attached;
    for(auto wheel:car.tires) d.lostWheels+=wheel.value!=0;
    for(bool glass:car.broken) d.brokenGlass+=glass;
    return d;
}
void CityDistrict::processDamage(float) {
    if(!data->playerCar.value) return;
    auto& w=*data->moving.world;
    // Resolve each pane independently, including simultaneous contacts.
    std::map<uint64_t,std::pair<uint64_t,int>> panes;
    for(auto& [key,car]:data->cars) for(int k=0;k<4;k++)
        if(car->doors[k].value && !car->broken[k]) panes.emplace(car->doors[k].value,std::pair{key,k});
    for(auto& hit:w.impacts()) for(auto id:{hit.a,hit.b}) {
        if(hit.energy<15) continue;
        if(hit.energy>1700) {
            auto& ids=data->moving.ids;
            auto it=std::find(ids.begin(),ids.end(),id);
            if(it!=ids.end()) data->takeTraffic(int(it-ids.begin()));
        }
        if(auto car=data->cars.find(id.value);car!=data->cars.end())
            car->second->dent(w,*data->debris,hit);
        auto pane=panes.find(id.value);
        if(pane==panes.end()) continue;
        auto [key,k]=pane->second;
        auto m=w.transform(id);
        float height=(hit.point-w.position(id)).dot({m.at(0,1),m.at(1,1),m.at(2,1)});
        if(hit.energy>800 || (height>.2f && hit.energy>30))
            data->cars.at(key)->breakGlass(w,*data->debris,k);
    }
    for(auto& [key,car]:data->cars) car->advance(w,*data->debris);
}
bool CityDistrict::isTraffic(BodyHandle h) const {
    auto& ids=data->moving.ids;
    for(auto& [key,car]:data->cars) {
        for(auto& a:car->trim) if(a.present && a.body==h && data->moving.world->load(a.joint).attached) return true;
        for(int k=0;k<4;k++) if(car->doors[k].value && car->doors[k]==h && data->moving.world->load(car->hinges[k]).attached) return true;
    }
    return data->cars.contains(h.value) || std::find(ids.begin(),ids.end(),h)!=ids.end();
}
void CityDistrict::warm(Vec3 p) { data->stream.update(p.x,p.z,true); }
CityDistrict::Stats CityDistrict::stats() const {
    auto& s=data->stream;
    return {s.cells().size(),s.arrivals,s.evictions};
}
bool CityDistrict::loaded(Vec3 p) const {
    return data->stream.cells().contains({int(floorf(p.x/48)),int(floorf(p.z/48))});
}
float CityDistrict::ground(float x,float z) { return Impl::ground(x,z); }
void CityDistrict::collide(Vec3& p,Vec3& v) const { data->collide(p,v); }
float CityDistrict::camera(Vec3 p,Vec3 d) const { return data->camera(p,d); }
void CityDistrict::submit(Scene3D& s,Vec3 p,float dt) { data->submit(s,p,dt); }
void CityDistrict::twilight(Scene3D& s) {
    sunset(s);
    s.sunDirection={.51f,.18f,-.79f};
    s.skyGain={.171f,.192f,.248f};
    s.skyRotation=.547f;
    s.sunlight={.23f,.22f,.33f};
    s.horizon={.225f,.169f,.163f};
    s.zenith={.056f,.092f,.163f};
    s.bloom=.198f;
    s.wetness=.58f;
    s.fog=.0027f;
    s.exposure=1.09f;
    s.atmosphere.density=s.fog;
    s.atmosphere.sunStrength=.12f;
}
void CityDistrict::sunset(Scene3D& s) {
    s.citySkyline=true;
    s.sunDirection={-.14f,.075f,-1};
    s.skyGain={.63f,.63f,.68f};
    s.skyRotation=.6235f;
    s.horizon={.51f,.335f,.274f};
    s.zenith={.083f,.199f,.398f};
    s.sunlight={4.7f,2.52f,1.19f};
    s.planarPuddles=true;
    s.depthPrepass=true;
    s.shadowRadius=57;
    s.fadeDistance=120;
    s.bloom=.168f;
    s.wetness=.74f;
    s.fog=.0061f;
    s.exposure=.94f;
    s.atmosphere.density=s.fog;
    s.atmosphere.sunStrength=.48f;
    s.atmosphere.range=44;
}
}
