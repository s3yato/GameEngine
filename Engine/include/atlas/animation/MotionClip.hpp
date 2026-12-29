#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <stdexcept>

namespace atlas {
// Cyclic, uniformly sampled scalar channels. Flatten the data frame first.
// For rotation channels use continuous, unwrapped angles.
template<std::size_t Channels>
struct MotionClip {
    static_assert(Channels>0);
    using Sample=std::array<float,Channels>;
    template<std::size_t N>
    static Sample sample(const float (&clip)[N],float phase) {
        static_assert(N>=Channels && N%Channels==0);
        if(!std::isfinite(phase)) throw std::invalid_argument("Invalid motion phase");
        constexpr std::size_t count=N/Channels;
        float t=(phase-std::floor(phase))*count;
        std::size_t i=std::size_t(t)%count;
        Sample values;
        float u=t-std::floor(t);
        for(std::size_t k=0;k<Channels;k++) {
            auto at=[&](std::size_t j){return clip[Channels*(j%count)+k];};
            float a=at(i+count-1),b=at(i),c=at(i+1),d=at(i+2);
            values[k]=b+.5f*u*(c-a+u*(2*a-5*b+4*c-d+u*(3*(b-c)+d-a)));
        }
        return values;
    }
    template<std::size_t N,std::size_t M>
    static Sample blend(const float (&from)[N],const float (&to)[M],float phase,float weight) {
        auto a=sample(from,phase),b=sample(to,phase);
        for(std::size_t i=0;i<Channels;i++) a[i]=std::lerp(a[i],b[i],std::clamp(weight,0.f,1.f));
        return a;
    }
};
}
