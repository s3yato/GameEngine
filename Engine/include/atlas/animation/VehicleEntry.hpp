#pragma once
#include <atlas/render/Rig.hpp>
#include <atlas/Math/TwoBone.hpp>
#include <algorithm>
#include <cmath>
#include <optional>
namespace atlas {
// Local vehicle forward is -Z. IK targets use the live body transform.
struct VehicleEntry {
    float t=0,side=-1,startYaw=0;
    Vec3 start{};
    bool exiting=false,hasDoor=true;
    float approachTime() const {
        auto d=outside()-start;
        return std::max(.39f,sqrtf(d.dot(d))/1.65f);
    }
    void advance(float dt) {
        if(exiting) {t=std::max(0.f,t-dt/1.82f);return;}
        if(t<.23f) {
            float duration=approachTime();
            float advance=std::min(dt,(.23f-t)*duration/.23f);
            t+=advance*.23f/duration;
            dt-=advance;
        }
        t=std::min(1.f,t+dt*.77f/1.36f);
    }
    Matrix4 car=Matrix4::identity();
    static float ease(float a,float b,float x) {
        float u=std::clamp((x-a)/(b-a),0.f,1.f);
        return u*u*(3-2*u);
    }
    float door() const {return hasDoor?68*ease(.14f,.38f,t)*(1-ease(.78f,1,t)):0;}
    Vec3 axis(int k) const {return {car.at(0,k),car.at(1,k),car.at(2,k)};}
    std::optional<float> groundY;
    Vec3 outside() const {
        auto p=axis(3)+axis(0)*(side*1.52f)-axis(1)*.65f+axis(2)*.18f;
        if(groundY) p.y=*groundY;
        return p;
    }
    float lateral() const {
        // Enter through either door, slide across to the steering wheel.
        return .384f*std::lerp(side,-1.f,ease(.68f,.96f,t));
    }
    Vec3 target() const {
        auto a=outside();
        auto p=start+(a-start)*ease(0,.23f,t);
        auto seat=axis(3)+axis(0)*lateral()-axis(1)*.65f-axis(2)*.035f;
        float u=ease(.36f,.79f,t);
        // Sweep the hips behind the front edge of the opening.
        return p+(seat-p)*u+axis(2)*(.134f*std::sin(u*3.141593f));
    }
    float yaw() const {
        auto v=axis(2);
        float d=atan2f(-v.x,-v.z)-startYaw;
        return startYaw+atan2f(sinf(d),cosf(d))*ease(0,.37f,t)+side*1.06f*(ease(.1f,.32f,t)-ease(.35f,.78f,t));
    }
    void apply(const Rig& rig,Pose& pose,Matrix4& model) const {
        using M=Matrix4;
        auto& j=pose.joints;
        float sit=ease(.34f,.72f,t);
        float bend=ease(.23f,.47f,t)*(1-ease(.64f,.87f,t));
        float pull=hasDoor?ease(.10f,.22f,t)*(1-ease(.35f,.48f,t)):0;
        float close=hasDoor?ease(.67f,.81f,t)*(1-ease(.92f,1,t)):0;
        float weight=std::sin(3.141593f*ease(.36f,.75f,t));
        float duck=(exiting?.145f:.113f)*bend;
        auto base=target()-Vec3{0,.415f*sit+duck,0};
        model=M::translation(base.x,base.y,base.z)*M::rotationY(yaw()*57.29578f);
        // Blend into the vehicle bank without introducing shear or a one-frame snap.
        float bank=ease(.42f,.86f,t);
        auto up=(Vec3{0,1,0}*(1-bank)+axis(1)*bank).unit();
        auto right=up.cross({sinf(yaw()),0,cosf(yaw())}).unit();
        auto front=right.cross(up);
        base=base+(Vec3{0,1,0}-axis(1))*(.415f*sit*bank);
        int column=0;
        for(auto v:{right,up,front,base}) {
            model.at(0,column)=v.x; model.at(1,column)=v.y; model.at(2,column)=v.z;
            ++column;
        }
        auto local=[&](Vec3 p) {
            Vec3 origin{model.at(0,3),model.at(1,3),model.at(2,3)};
            return rotateVector(inverseRotation(model),p-origin);
        };
        auto inCar=[&](Vec3 p){return local(axis(3)+rotateVector(car,p));};
        j["Hips"]=M::identity();
        j["Spine"]=M::rotationX(22*bend-5*sit)*M::rotationY(-side*24*(pull+close))
            *M::rotationZ(side*13*weight);
        j["Spine1"]=M::rotationX(9*bend);
        j["Spine2"]=M::rotationY(side*(exiting?16.f:7.f)*bend);
        j["Neck"]=M::rotationX(16*bend);
        j["Head"]=M::rotationY(-side*(17*pull+23*close))*M::rotationX(9*weight);
        auto pivot=[&](std::string name) {
            auto p=rig.bindPosition(name);
            return M::translation(p.x,p.y,p.z)*j.at(name)*M::translation(-p.x,-p.y,-p.z);
        };
        auto torso=pivot("Spine")*pivot("Spine1")*pivot("Spine2");
        for(float sign:{-1.f,1.f}) {
            std::string name=sign>0?"Left":"Right";
            bool inner=sign==side;
            float lift=inner?ease(.32f,.58f,t):ease(.55f,.81f,t);
            float step=std::sin(3.141593f*lift);
            Vec3 hip=rig.bindPosition(name+"UpLeg"),knee=rig.bindPosition(name+"Leg");
            Vec3 ankle=rig.bindPosition(name+"Foot");
            Vec3 planted{sign*.126f,.087f,0};
            if(t<.23f) {
                auto path=outside()-start;
                float length=sqrtf(path.dot(path));
                float phase=6.283185f*length*ease(0,.23f,t)/1.18f;
                float walk=std::min(1.f,length*3)*std::sin(3.141593f*t/.23f);
                planted=planted+rotateVector(inverseRotation(model),path)*(
                    sign*.21f*cosf(phase)*walk/std::max(.01f,length));
                planted.y+=.098f*walk*std::max(0.f,sign*sinf(phase));
            }
            auto stance=outside()-axis(0)*(sign*.12f)+Vec3{0,.085f,0};
            stance.y=outside().y+.085f;
            planted=planted+(local(stance)-planted)*ease(.16f,.29f,t);
            auto pedal=inCar({lateral()-sign*.117f,-.266f,-.556f});
            Vec3 foot=planted+(pedal-planted)*lift+Vec3{0,.184f*step,.06f*step};
            auto legs=TwoBone::solve(hip,knee-hip,ankle-knee,foot,{sign*(.095f+.21f*step),.35f,1});
            j[name+"UpLeg"]=legs.upper;
            j[name+"Leg"]=inverseRotation(legs.upper)*legs.lower;
            j[name+"Foot"]=inverseRotation(legs.lower)*M::rotationX(13*lift-11*step);
            j[name+"ToeBase"]=M::identity();

            j[name+"Shoulder"]=M::identity();
            auto shoulder=rig.bindPosition(name+"Arm"),elbow=rig.bindPosition(name+"ForeArm");
            auto wrist=rig.bindPosition(name+"Hand");
            auto root=rotateVector(torso,shoulder)+Vec3{torso.at(0,3),torso.at(1,3),torso.at(2,3)};
            auto hand=root+Vec3{sign*.102f,-.528f,.107f};
            float drive=ease(.46f,inner?.78f:1.f,t);
            auto rim=inCar({-.384f-sign*.154f,.272f,-.505f});
            hand=hand+(rim-hand)*drive;
            if(inner) {
                float support=ease(.39f,.50f,t)*(1-ease(.57f,.74f,t));
                auto brace=inCar({side*.64f,exiting?.02f:-.06f,.09f});
                hand=hand+(brace-hand)*support;
            }
            float grip=inner?pull:close;
            Vec3 hinge{side*.89f,0,-.94f};
            auto handle=inCar(hinge+rotateVector(M::rotationY(side*door()),
                {side*(inner?.035f:-.095f),inner?.124f:.068f,inner?.91f:.65f}));
            hand=hand+(handle-hand)*grip;
            auto arms=TwoBone::solve(root,elbow-shoulder,wrist-elbow,hand,{sign*.57f,-1,-.38f},9,136);
            j[name+"Arm"]=inverseRotation(torso)*arms.upper;
            j[name+"ForeArm"]=inverseRotation(arms.upper)*arms.lower;
            j[name+"Hand"]=M::rotationY(-sign*12*drive)*M::rotationX(-14*grip);
        }
    }
};
}
