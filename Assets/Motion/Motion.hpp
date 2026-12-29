#pragma once
#include <atlas/animation/MotionClip.hpp>

namespace trail {
struct Motion {
    static constexpr float walk[]={
#include "Walk.inc"
    };
    static constexpr float run[]={
#include "Run.inc"
    };
    using Clip=atlas::MotionClip<18>;
    static Clip::Sample blend(float phase,float speed) {
        return Clip::blend(walk,run,phase,speed);
    }
};
}
