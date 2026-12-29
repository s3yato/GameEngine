#pragma once
#include <atlas/render/SurfaceBVH.hpp>
#include <array>
#include <cmath>
#include <map>

namespace atlas {
// Sparse rest-space field shared by a head of hair. An isotropic kernel
// keeps the two sides of each thin card equally exposed.
class HairField {
    const SurfaceBVH& cards;
    using Key=std::array<int,3>;
    std::map<Key,float> cache;
    static constexpr float step=.009f, reach=.044f;
    float corner(Key index) {
        auto [it,inserted]=cache.try_emplace(index,1.f);
        if(!inserted) return it->second;
        static const auto rays=[] {
            std::array<Vec3,24> directions;
            for(size_t i=0;i<directions.size();++i) {
                float y=1.f-2.f*(i+.5f)/directions.size(),r=std::sqrt(1-y*y);
                float angle=i*2.39996323f;
                directions[i]={r*std::cos(angle),y,r*std::sin(angle)};
            }
            return directions;
        }();
        Vec3 x{index[0]*step,index[1]*step,index[2]*step};
        float blocked=0;
        for(auto ray:rays) {
            float weight=1-cards.trace(x,ray,reach)/reach;
            blocked+=weight*weight;
        }
        return it->second=1-blocked/rays.size();
    }
public:
    explicit HairField(const SurfaceBVH& mesh):cards(mesh) {}
    float sample(Vec3 p) {
        p=p*(1.f/step);
        int x=int(std::floor(p.x)),y=int(std::floor(p.y)),z=int(std::floor(p.z));
        float a=p.x-x,b=p.y-y,c=p.z-z,access=0;
        for(int i=0;i<8;i++) {
            float w=((i&1)?a:1-a)*((i&2)?b:1-b)*((i&4)?c:1-c);
            access+=w*corner({x+(i&1),y+((i>>1)&1),z+(i>>2)});
        }
        return access;
    }
};
}
