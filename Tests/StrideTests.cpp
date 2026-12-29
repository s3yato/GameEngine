#include <atlas/animation/Stride.hpp>
#include "../Assets/Motion/Motion.hpp"
#include <iostream>

using namespace atlas;
using namespace trail;
struct Skeleton {
    Vec3 bindPosition(const std::string& n) const {
        float side=n.starts_with("Left")?1.f:-1.f;
        if(n=="Hips") return {.0034f,.971f,.0211f};
        if(n.ends_with("UpLeg")) return {side*.1053f,.9284f,.015f};
        if(n.ends_with("Leg")) return {side*.1507f,.5135f,.0478f};
        return {side*.1914f,.0715f,.019f};
    }
};
float length(Vec3 v) { return sqrtf(v.dot(v)); }
int main() {
    Vec3 a{0,-.42f,0},b{0,-.44f,0};
    for(Vec3 goal:{Vec3{},Vec3{0,-2,0},Vec3{0,-.6f,.2f},Vec3{0,0,.7f}}) {
        auto result=TwoBone::solve({},a,b,goal,{0,0,1});
        if(!(length(result.hinge-rotateVector(result.upper,a))<.00001f &&
             length(result.end-result.hinge-rotateVector(result.lower,b))<.00001f &&
             length(result.end)<.86f)) throw std::runtime_error("IK length or orientation");
    }
    Skeleton rig;
    for(float slope:{0.f,.12f,-.12f}) for(float run:{0.f,.5f,1.f}) {
        Stride gait;
        float slide=0,error=0,jerk=0,prevHeight=0,lowest=1;
        Vec3 anchor[2];
        bool held[2]{};
        for(int frame=0;frame<240;frame++) {
            float phase=frame/240.f,z=phase*Stride::lengthAt(run);
            auto sample=Motion::blend(phase,run);
            Pose pose;
            auto pelvis=Matrix4::rotationY(sample[0])*Matrix4::rotationZ(sample[1]*.64f);
            pose.joints["Hips"]=pelvis;
            Vec3 pos{0,z*slope,z};
            float height=gait.apply(rig,pose,pos,pos,0,phase,1,run,0,0,0,[&](float,float d){return d*slope;});
            if(frame) jerk=std::max(jerk,fabsf(height-prevHeight));
            prevHeight=height;
            for(int i=0;i<2;i++) {
                std::string name=i?"Right":"Left";
                auto upper=pelvis*pose.joints.at(name+"UpLeg");
                auto lower=upper*pose.joints.at(name+"Leg");
                auto foot=lower*pose.joints.at(name+"Foot");
                Vec3 hip=rig.bindPosition(name+"UpLeg"),knee=rig.bindPosition(name+"Leg"),ankle=rig.bindPosition(name+"Foot");
                Vec3 joint=gait.feet[i].hip+rotateVector(upper,knee-hip);
                Vec3 end=joint+rotateVector(lower,ankle-knee)+Vec3{0,height,0};
                float residual=length(end-gait.feet[i].target);
                if(!std::isfinite(residual)) throw std::runtime_error("Invalid joint");
                error=std::max(error,residual);
                float t=fmodf(phase+i*.5f,1.f)/Stride::support(run);
                Vec3 ball=end+rotateVector(foot,Vec3{i?-.19f:.19f,-.019f,.137f}-ankle);
                ball.z+=z;
                lowest=std::min(lowest,ball.y-slope*ball.z);
                bool support=t>.25f && t<.98f;
                if(support && !held[i]) anchor[i]=ball;
                if(support) slide=std::max(slide,length(ball-anchor[i]));
                held[i]=support;
            }
        }
        std::cout<<slope<<" run "<<run<<" slip "<<slide<<" error "<<error
                 <<" max height change "<<jerk<<" clearance "<<lowest<<std::endl;
        if(error>.0001f || lowest<-.002f || slide>.0001f || jerk>.012f)
            throw std::runtime_error("Unstable foot support");
    }

    // Pivot across the yaw wrap in either direction. Keep weight on
    // one foot while the other clears the ground, then settle.
    for(float direction:{-1.f,1.f}) for(float dt:{1.f/30,1.f/60,1.f/120}) {
        Stride gait;
        Pose pose;
        pose.dt=dt;
        pose.joints["Hips"]=Matrix4::identity();
        for(int frame=0;frame*dt<.65f;frame++) {
            float t=frame*dt;
            float angle=direction*(2.9f+9*std::min(t,.15f));
            float yaw=atan2f(sinf(angle),cosf(angle));
            float height=gait.apply(rig,pose,{}, {},yaw,.242f,.04f,0,0,0,0,[](float,float){return 0.f;});
            if(!std::isfinite(height) || !gait.feet[0].supporting)
                throw std::runtime_error("Missing pivot support");
            if(t>=.09f && t<.15f && (gait.feet[1].supporting || gait.feet[1].last.lift<.03f))
                throw std::runtime_error("Missing pivot step");
            if(t>.55f && !gait.feet[1].supporting)
                throw std::runtime_error("Incomplete pivot step");
        }
    }

    // Release movement at twelve different times during a stride. The
    // feet should not both shuffle to neutral while bearing weight.
    for(float dt:{1.f/30,1.f/60,1.f/120}) {
        float sink=0,slide=0,delta=0;
        for(int start=0;start<12;start++) {
            Stride gait;
            float phase=start/12.f,z=0,speed=1.48f,lastHeight=0;
            Vec3 anchor;
            int support=-1;
            for(int frame=0;frame*dt<.8f;frame++) {
                float walk=speed/1.48f;
                auto clip=Motion::blend(phase,0);
                Pose pose;
                pose.dt=dt;
                pose.joints["Hips"]=Matrix4::rotationY(walk*clip[0])*Matrix4::rotationZ(walk*clip[1]*.64f);
                Vec3 pos{0,0,z};
                float y=gait.apply(rig,pose,pos,pos,0,phase,walk,0,0,0,0,[](float,float){return 0.f;});
                if(!std::isfinite(y)) throw std::runtime_error("Invalid braking pose");
                if(frame) delta=std::max(delta,fabsf(y-lastHeight));
                lastHeight=y;
                sink=std::min(sink,y);
                if(gait.stopTime>0 && gait.stopTime<.25f) {
                    int i=1-gait.firstStep;
                    auto point=gait.feet[i].last.point;
                    if(support<0) { support=i; anchor=point; }
                    slide=std::max(slide,length(anchor-point));
                }
                if(frame*dt>.64f) for(auto& foot:gait.feet)
                    if(!foot.supporting || fabsf(foot.last.point.z-z)>.002f) throw std::runtime_error("Incomplete braking step");
                speed*=expf(-11*dt);
                z+=speed*dt;
                phase=fmodf(phase+speed*dt/Stride::lengthAt(0),1.f);
            }
            if(support<0) throw std::runtime_error("Missing brake");
        }
        std::cout<<"Stop "<<1/dt<<" Hz, slip "<<slide<<" lowest "<<sink<<" max displacement "<<delta<<std::endl;
        if(slide>.001f || sink<-.16f || delta>.055f) throw std::runtime_error("Unstable stop");
    }
}
