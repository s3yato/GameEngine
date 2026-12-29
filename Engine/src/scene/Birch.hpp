#pragma once
#include <atlas/graphics/Texture.hpp>
#include <atlas/render/Renderer3D.hpp>
#include <algorithm>
#include <cmath>
#include <random>

namespace atlas::woodland::detail {

struct Sampler {
    std::mt19937 engine;
    explicit Sampler(unsigned seed):engine(seed) {}
    float operator()() { return std::generate_canonical<float,24>(engine); }
    float between(float a,float b) { return std::lerp(a,b,(*this)()); }
};

struct BirchMaps {
    std::unique_ptr<Texture> paper,normal,leaf;
    static unsigned char byte(float x) {return static_cast<unsigned char>(std::clamp(x,0.f,255.f));}

    // A continuous sheet of pale outer bark. Scatter overlapping raised
    // scars, horizontal lenticels and short rolls with a darker underside.
    BirchMaps() {
        constexpr int w=512,h=1024;
        auto at=[](int x,int y) { return (x&(w-1))+w*(y&(h-1)); };
        std::vector<float> height(w*h),base(w*h);
        Sampler rand(8054);
        for(int y=0;y<h;y++) for(int x=0;x<w;x++) {
            float u=x*.012271846f,v=y*.006135923f;
            float stain=std::sin(u*2+v+std::sin(v*3))*std::cos(v*5-u);
            float fibre=std::sin(u*31+std::cos(v*9))+std::cos(u*53+std::sin(v*17));
            int k=at(x,y);
            height[k]=.62f*stain+.18f*fibre+.21f*rand();
            base[k]=181+19*stain+3*fibre+17*rand();
        }
        for(int j=0;j<3100;j++) {
            int x=int(rand()*w),y=int(rand()*h);
            bool scar=j<54, roll=!scar && j<118;
            float sx=scar?rand.between(8,38):roll?rand.between(18,70):rand.between(1,18);
            float sy=scar?rand.between(3,19):roll?rand.between(1,4):rand.between(.4f,1.7f);
            float slope=rand.between(-.14f,.14f),phase=6.28f*rand(),depth=rand.between(.45f,1);
            int spread=int(1.35f*sy+.24f*sx+3);
            for(int i=-int(sx);i<=int(sx);i++) for(int b=-spread;b<=spread;b++) {
                float u=i/sx;
                float v=(b-i*slope-.07f*sx*std::sin(phase+u*3))/sy;
                float d=u*u+v*v;
                if(scar) d+=.21f*std::cos(u*5+phase+v*2)+.18f*std::sin(v*9+phase)+.17f*std::cos(i*.47f+b);
                if(d>1.45f) continue;
                int k=at(x+i,y+b);
                float edge=std::clamp((1.12f-d+.16f*std::cos(b*2.f)+.26f*rand())*3,0.f,1.f);
                float core=std::clamp((.88f-d+.18f*std::sin(i+b*.33f)) * 4,0.f,1.f);
                if(roll) {
                    height[k]+=edge*(v>0?1.26f:-.25f);
                    base[k]+=edge*(v>0?34:-65);
                } else {
                    height[k]+=depth*(edge-core*2.15f);
                    float dark=scar?rand.between(32,74):rand.between(50,121);
                    base[k]=std::lerp(base[k]+16*(edge-core),dark,core*depth);
                }
            }
        }
        std::vector<unsigned char> rgba(w*h*4,255),norm(rgba);
        for(int y=0;y<h;y++) for(int x=0;x<w;x++) {
            int k=at(x,y);
            float c=base[k];
            rgba[k*4]=byte(c*1.04f); rgba[k*4+1]=byte(c); rgba[k*4+2]=byte(c*.88f);
            Vec3 n=Vec3{height[at(x-1,y)]-height[at(x+1,y)],
                        height[at(x,y-1)]-height[at(x,y+1)],2.8f}.unit();
            norm[k*4]=byte(128+127*n.x); norm[k*4+1]=byte(128+127*n.y); norm[k*4+2]=byte(128+127*n.z);
        }
        paper=std::make_unique<Texture>(w,h,rgba);
        normal=std::make_unique<Texture>(w,h,norm);
        paper->repeat(); normal->repeat(); paper->anisotropy(4);
        // Four variants across the sheet. Use an opaque mesh silhouette
        // so individual leaves remain visible in distant shadow maps.
        constexpr int size=96;
        for(int j=0;j<4;j++) for(int y=0;y<size;y++) for(int x=0;x<size;x++) {
            float u=std::abs((x+.5f)*2/size-1),v=(y+.5f)/size;
            float rib=std::abs(std::remainder(v*7-u*(1.04f+.23f*v),1.f));
            float veins=std::max(std::exp(-u*u*620),.69f*std::exp(-rib*rib*340));
            float value=.86f+.12f*rand()+.17f*v+.08f*u+.28f*veins;
            int k=((4*y+j)*size+x)*4;
            rgba[k]=byte((78+j*17)*value); rgba[k+1]=byte((112+j*10)*value);
            rgba[k+2]=byte((43+j*2)*value); rgba[k+3]=255;
        }
        rgba.resize(4*size*size*4);
        leaf=std::make_unique<Texture>(4*size,size,rgba);
    }
};

// Batches are shared with the surrounding forest tile. Every leaf grows
// from a twig sample, with a folded midrib and a free, wind-driven tip.
template<class Batch>
struct Birch {
    Batch &wood,&green;
    Sampler rand;
    Vec3 up{0,1,0};
    static Vec3 radial(float a) { return {std::sin(a),0,std::cos(a)}; }

    // Use the same polyline for attachments as the centre of each
    // rendered ring. Sampling the analytical curve can leave visible gaps
    // between thin twigs and their parent when the segment count is low.
    template<class Curve>
    static Vec3 attach(Curve point,int steps,float t) {
        float s=t*steps;
        int i=std::min(int(s),steps-1);
        Vec3 p=point(float(i)/steps);
        return p+(point(float(i+1)/steps)-p)*(s-i);
    }

    template<class Curve>
    void taper(Curve point,float radius,int steps,int sides,float v0) {
        Vec3 across{};
        float v=v0;
        for(int j=0;j<=steps;j++) {
            float t=float(j)/steps;
            Vec3 p=point(t);
            Vec3 tangent=(point(std::min(1.f,t+.01f))-point(std::max(0.f,t-.01f))).unit();
            if(j==0) across=std::abs(tangent.x)>.8f?Vec3{0,0,1}:Vec3{1,0,0};
            else {
                Vec3 delta=p-point(float(j-1)/steps);
                v+=std::sqrt(delta.dot(delta))*.68f;
            }
            Vec3 side=tangent.cross(across).unit();
            across=side.cross(tangent);
            float r=radius*(1-.955f*t+.36f*std::exp(-t*26));
            for(int i=0;i<=sides;i++) {
                float u=float(i)/sides,a=6.2831853f*u;
                Vec3 n=across*std::cos(a)+side*std::sin(a);
                float ridge=1+.064f*std::sin(5*a+v)+.041f*std::sin(3*a+v0);
                unsigned k=wood.vertices.size();
                wood.vertices.push_back({p+n*(r*ridge),n,u*std::min(1.f,9.f*radius),v});
                if(i && j) wood.quad(k-sides-2,k-sides-1,k-1,k);
            }
        }
    }

    void blade(Vec3 root,Vec3 dir,float l,int type) {
        Vec3 side=up.cross(dir).unit();
        Vec3 normal=dir.cross(side);
        float tilt=rand.between(-.82f,.82f);
        side=(side+normal*tilt).unit();
        normal=dir.cross(side);
        float width=l*rand.between(.29f,.42f);
        // Two folded halves. UV.y is also the wind weight at this vertex.
        unsigned k=green.vertices.size();
        auto vertex=[&](float t,float x,float arch) {
            Vec3 p=root+dir*(l*t)+side*(x*width)+normal*(l*arch);
            Vec3 n=(normal+side*(x*.43f)+dir*(t*.68f-.28f)).unit();
            green.vertices.push_back({p,n,(type+.5f+.46f*x)*.25f,t});
        };
        vertex(0,0,0);
        vertex(.35f,-1,.012f); vertex(.4f,0,.112f); vertex(.35f,1,.012f);
        vertex(.7f,-.65f,-.024f); vertex(.71f,0,.057f); vertex(.7f,.65f,-.024f);
        vertex(1,0,-.099f);
        green.indices.insert(green.indices.end(),{k,k+2,k+1,k,k+3,k+2,
            k+4,k+5,k+7,k+5,k+6,k+7});
        green.quad(k+1,k+2,k+4,k+5); green.quad(k+2,k+3,k+5,k+6);
    }

    template<class Shade>
    void grow(Vec3 base,float h,float r,Shade shade) {
        float a=rand()*6.28f;
        Vec3 bend=radial(a),cross=radial(a+1.57f);
        float lean=rand.between(.06f,.19f);
        auto trunk=[&](float t) {
            return base+up*((h+.16f)*t-.16f)+
                bend*(h*t*t*lean)+cross*(h*.032f*t*std::sin(8*t+a));
        };
        constexpr int trunkSteps=18,branchSteps=5,twigSteps=3;
        taper(trunk,r,trunkSteps,12,rand());
        float start=rand.between(.24f,.43f);
        int count=int(10+h);
        for(int j=0;j<count;j++) {
            float f=float(j)/count;
            float t=start+(1-start)*f;
            Vec3 p=attach(trunk,trunkSteps,t);
            a+=rand.between(1.87f,2.88f);
            Vec3 out=radial(a),side=radial(a+1.57f);
            float length=h*rand.between(.18f,.31f)*std::sqrt(1-f);
            float rise=rand.between(.32f,.92f);
            auto branch=[&](float u) {
                return p+out*(length*u)+up*(length*u*(rise+.18f*std::sin(u*4)))+
                       side*(length*.083f*std::sin(u*6));
            };
            taper(branch,r*(.24f-.13f*f),branchSteps,5,rand());
            for(int i=0;i<6;i++) {
                Vec3 from=attach(branch,branchSteps,.26f+.144f*i);
                float sign=i%2==0?1.f:-1.f;
                Vec3 forward=(out*rand.between(.23f,1.1f)+side*sign).unit();
                float span=rand.between(.18f,.39f)*std::min(1.6f,.37f+length);
                float sag=rand.between(.26f,1.14f);
                auto twig=[&](float u) {
                    return from+(forward+up*(.37f-sag*u))*(span*u);
                };
                taper(twig,.0041f,twigSteps,3,rand());
                shade(twig(.64f),span*.72f);
                int type=int(rand()*4);
                for(int l=1;l<=8;l++) {
                    Vec3 anchor=attach(twig,twigSteps,.125f*l);
                    float pitch=rand.between(-.56f,.31f)-sag*.41f;
                    Vec3 axis=(forward*.65f+up*pitch+out*(l%2?1.f:-1.f)).unit();
                    blade(anchor,axis,rand.between(.071f,.144f),type);
                }
            }
        }
    }
};
}
