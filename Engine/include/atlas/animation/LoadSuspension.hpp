#pragma once
#include <atlas/Math/Matrix4.hpp>
#include <atlas/Math/Vec3.hpp>
#include <algorithm>

namespace atlas {
// World-space spring measured relative to a translating socket. Constant
// travel speed leaves no drag. Discontinuous samples reset the integrator.
class LoadSuspension {
    Vec3 last{},velocity{},offset{},rate{};
    float stamp=0,previousDt=0;
    bool valid=false;
public:
    Vec3 sample(Vec3 socket,float time,float frequency=25.f,float damping=.53f,float travel=.028f) {
        float dt=time-stamp;
        if(valid && dt==0) return offset;
        Vec3 delta=socket-last;
        last=socket;
        stamp=time;
        if(!valid || dt<=0 || dt>.15f || delta.dot(delta)>.85f*.85f) {
            offset=rate=velocity={};
            previousDt=0;
            valid=true;
            return offset;
        }
        Vec3 speed=delta*(1.f/dt);
        auto acceleration=previousDt>0?(speed-velocity)*(2.f/(dt+previousDt)):Vec3{};
        velocity=speed;
        previousDt=dt;
        float magnitude=std::sqrt(acceleration.dot(acceleration));
        if(magnitude>35) acceleration=acceleration*(35/magnitude);
        int steps=std::max(1,int(std::ceil(dt*180)));
        float h=dt/steps;
        for(int i=0;i<steps;i++) {
            rate=rate-(acceleration+offset*(frequency*frequency)+rate*(2*damping*frequency))*h;
            offset=offset+rate*h;
            if(float len=std::sqrt(offset.dot(offset));len>travel && len>0) {
                Vec3 n=offset*(1.f/len);
                offset=n*travel;
                rate=rate-n*std::max(0.f,n.dot(rate));
            }
        }
        return offset;
    }
};
}
