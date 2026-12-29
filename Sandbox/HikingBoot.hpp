#pragma once
#include "Forest.hpp"
#include <atlas/Math/TwoBone.hpp>

namespace trail {
struct HikingBoot {
    struct Flexible {
        std::vector<Vertex3D> rest,current;
        Mesh3D mesh;
        float last=0;
        Flexible(Batch b):rest(std::move(b.vertices)),current(rest),mesh(rest,b.indices) {}
        void bend(float angle) {
            if(angle==last) return;
            last=angle;
            Vec3 ball{0,-.019f,.137f};
            for(size_t i=0;i<rest.size();i++) {
                auto p=rest[i];
                float w=std::clamp((p.position.z-.112f)/.05f,0.f,1.f);
                auto m=Matrix4::rotationX(-angle*w*w*(3-2*w));
                current[i].position=ball+rotateVector(m,p.position-ball);
                current[i].normal=rotateVector(m,p.normal);
            }
            mesh.updateVertices(current);
        }
    };
    struct Ring {float y,width,back,front;};
    static Batch sweep(std::initializer_list<Ring> profile) {
        Batch b;
        auto point=[](Ring r,float a) {
            float z=cosf(a),x=sinf(a);
            float radius=powf(x*x*x*x+z*z*z*z,-.14f);
            return Vec3{r.width*x*radius,r.y,(r.front+r.back+(r.front-r.back)*z*radius)*.5f};
        };
        auto r=profile.begin();
        int last=int(profile.size())-1;
        for(int row=0;row<=last;row++) for(int i=0;i<=40;i++) {
            float a=i*.15707963f;
            auto u=point(r[row],a+.01f)-point(r[row],a-.01f);
            auto w=point(r[std::min(row+1,last)],a)-point(r[std::max(row-1,0)],a);
            unsigned k=b.vertices.size();
            b.vertices.push_back({point(r[row],a),row==0 && r[row].width<.001f?Vec3{0,-1,0}:u.cross(w).unit(),i/40.f,float(row)/last});
            if(row && i) b.quad(k-42,k-41,k-1,k);
        }
        return b;
    }
    static void tube(Batch& b,Vec3 p,Vec3 q,float radius) {
        auto u=(q-p).cross({0,1,0}).unit();
        auto v=(q-p).unit().cross(u);
        unsigned base=b.vertices.size();
        for(unsigned i=0;i<8;i++) {
            float a=i*.78539816f;
            Vec3 n=u*cosf(a)+v*sinf(a);
            b.vertices.push_back({p+n*radius,n});
            b.vertices.push_back({q+n*radius,n});
            unsigned k=base+2*i,j=base+2*((i+1)%8);
            b.quad(k,j,k+1,j+1);
        }
    }
    static Batch laces() {
        Batch b;
        Vec3 row[]={{.038f,.085f,.171f},{.036f,.099f,.139f},{.034f,.114f,.110f},
                    {.033f,.132f,.090f},{.035f,.151f,.081f},{.036f,.17f,.079f}};
        for(int i=0;i<5;i++) for(float sign:{-1.f,1.f}) {
            auto a=row[i],c=row[i+1];
            a.x*=sign; c.x*=-sign;
            auto mid=(a+c)*.5f+Vec3{0,.006f,.012f+.003f*sign};
            tube(b,a,mid,.0028f);
            tube(b,mid,c,.0028f);
        }
        return b;
    }
    static Batch tread() {
        Batch b;
        for(int i=0;i<12;i++) for(float side:{-1.f,1.f}) {
            float z=-.051f+i*.023f;
            float width=(i==0 || i==11)?.035f:(i==4 || i==5)?.041f:.053f;
            unsigned k=b.vertices.size();
            for(auto p:{Vec3{.004f*side,0,z-.009f},Vec3{side*width,0,z+.001f},
                        Vec3{side*width,0,z+.016f},Vec3{.004f*side,0,z+.005f}}) {
                for(float y:{-.019f,-.006f}) {
                    auto n=Vec3{p.x-.026f*side,y+.011f,p.z-z}.unit();
                    b.vertices.push_back({p+Vec3{0,y,0},n});
                }
            }
            for(unsigned j=0;j<4;j++) {
                unsigned a=k+j*2,c=k+(j+1)%4*2;
                b.quad(a,c,a+1,c+1);
            }
            b.quad(k,k+2,k+6,k+4);
        }
        return b;
    }
    Flexible upper=sweep({{.015f,.061f,-.063f,.218f},{.053f,.061f,-.06f,.216f},
        {.078f,.059f,-.054f,.202f},{.107f,.056f,-.052f,.130f},{.139f,.052f,-.048f,.088f},
        {.164f,.054f,-.05f,.086f},{.179f,.054f,-.049f,.084f}});
    Flexible collar=sweep({{.151f,.052f,-.048f,.08f},{.159f,.057f,-.055f,.087f},
        {.174f,.058f,-.056f,.087f},{.185f,.052f,-.048f,.079f},{.188f,.044f,-.041f,.066f},
        {.181f,.031f,-.028f,.047f},{.161f,.025f,-.022f,.038f}});
    Flexible sole=sweep({{-.01f,.0001f,.075f,.0751f},{-.01f,.058f,-.061f,.218f},
        {-.006f,.064f,-.067f,.224f},{.012f,.065f,-.069f,.225f},{.016f,.064f,-.067f,.223f},
        {.021f,.064f,-.066f,.222f},{.028f,.061f,-.061f,.217f}});
    Flexible welt=sweep({{.016f,.064f,-.067f,.223f},{.019f,.065f,-.068f,.224f},
        {.023f,.064f,-.067f,.223f},{.026f,.061f,-.062f,.217f}});
    Flexible cord=laces(),lugs=tread();
    void draw(Scene3D& s,Matrix4 m,float angle) {
        for(auto part:{&upper,&sole,&welt,&cord,&lugs}) part->bend(angle);
        Material3D rubber{{.021f,.019f,.017f},0,.76f,{},.5f};
        Material3D pad{{.071f,.054f,.039f},0,.84f};
        pad.cloth=.7f;
        s.objects.push_back({upper.mesh,m,{{.113f,.058f,.031f},0,.51f,{},.65f}});
        s.objects.push_back({collar.mesh,m,pad});
        s.objects.push_back({sole.mesh,m,rubber});
        s.objects.push_back({lugs.mesh,m,{{.037f,.031f,.024f},0,.86f,{},.6f}});
        s.objects.push_back({welt.mesh,m,{{.143f,.09f,.056f},0,.67f}});
        s.objects.push_back({cord.mesh,m,{{.23f,.16f,.093f},0,.79f}});
    }
};
}
