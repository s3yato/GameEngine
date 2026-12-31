#pragma once
#include <atlas/physics/PhysicsProps.hpp>
namespace atlas {
// Reuse one lathed can mesh. A low-resolution convex hull lets the can tip and roll.
class StreetProps {
    std::shared_ptr<PhysicsWorld> world;
    std::vector<Vec3> hull;
    std::unique_ptr<Mesh3D> can;
    PhysicsProps props;
    std::vector<JointHandle> nails;
    void crate(Vec3 p) {
        Material3D timber{{.43f,.208f,.081f},0,.78f};
        auto panel=[&](Vec3 offset,Vec3 size) {
            auto id=world->partBox(p+offset,size,{materials::wood});
            return props.attachBox(id,timber);
        };
        auto floor=panel({0,-.242f,0},{.60f,.016f,.52f});
        auto board=[&](Vec3 offset,Vec3 size,Vec3 anchor) {
            auto id=panel(offset,size);
            nails.push_back(world->fasten(floor,id,p+anchor,{.strength={2400,290,.18f}}));
        };
        for(float sign:{-1.f,1.f}) {
            board({sign*.292f,0,0},{.016f,.466f,.52f},{sign*.292f,-.234f,0});
            board({0,0,sign*.252f},{.566f,.466f,.016f},{0,-.234f,sign*.252f});
        }
        board({0,.242f,0},{.60f,.016f,.52f},{0,.234f,0});
    }
public:
    explicit StreetProps(std::shared_ptr<PhysicsWorld> w):world(w),props(w,3000000) {
        std::vector<Vertex3D> v;
        std::vector<unsigned> idx;
        for(auto [r,y]:{std::pair{.031f,-.076f},{.04f,-.066f},{.04f,.057f},{.033f,.07f},{.033f,.076f}}) {
            unsigned base=v.size();
            for(unsigned k=0;k<16;k++) {
                float a=k*.39269908f;
                Vec3 n{cosf(a),0,sinf(a)},p=n*r+Vec3{0,y,0};
                v.push_back({p,n});
                hull.push_back(p);
                unsigned i=base+k,j=base+(k+1)%16;
                if(base) idx.insert(idx.end(),{i-16,i,j,j,j-16,i-16});
            }
        }
        for(unsigned k=1;k<15;k++) idx.insert(idx.end(),{0u,k,k+1,64u,65+k,64+k});
        can=std::make_unique<Mesh3D>(v,idx);
    }
    void stack(Vec3 base) {
        for(int i=0;i<3;i++) {
            Vec3 p=base+Vec3{(i==2?0.f:i?.31f:-.31f),i==2?.758f:.255f,0};
            crate(p);
        }
        for(int i=0;i<6;i++) {
            auto p=base+Vec3{(i-2.5f)*.16f,.08f,.48f};
            props.attach(world->convex(p,hull,{.mass=.32f,.friction=.44f,.continuous=true}),*can,
                {i%2?Vec3{.63f,.049f,.03f}:Vec3{.14f,.37f,.54f},.7f,.28f});
        }
    }
    void clear(){nails.clear();props.clear();broken=0;}
    unsigned broken=0;
    void resolve(){
        std::erase_if(nails,[&](JointHandle h){
            if(!world->hasJoint(h)) return true;
            if(world->load(h).attached) return false;
            ++broken;
            return true;
        });
    }
    void submit(Scene3D& s){resolve();props.limit(144);props.submit(s);}
};
}
