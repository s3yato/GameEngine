#pragma once
#include <atlas/render/Rig.hpp>
#include <atlas/Math/TwoBone.hpp>
#include <algorithm>
#include <string>

namespace atlas {
struct Stride {
    using M=Matrix4;
    struct Foot {
        bool locked=false;
        Vec3 anchor{},hip{},target{};
        float heading=0,lastPhase=0,flex=0;
        M orientation;
        struct Placement { Vec3 point; float roll=0,lift=0,flex=0,angle=0; };
        Placement last{},stop{};
        bool supporting=true;
    } feet[2];
    float previousWalk=0,stopTime=-1,previousYaw=0,turnStep=0;
    bool initialized=false;
    int firstStep=0;
    Vec3 previousPos{};
    static float smooth(float u) {
        u=std::clamp(u,0.f,1.f);
        return u*u*(3-2*u);
    }
    static float lengthAt(float run) { return 1.53f+.91f*run; }
    static float support(float run) { return .59f-.245f*run; }
    template<class Skeleton,class Ground>
    float apply(const Skeleton& rig,Pose& pose,Vec3 center,Vec3 position,float yaw,float phase,
                float walk,float run,float air,float vertical,float compression,Ground floor,bool jumpingLeft=true) {
        constexpr float degrees=57.29578f;
        auto& joints=pose.joints;
        auto pelvis=joints.at("Hips");
        Vec3 pivot=rig.bindPosition("Hips");
        auto basis=M::rotationY(yaw*degrees);
        float stance=support(run);
        float stride=lengthAt(run);
        float beat=phase*12.56637f;
        // Lowest pelvis follows load acceptance, highest at mid-stance
        // when walking and in flight when running.
        float y=floor(position.x,position.z)+.018f-compression+
            walk*std::lerp(-.025f-.024f*cosf(beat-.35f),-.064f-.056f*cosf(beat-1.95f),run);
        float limit=y;
        // On braking finish the free step first, then bring the planted
        // foot alongside. Snapshot the last contact in world coordinates.
        Vec3 travel=position-previousPos;
        bool reset=!initialized || air>0 || pose.dt>.12f || travel.dot(travel)>.16f;
        float turn=atan2f(sinf(yaw-previousYaw),cosf(yaw-previousYaw));
        float rate=fabsf(turn)/std::max(.001f,pose.dt);
        float pivoting=smooth((rate-1.6f)/6)*(1-smooth(walk));
        turnStep=reset?0.f:std::lerp(turnStep,pivoting,1-expf(-std::max(0.f,pose.dt)*23));
        previousYaw=yaw;
        initialized=true;
        if(reset || walk>previousWalk+.01f)
            stopTime=-1;
        else if(stopTime<0 && previousWalk>.55f && walk<previousWalk-.015f && walk<.995f) {
            stopTime=0;
            firstStep=feet[0].last.lift>feet[1].last.lift ||
                (feet[0].last.lift==feet[1].last.lift && feet[0].last.roll>feet[1].last.roll)?0:1;
            for(auto& foot:feet) foot.stop=foot.last;
        }
        if(stopTime>=0) {
            stopTime+=std::max(0.f,pose.dt);
            if(stopTime>.52f) stopTime=-1;
        }
        previousPos=position;
        previousWalk=walk;
        for(int i=0;i<2;i++) {
            auto& f=feet[i];
            float side=i?-1.f:1.f;
            std::string name=i?"Right":"Left";
            Vec3 hip=rig.bindPosition(name+"UpLeg"),ankle=rig.bindPosition(name+"Foot");
            Vec3 knee=rig.bindPosition(name+"Leg");
            f.hip=pivot+rotateVector(pelvis,hip-pivot);
            float t=fmodf(phase+i*.5f,1.f);
            float contact=std::min(t/stance,1.f);
            float u=std::max(0.f,(t-stance)/(1-stance));
            float arc=sinf(u*3.141593f);
            float reach=stride*stance*(.44f-.032f*run);
            // Recover the trailing leg promptly after push-off. Keep position
            // and velocity continuous at both ends of the swing.
            float recovery=2.f*(1-stance)*u*u*powf(1-u,4);
            float z=walk*(reach+stride*(smooth(u)+recovery-t));
            float lane=side*std::lerp(.117f,.074f-.026f*run,walk);
            Vec3 flat=position+rotateVector(basis,{lane,0,z});
            // Preserve a plant through modest steering. Release smoothly
            // during toe-off, turns, braking or a discontinuity in position.
            if(reset || t<f.lastPhase || air>.1f || walk<.35f) f.locked=false;
            f.lastPhase=t;
            if(!f.locked && t<stance && walk>.35f && air<.1f) {
                f.anchor=flat; f.heading=yaw; f.locked=true;
            }
            float heading=0;
            if(f.locked) {
                Vec3 error=f.anchor-flat;
                float angle=atan2f(sinf(f.heading-yaw),cosf(f.heading-yaw));
                float amount=(1-smooth(u*3))*smooth((walk-.35f)/.5f)
                    *(1-smooth((hypotf(error.x,error.z)-.04f)/.14f))*(1-smooth((fabsf(angle)-.18f)/.54f));
                flat=flat+error*amount;
                heading=angle*degrees*amount;
                if(u>.34f) f.locked=false;
            }
            float heel=-14.f+11*run, toe=51+12*run;
            float roll=walk*(t<=stance ? heel*(1-smooth(contact/.24f))+toe*smooth((contact-.53f)/.47f)
                : std::lerp(toe,heel,smooth((u-.14f)/.72f))+(9+17*run)*sinf(std::min(1.f,u*2)*3.141593f));
            f.flex=std::max(roll,0.f)*(1-smooth(u*4))*(1-air);
            float lift=walk*(.073f+.184f*run)*arc*arc*(1+(.58f+.4f*run)*cosf(u*3.141593f));
            heading+=side*(6-3*walk);
            f.supporting=walk<.1f || t<stance;
            // Turn on the supporting foot while the other clears the
            // ground. Ease the pivot into the normal swing on departure.
            if(turnStep>.001f && stopTime<0) {
                if(t>=stance) {
                    lift+=.064f*turnStep;
                    heading+=std::clamp(turn*45.f,-12.f,12.f)*turnStep;
                    f.supporting=false;
                } else {
                    Vec3 diff=f.last.point-flat;
                    float hold=turnStep*(1-smooth((hypotf(diff.x,diff.z)-.04f)/.075f));
                    flat=flat+diff*hold;
                    heading=std::lerp(heading,std::clamp(f.last.angle-turn*degrees,-23.f,23.f),hold);
                }
            }
            if(stopTime>=0) {
                f.locked=false;
                float progress=std::clamp((stopTime-(i==firstStep?0.f:.25f))/.25f,0.f,1.f);
                float blend=smooth(progress);
                Vec3 dest=position+rotateVector(basis,{side*.117f,0,0});
                Vec3 delta=dest-f.stop.point;
                flat=f.stop.point+delta*blend;
                float clearance=std::min(.081f,hypotf(delta.x,delta.z)*.23f);
                lift=f.stop.lift*(1-blend)+clearance*sinf(progress*3.141593f);
                roll=f.stop.roll*(1-blend);
                f.flex=f.stop.flex*(1-blend);
                heading=std::lerp(f.stop.angle,side*6,blend);
                f.supporting=lift<.004f;
            }
            f.last={flat,roll,lift,f.flex,heading};
            auto facing=M::rotationY(heading);
            Vec3 forward=rotateVector(basis*facing,{0,0,1});
            Vec3 lateral=rotateVector(basis*facing,{1,0,0});
            auto sample=[&](float x,float z) {
                auto p=flat+forward*z+lateral*x;
                return floor(p.x,p.z);
            };
            float tilt=std::clamp(-degrees*atan2f(sample(0,.18f)-sample(0,-.07f),.25f),-22.f,22.f);
            float bank=std::clamp(degrees*atan2f(sample(.055f,.05f)-sample(-.055f,.05f),.11f),-13.f,13.f);
            f.orientation=facing*M::rotationZ(bank)*M::rotationX(tilt+roll);
            // Rock around the heel at impact and the metatarsal heads at push-off.
            float fulcrum=roll>0?.137f:-.055f;
            Vec3 shoe{side*.19f,-.019f,fulcrum};
            Vec3 groundPoint=flat+rotateVector(basis*facing*M::rotationZ(bank)*M::rotationX(tilt),
                {shoe.x-ankle.x,0,fulcrum-ankle.z});
            groundPoint.y=floor(groundPoint.x,groundPoint.z);
            f.target=rotateVector(inverseRotation(basis),groundPoint-Vec3{center.x,0,center.z})
                    -rotateVector(f.orientation,shoe-ankle);
            f.target.y+=lift;
            // Keep the entire tread above convex ground, including the flexed toe.
            for(float q:{-.055f,.06f,.137f,.218f}) for(float x:{-.042f,.042f}) {
                Vec3 local{side*.19f+x,-.019f,q};
                Vec3 ball{side*.19f,-.019f,.137f};
                if(q>.137f) local=ball+rotateVector(M::rotationX(-f.flex),local-ball);
                Vec3 at=rotateVector(basis,f.target+rotateVector(f.orientation,local-ankle));
                f.target.y+=std::max(0.f,floor(center.x+at.x,center.z+at.z)-at.y);
            }
            Vec3 offset=f.target-f.hip;
            auto length=[](Vec3 v){return sqrtf(v.dot(v));};
            float maximum=length(knee-hip)+length(ankle-knee)-.002f;
            float ceiling=offset.y+sqrtf(std::max(.01f,maximum*maximum-offset.x*offset.x-offset.z*offset.z));
            // In swing the knee can lift rather than pulling the pelvis down.
            float extra=std::max(0.f,y-ceiling)*smooth(u*8)*smooth((1-u)*7);
            f.target.y+=extra;
            ceiling+=extra;
            // Smooth the switch between supporting legs without exceeding either reach.
            float overlap=std::max(0.f,.021f-fabsf(limit-ceiling));
            limit=std::min(limit,ceiling)-overlap*overlap/.084f;
        }
        float altitude=std::max(0.f,position.y-floor(position.x,position.z));
        y=std::lerp(limit,position.y-altitude-.06f,air);
        for(int i=0;i<2;i++) {
            auto& f=feet[i];
            float side=i?-1.f:1.f;
            std::string name=i?"Right":"Left";
            Vec3 first=rig.bindPosition(name+"UpLeg"),mid=rig.bindPosition(name+"Leg"),last=rig.bindPosition(name+"Foot");
            Vec3 target=f.target-Vec3{0,y,0};
            float tuck=smooth((vertical+4.1f)/3.7f);
            float rise=smooth(vertical/4.f);
            bool lead=(i==0)==jumpingLeft;
            Vec3 flight{side*.115f,.135f+tuck*(lead?.29f:.19f)-.09f*rise,
                        lead?.16f+.095f*tuck:-.09f-.24f*tuck};
            target=target*(1-air)+flight*air;
            auto solution=TwoBone::solve(f.hip,mid-first,last-mid,target,{side*.095f,0,1});
            joints[name+"UpLeg"]=inverseRotation(pelvis)*solution.upper;
            joints[name+"Leg"]=inverseRotation(solution.upper)*solution.lower;
            joints[name+"Foot"]=inverseRotation(solution.lower)*f.orientation*M::rotationX(air*((lead?12:34)*tuck-atan2f(f.orientation.at(2,1),f.orientation.at(1,1))*degrees));
            // Move the anatomical toe pivot down to the loaded sole.
            joints[name+"ToeBase"]=M::translation(0,-.027f,0)*M::rotationX(-f.flex)*M::translation(0,.027f,0);
        }
        return y+altitude;
    }
};
}
