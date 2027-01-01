#include <atlas/physics/PhysicsWorld.hpp>
#include <atlas/physics/CrushFrame.hpp>
#include <Jolt/Jolt.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayerInterfaceTable.h>
#include <Jolt/Physics/Collision/BroadPhase/ObjectVsBroadPhaseLayerFilterTable.h>
#include <Jolt/Physics/Collision/ObjectLayerPairFilterTable.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Vehicle/VehicleConstraint.h>
#include <Jolt/Physics/Vehicle/WheeledVehicleController.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Vehicle/VehicleCollisionTester.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/Constraints/FixedConstraint.h>
#include <map>
#include <Jolt/Physics/Collision/GroupFilterTable.h>
#include <vector>
#include <Jolt/Physics/Collision/Shape/OffsetCenterOfMassShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <atomic>
#include <unordered_map>
#include <algorithm>

namespace atlas {
namespace {
struct WheelProbe final : JPH::VehicleCollisionTesterCastSphere {
    unsigned missing=0;
    VehicleWear wear;
    std::array<float,4> leaks{};
    float throttle=0;
    void advanceCooling(float dt) {
        // Simplified pressure leak and heat soak. Full load heats a dry engine faster.
        wear.coolant=std::max(0.f,wear.coolant-dt*wear.radiatorDamage*(.11f+.09f*throttle));
        float dry=std::clamp(1-wear.coolant/.48f,0.f,1.f);
        wear.overheat=std::min(1.f,wear.overheat+dt*dry*(.012f+.105f*throttle));
        wear.engineLoss=std::max(wear.engineLoss,wear.overheat*wear.overheat);
    }
    void advanceTires(float dt) {
        for(int i=0;i<4;i++) {
            if(!leaks[i] || (missing&(1u<<i))) continue;
            auto& flat=wear.deflation[i];
            flat=std::min(1.f,flat+dt*leaks[i]);
            mounts[i]->mRadius=.327f-.088f*flat;
            mounts[i]->mAngularDamping=.2f+1.6f*flat;
            if(flat>=1) leaks[i]=0;
        }
    }
    std::array<JPH::Ref<JPH::WheelSettingsWV>,4> mounts;
    void deform(const CrushFrame& frame) {
        // Permanent set follows the largest local deflection, not elastic rebound.
        float intrusion=0;
        for(float x:{-.45f,0.f,.45f})
            intrusion=std::max(intrusion,frame.displacement({x,-.12f,-2.05f}).z);
        float core=frame.displacement({0,-.12f,-2.05f}).z;
        wear.radiatorDamage=std::max(wear.radiatorDamage,std::clamp((core-.065f)/.14f,0.f,1.f));
        wear.engineLoss=std::max(wear.engineLoss,std::clamp((intrusion-.055f)/.34f,0.f,1.f));
        for(int i=0;i<4;i++) {
            Vec3 anchor{i%2?.858f:-.858f,-.033f,i<2?-1.41f:1.41f};
            Vec3 delta=frame.displacement(anchor);
            float length=std::sqrt(delta.dot(delta));
            if(length<.035f) continue;
            float strain=frame.plasticStrain(anchor,.52f);
            if(strain<.045f) continue;
            // A buckled strut loses extension, damping and steering lock.
            // Recompute from factory values so repeated refits never multiply wear.
            auto& wheel=*mounts[i];
            auto& loss=wear.suspensionLoss[i];
            loss=std::max(loss,std::clamp((length-.035f)*4.5f+(strain-.045f)*.32f,0.f,1.f));
            if(loss>.62f && wear.deflation[i]<1)
                leaks[i]=std::max(leaks[i],.45f+2.8f*(loss-.62f));
            wheel.mSuspensionMaxLength=.39f-.135f*loss;
            wheel.mSuspensionSpring.mDamping=.68f-.52f*loss;
            wheel.mSuspensionSpring.mFrequency=1.6f-.52f*loss;
            if(i<2) wheel.mMaxSteerAngle=.55f-.34f*loss;
            wheel.mMaxBrakeTorque=(i<2?1950.f:1240.f)*(1-.7f*loss*loss);
            auto& shift=wear.mountOffset[i];
            Vec3 plastic=delta*(std::min(.15f,.72f*(length-.035f))/length);
            if(plastic.dot(plastic)<=shift.dot(shift)) continue;
            shift=plastic;
            shift.y=std::clamp(shift.y,-.06f,.06f);
            wheel.mPosition={anchor.x+shift.x,anchor.y+shift.y,anchor.z+shift.z};
            float toe=std::clamp((i%2?1.f:-1.f)*shift.z*1.35f+shift.x*.8f,-.23f,.23f);
            wear.toeRadians[i]=toe;
            wheel.mWheelForward={std::sin(toe),0,-std::cos(toe)};
        }
    }
    WheelProbe():VehicleCollisionTesterCastSphere(1,.12f) {}
    bool Collide(JPH::PhysicsSystem& sys,const JPH::VehicleConstraint& car,JPH::uint i,
                 JPH::RVec3Arg p,JPH::Vec3Arg dir,const JPH::BodyID& id,JPH::Body*& body,
                 JPH::SubShapeID& sub,JPH::RVec3& at,JPH::Vec3& normal,float& length) const override {
        if(missing&(1u<<i)) return false;
        return VehicleCollisionTesterCastSphere::Collide(sys,car,i,p,dir,id,body,sub,at,normal,length);
    }
};
struct Runtime {
    Runtime() {
        if(JPH::Factory::sInstance) throw std::logic_error("Jolt already initialized externally");
        JPH::RegisterDefaultAllocator();
        JPH::Factory::sInstance=new JPH::Factory();
        JPH::RegisterTypes();
    }
    ~Runtime() {
        JPH::UnregisterTypes();
        delete JPH::Factory::sInstance;
        JPH::Factory::sInstance=nullptr;
    }
};
void require(bool ok) {
    if(!ok) throw std::invalid_argument("Invalid physics parameters");
}
JPH::Vec3 j(Vec3 v) {
    require(std::isfinite(v.dot(v)));
    return {v.x,v.y,v.z};
}
Vec3 vec(JPH::Vec3 v) { return {v.GetX(),v.GetY(),v.GetZ()}; }
std::atomic<uint64_t> nextId{1};
}
struct PhysicsWorld::Impl : JPH::ContactListener {
    struct Skin {std::shared_ptr<CrushFrame> frame; int style; float mass;};
    struct Mount {float kg,threshold;};
    std::unordered_map<uint64_t,Skin> skins;
    std::unordered_map<uint64_t,Mount> mounts;
    struct Connection {
        BodyHandle a,b;
        Fastener spec;
        JPH::Ref<JPH::TwoBodyConstraint> constraint;
        JointLoad state{};
    };
    std::map<uint64_t,Connection> connections;
    std::unordered_map<uint64_t,uint64_t> carParent;
    std::map<std::pair<uint64_t,uint64_t>,uint64_t> joined;
    JPH::ValidateResult OnContactValidate(const JPH::Body& a,const JPH::Body& b,
            JPH::RVec3Arg,const JPH::CollideShapeResult&) override {
        auto x=a.GetUserData(),y=b.GetUserData();
        auto root=[&](uint64_t id) {
            auto it=carParent.find(id);
            return it==carParent.end()?id:it->second;
        };
        if(!carParent.empty() && root(x)==root(y)) return JPH::ValidateResult::RejectAllContactsForThisBodyPair;
        return joined.contains(std::minmax(x,y))?JPH::ValidateResult::RejectAllContactsForThisBodyPair:
            JPH::ValidateResult::AcceptAllContactsForThisBodyPair;
    }
    void disconnect(Connection& c) {
        if(!c.state.attached) return;
        system.RemoveConstraint(c.constraint);
        c.constraint=nullptr;
        joined.erase(std::minmax(c.a.value,c.b.value));
        if(cars.contains(c.a.value)) carParent.erase(c.b.value);
        c.state.attached=false;
        for(auto h:{c.a,c.b}) if(get(h).motion==BodyMotion::Dynamic) api.ActivateBody(get(h).id);
    }
    void measure(float dt,std::span<const Impact> contacts) {
        for(auto& [key,c]:connections) {
            if(!c.state.attached) continue;
            auto& out=c.state;
            out.impactJ=0;
            if(c.spec.strength.impactJ>0) for(auto& hit:contacts)
                if(hit.a==c.b || hit.b==c.b) out.impactJ=std::max(out.impactJ,hit.energy);
            bool awake=api.IsActive(get(c.a).id) || api.IsActive(get(c.b).id);
            if(!awake) {
                // A sleeping assembly still carries its static load. Preserve the
                // last solved reaction so creep is independent of the sleep timer.
                if(!out.impactJ && !c.spec.strength.fatigueSeconds) continue;
            } else if(c.spec.type==Fastener::Type::Fixed) {
                auto joint=static_cast<JPH::FixedConstraint*>(c.constraint.GetPtr());
                out.forceN=joint->GetTotalLambdaPosition().Length()/dt;
                out.torqueNm=joint->GetTotalLambdaRotation().Length()/dt;
            } else {
                auto joint=static_cast<JPH::HingeConstraint*>(c.constraint.GetPtr());
                out.forceN=joint->GetTotalLambdaPosition().Length()/dt;
                out.torqueNm=std::hypot(joint->GetTotalLambdaRotation().Length(),
                    joint->GetTotalLambdaRotationLimits()+joint->GetTotalLambdaMotor())/dt;
            }
            auto limit=c.spec.strength;
            float ratio=std::max(limit.forceN?out.forceN/limit.forceN:0.f,
                                 limit.torqueNm?out.torqueNm/limit.torqueNm:0.f);
            if(ratio>=1 || (limit.impactJ>0 && out.impactJ>=limit.impactJ)) out.damage=1;
            else if(limit.fatigueSeconds>0 && ratio>.5f) {
                float stress=ratio*2-1;
                out.damage=std::min(1.f,out.damage+stress*stress*dt/limit.fatigueSeconds);
            }
            if(out.damage>=1) disconnect(c);
        }
    }
    struct SupportHit {BodyHandle support,source;Vec3 point,direction;float speed;};
    std::vector<SupportHit> pending;
    std::vector<Impact> hits;
    void OnContactAdded(const JPH::Body& a,const JPH::Body& b,const JPH::ContactManifold& m,JPH::ContactSettings& cfg) override {
        auto p=m.GetWorldSpaceContactPointOn1(0);
        // A flat impact spans a manifold. Do not send all energy to its first corner.
        for(unsigned i=1;i<m.mRelativeContactPointsOn1.size();i++)
            p+=(m.GetWorldSpaceContactPointOn1(i)-p)*(1.f/(i+1));
        float speed=(a.GetPointVelocity(p)-b.GetPointVelocity(p)).Dot(m.mWorldSpaceNormal);
        if(speed<1 || hits.size()>=1024) return;
        auto inv=[](auto& body){return body.IsDynamic()?body.GetMotionProperties()->GetInverseMass():0.f;};
        float reduced=inv(a)+inv(b);
        auto node=[&](auto& body,auto id){
            return skins.contains(body.GetUserData())?int(body.GetShape()->GetSubShapeUserData(id))-1:-1;
        };
        for(auto key:{a.GetUserData(),b.GetUserData()}) if(auto it=mounts.find(key);it!=mounts.end()) {
            reduced+=1/it->second.kg;
            // A bumper transfers chassis momentum into the support while
            // its own fastener sees just the local component energy.
            bool first=key==a.GetUserData();
            auto source=first?b.GetUserData():a.GetUserData();
            float effective=reduced;
            if(auto parent=carParent.find(source);parent!=carParent.end()) {
                source=parent->second;
                if(auto skin=skins.find(source);skin!=skins.end())
                    effective=1/it->second.kg+1/skin->second.mass;
            }
            if(.5f*speed*speed/effective>=it->second.threshold) {
                cfg.mIsSensor=true;
                pending.push_back({{key},{source},vec(p),vec(m.mWorldSpaceNormal)*(first?-1.f:1.f),speed});
            }
        }
        if(reduced>0) hits.push_back({{a.GetUserData()},{b.GetUserData()},vec(p),vec(m.mWorldSpaceNormal),speed,.5f*speed*speed/reduced,node(a,m.mSubShapeID1),node(b,m.mSubShapeID2)});
    }
    struct Skeleton {
        JPH::Ref<JPH::GroupFilterTable> filter=new JPH::GroupFilterTable(64);
        unsigned next=0;
    };
    struct Part {std::shared_ptr<Skeleton> rig; unsigned index;};
    std::unordered_map<uint64_t,Part> parts;
    void ignoreJoint(BodyHandle a,BodyHandle b) {
        auto x=parts.find(a.value),y=parts.find(b.value);
        if(x!=parts.end() && y!=parts.end() && x->second.rig==y->second.rig)
            x->second.rig->filter->DisableCollision(x->second.index,y->second.index);
    }
    std::unordered_map<uint64_t,JPH::Ref<WheelProbe>> probes;
    struct Link {BodyHandle a,b; JPH::Ref<JPH::Constraint> constraint;};
    std::vector<Link> links;
    std::unordered_map<uint64_t,JPH::Ref<JPH::VehicleConstraint>> cars;
    JPH::BroadPhaseLayerInterfaceTable layers{2,2};
    JPH::ObjectLayerPairFilterTable pairs{2};
    std::unique_ptr<JPH::ObjectVsBroadPhaseLayerFilterTable> filter;
    JPH::TempAllocatorImplWithMallocFallback scratch{8*1024*1024};
    JPH::JobSystemSingleThreaded jobs{JPH::cMaxPhysicsJobs};
    JPH::PhysicsSystem system;
    JPH::BodyInterface& api;
    struct Entry {
        JPH::BodyID id;
        BodyMotion motion;
        Vec3 scale;
    };
    std::unordered_map<uint64_t,Entry> bodies;
    std::unordered_map<uint64_t,Vec3> targets;
    double remainder=0;
    Impl(Vec3 gravity):api(system.GetBodyInterface()) {
        layers.MapObjectToBroadPhaseLayer(1,JPH::BroadPhaseLayer(1));
        pairs.EnableCollision(0,1);
        pairs.EnableCollision(1,1);
        filter=std::make_unique<JPH::ObjectVsBroadPhaseLayerFilterTable>(layers,2,pairs,2);
        system.Init(32768,0,65536,32768,layers,*filter,pairs);
        auto settings=system.GetPhysicsSettings();
        settings.mPenetrationSlop=.003f;
        settings.mLinearCastMaxPenetration=.05f;
        settings.mLinearCastThreshold=.35f;
        system.SetPhysicsSettings(settings);
        system.SetContactListener(this);
        system.SetGravity(j(gravity));
    }
    ~Impl() {
        for(auto& [key,c]:connections) if(c.state.attached) system.RemoveConstraint(c.constraint);
        connections.clear();
        for(auto& [key,c]:cars) { system.RemoveStepListener(c); system.RemoveConstraint(c); }
        for(auto& l:links) system.RemoveConstraint(l.constraint);
        links.clear();
        cars.clear();
        for(auto& [key,b]:bodies) destroy(b.id);
    }
    void destroy(JPH::BodyID id) {
        api.RemoveBody(id);
        api.DestroyBody(id);
    }
    const Entry& get(BodyHandle h) const {return bodies.at(h.value);}
    BodyHandle add(Vec3 p,Vec3 scale,const JPH::ShapeSettings& settings,BodyOptions o) {
        require(o.mass>0 && std::isfinite(o.mass) && o.friction>=0 && std::isfinite(o.friction)
                && o.bounce>=0 && o.bounce<=1);
        auto shape=settings.Create();
        if(shape.HasError()) throw std::invalid_argument(shape.GetError().c_str());
        bool fixed=o.motion==BodyMotion::Static;
        auto type=fixed?JPH::EMotionType::Static:o.motion==BodyMotion::Kinematic?
            JPH::EMotionType::Kinematic:JPH::EMotionType::Dynamic;
        auto rotation=JPH::Quat::sEulerAngles(j(o.rotationDegrees)*(std::numbers::pi_v<float>/180));
        JPH::BodyCreationSettings spec(shape.Get(),j(p),rotation,type,fixed?0:1);
        spec.mFriction=o.friction;
        spec.mRestitution=o.bounce;
        if(!fixed) {
            spec.mOverrideMassProperties=JPH::EOverrideMassProperties::CalculateInertia;
            spec.mMassPropertiesOverride.mMass=o.mass;
            spec.mLinearVelocity=j(o.velocity);
            if(o.continuous) spec.mMotionQuality=JPH::EMotionQuality::LinearCast;
        }
        BodyHandle h{nextId++};
        spec.mUserData=h.value;
        auto id=api.CreateAndAddBody(spec,fixed?JPH::EActivation::DontActivate:JPH::EActivation::Activate);
        if(id.IsInvalid()) throw std::runtime_error("Physics body capacity exceeded");
        try { bodies.emplace(h.value,Entry{id,o.motion,scale}); }
        catch(...) { destroy(id); throw; }
        return h;
    }
};
PhysicsWorld::PhysicsWorld(Vec3 g) {
    static Runtime runtime;
    data=std::make_unique<Impl>(g);
}
PhysicsWorld::~PhysicsWorld()=default;
namespace {
BodyOptions optionsFor(PartPhysics part,float volume) {
    auto m=part.material;
    require(part.massKg>=0 && m.density>0 && std::isfinite(m.density) && volume>0 && std::isfinite(volume));
    float mass=part.massKg?part.massKg:m.density*volume;
    require(mass>0 && std::isfinite(mass) && m.friction>=0 && std::isfinite(m.friction)
        && m.restitution>=0 && m.restitution<=1);
    return {.mass=mass,.friction=m.friction,
        .bounce=m.restitution,.continuous=part.continuous};
}
void checkStrength(JointStrength s) {
    require(s.forceN>=0 && s.torqueNm>=0 && s.fatigueSeconds>=0 && s.impactJ>=0 &&
            std::isfinite(s.forceN+s.torqueNm+s.fatigueSeconds+s.impactJ));
}
}
BodyHandle PhysicsWorld::partBox(Vec3 p,Vec3 size,PartPhysics part) {
    return box(p,size,optionsFor(part,size.x*size.y*size.z));
}
BodyHandle PhysicsWorld::partSphere(Vec3 p,float r,PartPhysics part) {
    return sphere(p,r,optionsFor(part,4.f/3*std::numbers::pi_v<float>*r*r*r));
}
float PhysicsWorld::massKg(BodyHandle h) const {
    auto& e=data->get(h);
    require(e.motion==BodyMotion::Dynamic);
    return 1/data->system.GetBodyLockInterfaceNoLock().TryGetBody(e.id)->GetMotionProperties()->GetInverseMass();
}
void PhysicsWorld::configurePart(BodyHandle h,PartPhysics part) {
    auto& e=data->get(h);
    require(e.motion==BodyMotion::Dynamic && !data->cars.contains(h.value));
    auto shape=data->api.GetShape(e.id);
    auto options=optionsFor(part,shape->GetVolume());
    auto props=shape->GetMassProperties();
    props.ScaleToMass(options.mass);
    auto motion=data->system.GetBodyLockInterfaceNoLock().TryGetBody(e.id)->GetMotionProperties();
    motion->SetMassProperties(motion->GetAllowedDOFs(),props);
    data->api.SetFriction(e.id,options.friction);
    data->api.SetRestitution(e.id,options.bounce);
    data->api.SetMotionQuality(e.id,part.continuous?JPH::EMotionQuality::LinearCast:JPH::EMotionQuality::Discrete);
    data->api.InvalidateContactCache(e.id);
    data->api.ActivateBody(e.id);
}
JointHandle PhysicsWorld::fasten(BodyHandle a,BodyHandle b,Vec3 pivot,Fastener spec) {
    checkStrength(spec.strength);
    auto& x=data->get(a);
    auto& y=data->get(b);
    require(a!=b && (x.motion==BodyMotion::Dynamic || y.motion==BodyMotion::Dynamic));
    if(data->cars.contains(a.value)) require(!data->carParent.contains(b.value));
    auto pair=std::minmax(a.value,b.value);
    require(!data->joined.contains(pair));
    auto body=[&](auto id){return data->system.GetBodyLockInterfaceNoLock().TryGetBody(id);};
    JPH::Ref<JPH::TwoBodyConstraint> joint;
    if(spec.type==Fastener::Type::Fixed) {
        JPH::FixedConstraintSettings s;
        s.mPoint1=s.mPoint2=j(pivot);
        joint=s.Create(*body(x.id),*body(y.id));
    } else {
        require(spec.axis.dot(spec.axis)>1e-8f && spec.minDegrees>=-180 && spec.minDegrees<=0 &&
            spec.maxDegrees>=0 && spec.maxDegrees<=180 && spec.frictionNm>=0 && std::isfinite(spec.frictionNm));
        JPH::HingeConstraintSettings s;
        s.mPoint1=s.mPoint2=j(pivot);
        s.mHingeAxis1=s.mHingeAxis2=j(spec.axis).Normalized();
        s.mNormalAxis1=s.mNormalAxis2=s.mHingeAxis1.GetNormalizedPerpendicular();
        s.mLimitsMin=JPH::DegreesToRadians(spec.minDegrees);
        s.mLimitsMax=JPH::DegreesToRadians(spec.maxDegrees);
        s.mMaxFrictionTorque=spec.frictionNm;
        joint=s.Create(*body(x.id),*body(y.id));
    }
    joint->SetNumVelocityStepsOverride(14);
    joint->SetNumPositionStepsOverride(5);
    JointHandle id{nextId++};
    data->connections.emplace(id.value,Impl::Connection{a,b,spec,joint});
    data->joined.emplace(pair,id.value);
    if(data->cars.contains(a.value)) data->carParent.emplace(b.value,a.value);
    data->system.AddConstraint(joint);
    for(auto h:{a,b}) {
        auto& e=data->get(h);
        data->api.InvalidateContactCache(e.id);
        if(e.motion==BodyMotion::Dynamic) data->api.ActivateBody(e.id);
    }
    return id;
}
BodyHandle PhysicsWorld::childBox(BodyHandle parent,Vec3 center,Vec3 size,PartPhysics spec) {
    auto id=data->get(parent).id;
    auto rot=data->api.GetRotation(id);
    auto point=data->api.GetPosition(id)+rot*j(center);
    auto result=partBox(vec(point),size,spec);
    auto child=data->get(result).id;
    data->api.SetRotation(child,rot,JPH::EActivation::Activate);
    data->api.SetLinearAndAngularVelocity(child,data->api.GetPointVelocity(id,point),data->api.GetAngularVelocity(id));
    return result;
}
void PhysicsWorld::driveHinge(JointHandle handle,float degrees,float torque,float hz) {
    auto& c=data->connections.at(handle.value);
    require(c.state.attached && c.spec.type==Fastener::Type::Hinge && torque>=0 && hz>0 &&
            std::isfinite(degrees) && std::isfinite(torque+hz));
    auto& hinge=*static_cast<JPH::HingeConstraint*>(c.constraint.GetPtr());
    hinge.GetMotorSettings().mSpringSettings.mFrequency=hz;
    hinge.GetMotorSettings().SetTorqueLimit(torque);
    hinge.SetTargetAngle(JPH::DegreesToRadians(degrees));
    hinge.SetMotorState(torque?JPH::EMotorState::Position:JPH::EMotorState::Off);
    for(auto id:{c.a,c.b}) if(data->get(id).motion==BodyMotion::Dynamic) data->api.ActivateBody(data->get(id).id);
}
float PhysicsWorld::hingeDegrees(JointHandle handle) const {
    auto& c=data->connections.at(handle.value);
    require(c.state.attached && c.spec.type==Fastener::Type::Hinge);
    return JPH::RadiansToDegrees(static_cast<JPH::HingeConstraint*>(c.constraint.GetPtr())->GetCurrentAngle());
}
bool PhysicsWorld::hasJoint(JointHandle h) const {return data->connections.contains(h.value);}
JointLoad PhysicsWorld::load(JointHandle h) const {return data->connections.at(h.value).state;}
void PhysicsWorld::release(JointHandle h) {data->disconnect(data->connections.at(h.value));}
void PhysicsWorld::setStrength(JointHandle h,JointStrength limit) {
    checkStrength(limit);
    auto& c=data->connections.at(h.value);
    require(c.state.attached);
    c.spec.strength=limit;
    for(auto id:{c.a,c.b}) if(data->get(id).motion==BodyMotion::Dynamic) data->api.ActivateBody(data->get(id).id);
}
BodyHandle PhysicsWorld::box(Vec3 p,Vec3 size,BodyOptions o) {
    float edge=std::min({size.x,size.y,size.z});
    require(edge>0);
    return data->add(p,size,JPH::BoxShapeSettings(j(size)*.5f,std::min(.015f,edge*.1f)),o);
}
BodyHandle PhysicsWorld::sphere(Vec3 p,float r,BodyOptions o) {
    require(r>0 && std::isfinite(r));
    return data->add(p,{r,r,r},JPH::SphereShapeSettings(r),o);
}
BodyHandle PhysicsWorld::capsule(Vec3 p,float r,float h,BodyOptions o) {
    require(r>0 && h>2*r && std::isfinite(h));
    return data->add(p,{1,1,1},JPH::CapsuleShapeSettings(h*.5f-r,r),o);
}
BodyHandle PhysicsWorld::convex(Vec3 p,std::span<const Vec3> points,BodyOptions o) {
    require(points.size()>=4);
    JPH::ConvexHullShapeSettings hull;
    for(auto v:points) hull.mPoints.push_back(j(v));
    return data->add(p,{1,1,1},hull,o);
}
BodyHandle PhysicsWorld::terrain(std::span<const Vec3> points,std::span<const unsigned> indices,float friction) {
    require(!indices.empty() && indices.size()%3==0);
    JPH::MeshShapeSettings mesh;
    for(auto v:points) { (void)j(v); mesh.mTriangleVertices.emplace_back(v.x,v.y,v.z); }
    for(size_t i=0;i<indices.size();i+=3) {
        auto a=indices[i],b=indices[i+1],c=indices[i+2];
        require(std::max({a,b,c})<points.size());
        mesh.mIndexedTriangles.emplace_back(a,b,c,0);
    }
    mesh.Sanitize();
    require(!mesh.mIndexedTriangles.empty());
    return data->add({},{1,1,1},mesh,{.motion=BodyMotion::Static,.friction=friction});
}
std::span<const Impact> PhysicsWorld::impacts() const { return data->hits; }
BodyHandle PhysicsWorld::sedan(Vec3 road,float yaw,float speed) {
    float a=yaw*std::numbers::pi_v<float>/180;
    auto h=box(road+Vec3{0,.65f,0},{1.82f,.91f,4.42f},
        {.mass=1460,.friction=.43f,.continuous=true,.velocity={-speed*sinf(a),0,-speed*cosf(a)},.rotationDegrees={0,yaw,0}});
    JPH::VehicleConstraintSettings settings;
    settings.mForward=-JPH::Vec3::sAxisZ();
    auto& probe=data->probes[h.value];
    probe=new WheelProbe;
    auto controller=new JPH::WheeledVehicleControllerSettings;
    settings.mController=controller;
    controller->mEngine.mMaxTorque=330;
    controller->mDifferentials.resize(1);
    controller->mDifferentials[0].mLeftWheel=2;
    controller->mDifferentials[0].mRightWheel=3;
    for(int i=0;i<4;i++) {
        auto w=new JPH::WheelSettingsWV;
        probe->mounts[i]=w;
        settings.mWheels.push_back(w);
        w->mWheelForward=settings.mForward;
        w->mPosition={i%2?.858f:-.858f,-.033f,i<2?-1.41f:1.41f};
        w->mRadius=.327f; w->mWidth=.208f;
        w->mSuspensionMinLength=.16f; w->mSuspensionMaxLength=.39f;
        w->mSuspensionSpring.mDamping=.68f;
        w->mSuspensionSpring.mFrequency=1.6f;
        w->mMaxSteerAngle=i<2?.55f:0;
        w->mMaxHandBrakeTorque=i<2?0:3200;
        w->mMaxBrakeTorque=i<2?1950:1240;
    }
    settings.mAntiRollBars.resize(2);
    for(int i=0;i<2;++i) {
        auto& bar=settings.mAntiRollBars[i];
        bar.mLeftWheel=2*i; bar.mRightWheel=2*i+1; bar.mStiffness=i?4200:6100;
    }
    auto& c=data->cars[h.value];
    c=new JPH::VehicleConstraint(*data->system.GetBodyLockInterfaceNoLock().TryGetBody(data->get(h).id),settings);
    c->SetVehicleCollisionTester(probe);
    static_cast<JPH::WheeledVehicleController*>(c->GetController())->SetTireMaxImpulseCallback(
        [probe](unsigned i,float& longitudinal,float& lateral,float suspension,float forward,float side,float,float,float) {
            float flat=probe->wear.deflation[i];
            longitudinal=forward*suspension*(1-.46f*flat);
            lateral=side*suspension*(1-.71f*flat);
        });
    for(auto w:c->GetWheels()) w->SetAngularVelocity(speed/.327f);
    data->system.AddConstraint(c);
    data->system.AddStepListener(c);
    return h;
}
void PhysicsWorld::puncture(BodyHandle car,unsigned wheel,float rate) {
    auto& probe=*data->probes.at(car.value);
    require(wheel<4 && !(probe.missing&(1u<<wheel)) && rate>0 && std::isfinite(rate));
    probe.leaks[wheel]=std::max(probe.leaks[wheel],rate);
    data->api.ActivateBody(data->get(car).id);
}
VehicleWear PhysicsWorld::wear(BodyHandle h) const {return data->probes.at(h.value)->wear;}
void PhysicsWorld::drive(BodyHandle h,float gas,float steer,float brake,float hand) {
    require(std::abs(gas)<=1 && std::abs(steer)<=1 && brake>=0 && brake<=1 && hand>=0 && hand<=1);
    data->probes.at(h.value)->throttle=std::abs(gas);
    auto& c=data->cars.at(h.value);
    static_cast<JPH::WheeledVehicleController*>(c->GetController())->SetDriverInput(gas,steer,brake,hand);
    if(gas || steer) data->api.ActivateBody(data->get(h).id);
}
BodyHandle PhysicsWorld::breakaway(Vec3 base,std::span<const BoxPart> parts,float kg,float threshold) {
    require(!parts.empty() && threshold>0);
    JPH::StaticCompoundShapeSettings shape;
    for(auto part:parts) {
        auto h=part.half;
        require(h.x>0 && h.y>0 && h.z>0);
        shape.AddShape(j(part.center),JPH::Quat::sIdentity(),new JPH::BoxShape(j(h),std::min({.035f,h.x,h.y,h.z})));
    }
    auto body=data->add(base,{1,1,1},shape,{BodyMotion::Kinematic,kg,.7f,.02f,true});
    data->mounts.emplace(body.value,Impl::Mount{kg,threshold});
    return body;
}
bool PhysicsWorld::mounted(BodyHandle h) const {return data->mounts.contains(h.value);}
void PhysicsWorld::fitCarNodes(BodyHandle h,std::shared_ptr<CrushFrame> frame,int style,float mass) {
    require(data->cars.contains(h.value) && frame && mass>0 && std::isfinite(mass));
    JPH::StaticCompoundShapeSettings grid;
    for(int i=0;i<99;i++) {
        int x=i%3-1,y=i/3%3;
        float z=(i/9-5)*.41f;
        float rise=std::clamp(std::min((z+1.4f)/.92f,((style==2?2.36f:1.75f)-z)/.85f),0.f,1.f);
        float height=.64f+(style==1?0.f:style==2?.77f:.57f)*rise;
        float width=(std::abs(z)>2?.81f:.92f)-(y==2 && style!=1?.16f*rise:0.f);
        Vec3 center{x*width*2/3,-.45f+(y+.5f)*height/3,z};
        JPH::Ref<JPH::Shape> cell=new JPH::BoxShape(j({width/3+.003f,height/6+.003f,.208f}),.04f);
        cell->SetUserData(i+1);
        grid.AddShape(j(center+frame->offset(i)),JPH::Quat::sIdentity(),cell.GetPtr());
    }
    auto result=grid.Create();
    if(result.HasError()) throw std::invalid_argument(result.GetError().c_str());
    JPH::Ref<JPH::Shape> shape=new JPH::OffsetCenterOfMassShape(result.Get(),-result.Get()->GetCenterOfMass());
    auto id=data->get(h).id;
    auto props=shape->GetMassProperties();
    props.ScaleToMass(mass);
    data->api.SetShape(id,shape,false,JPH::EActivation::Activate);
    data->api.SetUseManifoldReduction(id,false);
    auto motion=data->system.GetBodyLockInterfaceNoLock().TryGetBody(id)->GetMotionProperties();
    motion->SetMassProperties(motion->GetAllowedDOFs(),props);
    auto& probe=*data->probes.at(h.value);
    probe.deform(*frame);
    auto controller=static_cast<JPH::WheeledVehicleController*>(data->cars.at(h.value)->GetController());
    controller->GetEngine().mMaxTorque=330.f*(1-probe.wear.engineLoss);
    data->skins[h.value]={frame,style,mass};
}
void PhysicsWorld::reshapeCar(BodyHandle h,std::span<const Vec3> points,float mass) {
    require(data->cars.contains(h.value) && mass>0 && std::isfinite(mass) && points.size()>=4);
    JPH::ConvexHullShapeSettings hull;
    for(auto p:points) hull.mPoints.push_back(j(p));
    auto result=hull.Create();
    if(result.HasError()) throw std::invalid_argument(result.GetError().c_str());
    data->skins.erase(h.value);
    // Keep suspension anchors in the same frame while rebuilding inertia.
    JPH::Ref<JPH::Shape> shape=new JPH::OffsetCenterOfMassShape(result.Get(),-result.Get()->GetCenterOfMass());
    auto id=data->get(h).id;
    auto props=shape->GetMassProperties();
    props.ScaleToMass(mass);
    data->api.SetShape(id,shape,false,JPH::EActivation::Activate);
    auto motion=data->system.GetBodyLockInterfaceNoLock().TryGetBody(id)->GetMotionProperties();
    motion->SetMassProperties(motion->GetAllowedDOFs(),props);
}
BodyHandle PhysicsWorld::detachWheel(BodyHandle h,unsigned i) {
    auto& probe=*data->probes.at(h.value);
    require(i<4 && !(probe.missing&(1u<<i)));
    auto& car=*data->cars.at(h.value);
    auto m=car.GetWheelWorldTransform(i,JPH::Vec3::sAxisX(),JPH::Vec3::sAxisY());
    auto axis=m.GetAxisX();
    auto side=axis*(i%2?1.f:-1.f);
    auto p=m.GetTranslation()+side*.19f;
    auto body=data->system.GetBodyLockInterfaceNoLock().TryGetBody(data->get(h).id);
    auto speed=body->GetPointVelocity(p)+side*2;
    auto tire=data->add(vec(p),{1,1,1},JPH::CylinderShapeSettings(.104f,probe.mounts[i]->mRadius,.018f),
        {.mass=21,.friction=.88f,.continuous=true,.velocity=vec(speed)});
    auto id=data->get(tire).id;
    data->api.SetRotation(id,m.GetQuaternion()*JPH::Quat::sRotation(JPH::Vec3::sAxisZ(),-.5f*JPH::JPH_PI),JPH::EActivation::Activate);
    data->api.SetAngularVelocity(id,axis*(-car.GetWheel(i)->GetAngularVelocity()));
    probe.missing|=1u<<i;
    data->api.ActivateBody(data->get(h).id);
    return tire;
}
Matrix4 PhysicsWorld::wheel(BodyHandle h,unsigned i) const {
    require(i<4);
    auto m=data->cars.at(h.value)->GetWheelWorldTransform(i,JPH::Vec3::sAxisX(),JPH::Vec3::sAxisY());
    Matrix4 out;
    for(int r=0;r<4;++r) for(int k=0;k<4;++k) out.at(r,k)=m(r,k);
    return out;
}
BodyHandle PhysicsWorld::limb(Vec3 a,Vec3 b,float r,float mass,Vec3 speed,BodyHandle group) {
    auto d=j(b-a);
    require(d.Length()>.001f);
    auto rig=group.value?data->parts.at(group.value).rig:std::make_shared<Impl::Skeleton>();
    require(rig->next<64);
    auto h=capsule((a+b)*.5f,r,std::max(d.Length(),2*r+.01f),{.mass=mass,.friction=.8f,.continuous=true,.velocity=speed});
    auto id=data->get(h).id;
    data->api.SetRotation(id,JPH::Quat::sFromTo(JPH::Vec3::sAxisY(),d.Normalized()),JPH::EActivation::Activate);
    auto motion=data->system.GetBodyLockInterfaceNoLock().TryGetBody(id)->GetMotionProperties();
    motion->SetNumVelocityStepsOverride(18);
    motion->SetNumPositionStepsOverride(9);
    auto index=rig->next++;
    data->parts.emplace(h.value,Impl::Part{rig,index});
    data->system.GetBodyLockInterfaceNoLock().TryGetBody(id)->SetCollisionGroup(
        JPH::CollisionGroup(rig->filter,JPH::uint32(group.value?group.value:h.value),index));
    return h;
}
float PhysicsWorld::selfPenetration(BodyHandle limb) const {
    struct Segment { JPH::Vec3 p,d; float radius; unsigned index; };
    std::vector<Segment> limbs;
    auto& rig=data->parts.at(limb.value).rig;
    float worst=0;
    for(auto& [key,part]:data->parts) if(part.rig==rig) {
        auto id=data->get({key}).id;
        auto shape=data->api.GetShape(id);
        auto capsule=static_cast<const JPH::CapsuleShape*>(shape.GetPtr());
        auto axis=data->api.GetRotation(id)*JPH::Vec3::sAxisY()*capsule->GetHalfHeightOfCylinder();
        Segment a{data->api.GetPosition(id)-axis,axis*2,capsule->GetRadius(),part.index};
        for(auto& b:limbs) if(rig->filter->IsCollisionEnabled(a.index,b.index)) {
            auto r=a.p-b.p;
            float aa=a.d.Dot(a.d),bb=b.d.Dot(b.d),ab=a.d.Dot(b.d);
            float ar=a.d.Dot(r),br=b.d.Dot(r);
            float det=aa*bb-ab*ab;
            auto clamp=[](float v){return std::clamp(v,0.f,1.f);};
            float s=det>1e-12f?clamp((ab*br-bb*ar)/det):0.f;
            float t=clamp((ab*s+br)/bb);
            s=clamp((ab*t-ar)/aa);
            worst=std::max(worst,a.radius+b.radius-(r+a.d*s-b.d*t).Length());
        }
        limbs.push_back(a);
    }
    return worst;
}
void PhysicsWorld::hinge(BodyHandle parent,BodyHandle child,Vec3 pivot,Vec3 axis,float low,float high) {
    require(parent!=child && low>=-180 && low<=0 && high>=0 && high<=180);
    JPH::HingeConstraintSettings s;
    s.mPoint1=s.mPoint2=j(pivot);
    s.mHingeAxis1=s.mHingeAxis2=j(axis.unit());
    s.mNormalAxis1=s.mNormalAxis2=s.mHingeAxis1.GetNormalizedPerpendicular();
    s.mLimitsMin=JPH::DegreesToRadians(low);
    s.mLimitsMax=JPH::DegreesToRadians(high);
    s.mMaxFrictionTorque=1.5f;
    auto body=[&](BodyHandle h){return data->system.GetBodyLockInterfaceNoLock().TryGetBody(data->get(h).id);};
    data->links.push_back({parent,child,s.Create(*body(parent),*body(child))});
    data->ignoreJoint(parent,child);
    data->system.AddConstraint(data->links.back().constraint);
}
void PhysicsWorld::joint(BodyHandle parent,BodyHandle child,Vec3 pivot,Vec3 axis,float swing,float twist,float lateral) {
    require(parent!=child && swing>0 && swing<180 && lateral>0 && lateral<180 && twist>=0 && twist<=180);
    JPH::SwingTwistConstraintSettings s;
    s.mPosition1=s.mPosition2=j(pivot);
    s.mTwistAxis1=s.mTwistAxis2=j(axis.unit());
    s.mPlaneAxis1=s.mPlaneAxis2=s.mTwistAxis1.GetNormalizedPerpendicular();
    s.mNormalHalfConeAngle=JPH::DegreesToRadians(swing);
    s.mPlaneHalfConeAngle=JPH::DegreesToRadians(lateral);
    s.mTwistMaxAngle=JPH::DegreesToRadians(twist);
    s.mTwistMinAngle=-s.mTwistMaxAngle;
    s.mMaxFrictionTorque=2;
    auto body=[&](BodyHandle h){return data->system.GetBodyLockInterfaceNoLock().TryGetBody(data->get(h).id);};
    data->links.push_back({parent,child,s.Create(*body(parent),*body(child))});
    data->ignoreJoint(parent,child);
    data->system.AddConstraint(data->links.back().constraint);
}
BodyHandle PhysicsWorld::fragment(BodyHandle source,Vec3 offset,Vec3 size,float mass,float separation) {
    auto parent=data->get(source).id;
    auto rot=data->api.GetRotation(parent);
    auto delta=rot*j(offset);
    auto p=data->api.GetPosition(parent)+delta;
    auto spin=data->api.GetAngularVelocity(parent);
    auto v=data->api.GetLinearVelocity(parent)+spin.Cross(delta)+delta*separation;
    auto h=box(vec(p),size,{.mass=mass,.friction=.72f,.continuous=true,.velocity=vec(v)});
    auto id=data->get(h).id;
    data->api.SetRotation(id,rot,JPH::EActivation::Activate);
    data->api.SetAngularVelocity(id,spin);
    return h;
}
bool PhysicsWorld::contains(BodyHandle h) const {return data->bodies.contains(h.value);}
void PhysicsWorld::remove(BodyHandle h) {
    data->skins.erase(h.value);
    data->mounts.erase(h.value);
    std::erase_if(data->connections,[&](auto& kv) {
        auto& c=kv.second;
        if(c.a!=h && c.b!=h) return false;
        data->disconnect(c);
        return true;
    });
    if(auto it=data->cars.find(h.value);it!=data->cars.end()) {
        data->system.RemoveStepListener(it->second);
        data->system.RemoveConstraint(it->second);
        data->cars.erase(it);
    }
    std::erase_if(data->links,[&](auto& l) {
        if(l.a!=h && l.b!=h) return false;
        data->system.RemoveConstraint(l.constraint);
        return true;
    });
    data->destroy(data->get(h).id);
    data->targets.erase(h.value);
    data->parts.erase(h.value);
    data->probes.erase(h.value);
    data->bodies.erase(h.value);
}
Vec3 PhysicsWorld::position(BodyHandle h) const {return vec(data->api.GetPosition(data->get(h).id));}
Vec3 PhysicsWorld::velocity(BodyHandle h) const {return vec(data->api.GetLinearVelocity(data->get(h).id));}
Matrix4 PhysicsWorld::model(BodyHandle h) const {
    auto& b=data->get(h);
    return transform(h)*Matrix4::scale(b.scale.x,b.scale.y,b.scale.z);
}
Matrix4 PhysicsWorld::transform(BodyHandle h) const {
    auto m=data->api.GetWorldTransform(data->get(h).id);
    Matrix4 out;
    for(int r=0;r<4;++r) for(int c=0;c<4;++c) out.at(r,c)=m(r,c);
    return out;
}
void PhysicsWorld::impulse(BodyHandle h,Vec3 v,std::optional<Vec3> pt) {
    auto& b=data->get(h);
    require(b.motion==BodyMotion::Dynamic);
    if(pt) data->api.AddImpulse(b.id,j(v),j(*pt));
    else data->api.AddImpulse(b.id,j(v));
}
void PhysicsWorld::teleport(BodyHandle h,Vec3 p) {
    auto& b=data->get(h);
    require(b.motion!=BodyMotion::Static);
    data->api.SetPosition(b.id,j(p),JPH::EActivation::Activate);
    data->api.SetLinearAndAngularVelocity(b.id,JPH::Vec3::sZero(),JPH::Vec3::sZero());
    data->targets.erase(h.value);
}
void PhysicsWorld::move(BodyHandle h,Vec3 target) {
    require(data->get(h).motion==BodyMotion::Kinematic);
    (void)j(target);
    data->targets[h.value]=target;
}
BodyMotion PhysicsWorld::motion(BodyHandle h) const {return data->get(h).motion;}
std::optional<PhysicsHit> PhysicsWorld::ray(Vec3 from,Vec3 to,BodyHandle ignore) const {
    struct Filter final : JPH::BodyFilter {
        const Impl& data;
        BodyHandle ignore;
        Filter(const Impl& d,BodyHandle id):data(d),ignore(id) {}
        bool ShouldCollideLocked(const JPH::Body& other) const override {
            if(!ignore.value) return true;
            auto id=other.GetUserData();
            if(id==ignore.value) return false;
            auto a=data.parts.find(ignore.value),b=data.parts.find(id);
            return a==data.parts.end() || b==data.parts.end() || a->second.rig!=b->second.rig;
        }
    } filter(*data,ignore);
    auto d=to-from;
    if(d.dot(d)<1e-12f) return {};
    JPH::RRayCast ray(j(from),j(d));
    JPH::RayCastResult hit;
    if(!data->system.GetNarrowPhaseQuery().CastRay(ray,hit,{},{},filter)) return {};
    return PhysicsHit{{data->api.GetUserData(hit.mBodyID)},from+d*hit.mFraction,
                      std::sqrt(d.dot(d))*hit.mFraction};
}
void PhysicsWorld::step(float seconds,const std::function<void(float)>& beforeTick) {
    require(seconds>=0 && std::isfinite(seconds));
    constexpr double tick=1.0/120;
    data->remainder+=std::min(seconds,.1f);
    int n=int(data->remainder/tick);
    data->hits.clear();
    if(!n) return;
    data->remainder-=n*tick;
    for(auto& [key,target]:data->targets) {
        auto id=data->get({key}).id;
        data->api.MoveKinematic(id,j(target),data->api.GetRotation(id),float(n*tick));
    }
    auto settings=data->system.GetPhysicsSettings();
    float slop=data->parts.empty()?.003f:.00045f;
    if(settings.mPenetrationSlop!=slop) {
        settings.mPenetrationSlop=slop;
        data->system.SetPhysicsSettings(settings);
    }
    for(int i=0;i<n;++i) {
        if(beforeTick) beforeTick(float(tick));
        for(auto& [key,probe]:data->probes) {
            probe->advanceTires(float(tick));
            if(probe->wear.radiatorDamage>0 && probe->wear.overheat<1) {
                probe->advanceCooling(float(tick));
                auto c=static_cast<JPH::WheeledVehicleController*>(data->cars.at(key)->GetController());
                c->GetEngine().mMaxTorque=330.f*(1-probe->wear.engineLoss);
            }
        }
        int substeps=data->parts.empty()?1:2;
        for(auto& [key,part]:data->parts) {
            auto id=data->get({key}).id;
            float speed=data->api.GetLinearVelocity(id).Length()+.25f*data->api.GetAngularVelocity(id).Length();
            substeps=std::max(substeps,std::min(16,int(std::ceil(speed*float(tick)/.024f))));
        }
        size_t first=data->hits.size();
        // Each constraint publishes only its last impulse. Sample every substep
        // so an impact early in a multi-step ragdoll tick cannot disappear.
        int updates=data->connections.empty()?1:substeps;
        for(int pass=0;pass<updates;pass++) {
            size_t begin=data->hits.size();
            float dt=float(tick)/updates;
            if(data->system.Update(dt,substeps/updates,&data->scratch,&data->jobs)!=JPH::EPhysicsUpdateError::None)
                throw std::runtime_error("Physics contact capacity exceeded");
            data->measure(dt,std::span<const Impact>(data->hits).subspan(begin));
        }
        auto contacts=std::span<const Impact>(data->hits).subspan(first);
        // Release outside the solver lock, once per support even on multi-cell hits.
        for(auto& hit:data->pending) {
            auto h=hit.support;
            auto it=data->mounts.find(h.value);
            if(it==data->mounts.end()) continue;
            auto& body=data->bodies.at(h.value);
            data->api.SetMotionType(body.id,JPH::EMotionType::Dynamic,JPH::EActivation::Activate);
            body.motion=BodyMotion::Dynamic;
            auto kick=hit.direction*(it->second.kg*std::min(8.f,.45f*hit.speed));
            impulse(h,kick,hit.point);
            if(data->get(hit.source).motion==BodyMotion::Dynamic) impulse(hit.source,kick*(-1.f),hit.point);
            data->mounts.erase(it);
        }
        data->pending.clear();
        for(auto& [key,skin]:data->skins) {
            BodyHandle h{key};
            std::array<const Impact*,99> patch{};
            float sum=0,peak=0;
            for(auto& hit:contacts) {
                int n=hit.a==h?hit.nodeA:hit.b==h?hit.nodeB:-1;
                if(n<0 || n>=99 || hit.speed<2.8f || hit.energy<=1700) continue;
                if(!patch[n] || patch[n]->energy<hit.energy) {
                    sum+=hit.energy-(patch[n]?patch[n]->energy:0.f);
                    peak=std::max(peak,hit.energy);
                    patch[n]=&hit;
                }
            }
            // One kinetic energy budget per tick, independent of manifold count.
            if(sum>0) {
                auto m=transform(h);
                for(int n=0;n<99;n++) if(auto hit=patch[n]) {
                    auto d=hit->normal*(hit->a==h?-1.f:1.f);
                    auto axis=[&](int c){return d.dot({m.at(0,c),m.at(1,c),m.at(2,c)});};
                    skin.frame->hitNode(n,{axis(0),axis(1),axis(2)},(peak-1700)*hit->energy/sum);
                }
            }
            if(skin.frame->advance(float(tick))) fitCarNodes(h,skin.frame,skin.style,skin.mass);
        }
    }
    for(auto& [key,target]:data->targets)
        data->api.SetLinearAndAngularVelocity(data->get({key}).id,JPH::Vec3::sZero(),JPH::Vec3::sZero());
    data->targets.clear();
}
}
