#pragma once
#include <atlas/physics/PhysicsWorld.hpp>
#include <atlas/render/Rig.hpp>

namespace atlas {
// Atlas humanoid skeleton. Save each animated bind-to-body offset once on release.
class Ragdoll {
    struct Bone { std::string name; BodyHandle id; Matrix4 offset; };
    PhysicsWorld& world;
    std::vector<Bone> parts;
    static Vec3 point(const Matrix4& m,Vec3 p) {
        auto row=[&](int i){return m.at(i,0)*p.x+m.at(i,1)*p.y+m.at(i,2)*p.z+m.at(i,3);};
        return {row(0),row(1),row(2)};
    }
    static Matrix4 inverse(const Matrix4& m) {
        auto t=Matrix4::identity();
        for(int i=0;i<3;i++) for(int k=0;k<3;k++) t.at(i,k)=m.at(k,i);
        return t*Matrix4::translation(-m.at(0,3),-m.at(1,3),-m.at(2,3));
    }
public:
    explicit Ragdoll(PhysicsWorld& w):world(w) {}
    Ragdoll(const Ragdoll&)=delete;
    ~Ragdoll(){clear();}
    bool active() const {return !parts.empty();}
    float selfPenetration() const {return active()?world.selfPenetration(parts.front().id):0.f;}
    Vec3 center() const {return world.position(parts.front().id);}
    void clear() {
        for(auto& p:parts) if(world.contains(p.id)) world.remove(p.id);
        parts.clear();
    }
    void release(const Rig& rig,const Matrix4& model,Vec3 velocity,Vec3 impulse,std::optional<Vec3> contact={}) {
        clear();
        auto at=[&](std::string bone){return point(model*rig.attachment(bone),rig.bindPosition(bone));};
        BodyHandle struck{};
        Vec3 surface{};
        float best=1e9f;
        auto add=[&](std::string name,Vec3 a,Vec3 b,float r,float mass) {
            // Overlap the end caps across the joint, covering the elbow and
            // knee when folded. Direct neighbours are filtered by the joint.
            auto cap=(b-a).unit()*(r*.54f);
            auto id=world.limb(a-cap,b+cap,r,mass,velocity,active()?parts.front().id:BodyHandle{});
            if(contact) {
                auto axis=b-a;
                auto q=a+axis*std::clamp((*contact-a).dot(axis)/axis.dot(axis),0.f,1.f);
                auto delta=*contact-q;
                float distance=std::sqrt(delta.dot(delta));
                if(distance-r<best) {
                    best=distance-r;
                    struck=id;
                    surface=q+delta*(r/std::max(.0001f,distance));
                }
            }
            parts.push_back({name,id,inverse(world.transform(id))*model*rig.attachment(name)});
            return id;
        };
        Vec3 up{0,1,0},right{model.at(0,0),model.at(1,0),model.at(2,0)};
        auto hips=add("Hips",at("Hips")-up*.085f,at("Spine"),.125f,13);
        auto trunk=add("Spine",at("Spine"),at("Neck"),.157f,23);
        world.joint(hips,trunk,at("Spine"),up,31,26,30);
        auto head=add("Head",at("Neck"),at("Head")+up*.145f,.116f,5);
        world.joint(trunk,head,at("Neck"),up,40,48,30);
        for(std::string side:{"Left","Right"}) {
            auto hip=at(side+"UpLeg"),knee=at(side+"Leg"),ankle=at(side+"Foot");
            auto thigh=add(side+"UpLeg",hip,knee,.092f,7.5f);
            auto shin=add(side+"Leg",knee,ankle,.071f,4);
            world.joint(hips,thigh,hip,knee-hip,70,30,55);
            auto bend=[](Vec3 a,Vec3 b) {
                return 57.29578f*std::acos(std::clamp(a.unit().dot(b.unit()),-1.f,1.f));
            };
            float flex=std::min(112.f,bend(knee-hip,ankle-knee));
            world.hinge(thigh,shin,knee,right,-4-flex,120-flex);
            auto footPose=model*rig.attachment(side+"Foot");
            Vec3 toe{footPose.at(0,2),footPose.at(1,2),footPose.at(2,2)};
            auto foot=add(side+"Foot",ankle-toe*.058f,ankle+toe*.174f,.051f,1);
            world.joint(shin,foot,ankle,toe,26,15,20);
            auto shoulder=at(side+"Arm"),elbow=at(side+"ForeArm"),wrist=at(side+"Hand");
            auto arm=add(side+"Arm",shoulder,elbow,.065f,2.4f);
            auto fore=add(side+"ForeArm",elbow,wrist,.054f,1.35f);
            auto hand=add(side+"Hand",wrist,wrist+(wrist-elbow)*.54f,.049f,.45f);
            world.joint(fore,hand,wrist,wrist-elbow,35,28,30);
            world.joint(trunk,arm,shoulder,elbow-shoulder,95,52,80);
            float curl=std::min(120.f,bend(elbow-shoulder,wrist-elbow));
            world.hinge(arm,fore,elbow,right,-128+curl,6+curl);
        }
        if(struck.value) {
            // Spread the remainder through the pelvis and spine to bound small limb speed.
            float fraction=struck==hips || struck==trunk?.55f:.11f;
            world.impulse(struck,impulse*fraction,surface);
            world.impulse(hips,impulse*((1-fraction)*.57f));
            world.impulse(trunk,impulse*((1-fraction)*.43f));
        } else world.impulse(trunk,impulse,at("Neck"));
    }
    void apply(Pose& pose,const Matrix4& model) const {
        auto local=inverse(model);
        for(auto& part:parts) pose.physicsPose[part.name]=local*world.transform(part.id)*part.offset;
        for(auto name:{"Spine1","Spine2","Neck","LeftShoulder","RightShoulder"})
            pose.joints[name]=Matrix4::identity();
    }
};
}
