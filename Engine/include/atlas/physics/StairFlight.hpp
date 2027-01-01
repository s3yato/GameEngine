#pragma once
#include <atlas/physics/PhysicsProps.hpp>
#include <algorithm>
#include <vector>

namespace atlas {
// Straight flight ascending along +Z. One collision body per tread, including landing.
class StairFlight {
    Vec3 origin{};
    float width=0,run=0,rise=0,length=0;
    std::vector<BodyHandle> steps;
public:
    void build(PhysicsProps& owner,Vec3 foot,int count=10,float span=2.3f,
               float depth=.31f,float height=.18f,float landing=1.35f) {
        if(count<2 || count>128 || !(span>.6f && depth>.1f && height>0 && landing>0))
            throw std::invalid_argument("Invalid stair dimensions");
        origin=foot; width=span; run=depth; rise=height; length=(count-1)*run+landing;
        steps.clear();
        BodyOptions fixed{.motion=BodyMotion::Static,.friction=.72f,.bounce=.015f};
        for(int i=0;i<count;++i) {
            float h=(i+1)*rise,d=i==count-1?landing:run;
            steps.push_back(owner.box(foot+Vec3{0,h*.5f,i*run+d*.5f},{span,h,d},
                {{.39f,.375f,.34f},0,.83f},fixed));
        }
        for(float side:{-1.f,1.f}) {
            float x=side*(span*.5f-.06f);
            Material3D steel{{.16f,.19f,.2f},.78f,.31f};
            for(int i:{0,(count-1)/2,count-1}) {
                if(i==0 && count==2) continue;
                owner.box(foot+Vec3{x,(i+1)*rise+.44f,(i+.5f)*run},{.056f,.88f,.056f},steel,fixed);
            }
            auto rail=fixed;
            rail.rotationDegrees.x=-std::atan2(rise,run)*57.29578f;
            owner.box(foot+Vec3{x,(count+1)*rise*.5f+.88f,count*run*.5f},
                {.07f,.07f,std::hypot(run,rise)*count},steel,rail);
        }
    }
    int index(BodyHandle id) const {
        auto it=std::find(steps.begin(),steps.end(),id);
        return it==steps.end()?-1:int(it-steps.begin());
    }
    float floor(float x,float z,float base) const {
        float s=z-origin.z;
        if(s<0 || s>=length || std::abs(x-origin.x)>width*.5f) return base;
        return std::max(base,origin.y+rise*std::min(int(steps.size()),1+int(s/run)));
    }
};
}
