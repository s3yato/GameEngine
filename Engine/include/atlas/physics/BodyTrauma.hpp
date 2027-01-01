#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <string_view>

namespace atlas {
// Gameplay response curves, not clinical thresholds. One sample per impact.
enum class Region { Head, Chest, Abdomen, LeftArm, RightArm, LeftLeg, RightLeg };
inline Region bodyRegion(std::string_view bone) {
    if(bone=="Head" || bone=="Neck") return Region::Head;
    if(bone=="Hips" || bone=="Spine") return Region::Abdomen;
    bool left=bone.starts_with("Left");
    if(left || bone.starts_with("Right")) {
        if(bone.find("Leg")!=bone.npos || bone.find("Foot")!=bone.npos)
            return left?Region::LeftLeg:Region::RightLeg;
        return left?Region::LeftArm:Region::RightArm;
    }
    return Region::Chest;
}
struct TraumaSettings {
    std::array<float,7> onsetJ{13,55,50,12,12,30,30};
    std::array<float,7> scaleJ{75,290,240,92,92,175,175};
    float recoveryPerSecond=.017f;
};
class BodyTrauma {
    TraumaSettings settings;
    std::array<float,7> injury{};
    float shock=0,stun=0;
public:
    explicit BodyTrauma(TraumaSettings s={}):settings(s) {
        for(int i=0;i<7;i++)
            if(!(s.scaleJ[i]>0 && s.onsetJ[i]>=0 && s.recoveryPerSecond>=0 &&
                std::isfinite(s.scaleJ[i]+s.onsetJ[i]+s.recoveryPerSecond)))
                throw std::invalid_argument("Invalid trauma curve");
    }
    float severity(Region part) const {return injury.at(size_t(part));}
    float pain() const {return std::max(shock,.55f * *std::max_element(injury.begin(),injury.end()));}
    bool canStand() const {return stun<=0;}
    void reset(){injury={};shock=stun=0;}
    bool hit(Region part,float joules) {
        if(!(joules>=0 && std::isfinite(joules))) throw std::invalid_argument("Invalid impact");
        auto i=size_t(part);
        float dose=(joules-settings.onsetJ.at(i))/settings.scaleJ[i];
        if(dose<=0) return false;
        float response=-std::expm1(-dose);
        injury[i]+=(1-injury[i])*response;
        shock=std::max(shock,response);
        bool down=response>=(part==Region::Head?.46f:
            part==Region::LeftArm || part==Region::RightArm?.94f:.72f);
        if(down) stun=std::max(stun,.45f+2.6f*response);
        return down;
    }
    void advance(float dt) {
        if(!(dt>=0 && std::isfinite(dt))) throw std::invalid_argument("Invalid trauma time");
        for(auto& x:injury) x=std::max(0.f,x-dt*settings.recoveryPerSecond);
        shock*=std::exp(-dt*2.7f);
        stun=std::max(0.f,stun-dt);
    }
    float mobility() const {
        return (1-.68f*std::max(severity(Region::LeftLeg),severity(Region::RightLeg)))*
            (1-.25f*severity(Region::Abdomen))*(1-.18f*severity(Region::Chest));
    }
};
}
