#pragma once
#include <atlas/Math/Matrix4.hpp>
#include <atlas/Math/Vec3.hpp>
#include <memory>
#include <functional>
#include <optional>
#include <atlas/physics/PartPhysics.hpp>
#include <span>
#include <array>
#include <cstdint>

namespace atlas {
enum class BodyMotion { Static, Dynamic, Kinematic };
struct BodyOptions {
    BodyMotion motion=BodyMotion::Dynamic;
    float mass=1, friction=.55f, bounce=.05f;
    bool continuous=false;
    Vec3 velocity{}, rotationDegrees{};
};
struct BodyHandle {
    uint64_t value{};
    bool operator==(const BodyHandle&) const = default;
};
class CrushFrame;
struct BoxPart {Vec3 center,half;};
struct Impact { BodyHandle a,b; Vec3 point,normal; float speed,energy; int nodeA=-1,nodeB=-1; };
struct VehicleWear {
    std::array<float,4> deflation{}; // 0 inflated, 1 flat
    float radiatorDamage=0,coolant=1,overheat=0; // normalized, coolant starts full
    float engineLoss=0; // 0..1, persistent reduction of peak torque
    std::array<Vec3,4> mountOffset{}; // FL, FR, RL, RR in local metres
    std::array<float,4> toeRadians{};
    std::array<float,4> suspensionLoss{}; // permanent travel and damping loss per corner
};
struct PhysicsHit { BodyHandle body; Vec3 point; float distance; };

// Owner-thread API. SI units, +Y up, shapes centred at the given position.
class PhysicsWorld {
    struct Impl;
    std::unique_ptr<Impl> data;
public:
    explicit PhysicsWorld(Vec3 gravity={0,-9.81f,0});
    ~PhysicsWorld();
    BodyHandle partBox(Vec3 center,Vec3 fullSize,PartPhysics={});
    BodyHandle partSphere(Vec3 center,float radius,PartPhysics={});
    float massKg(BodyHandle) const;
    // Update an existing dynamic part between steps without replacing its joints.
    void configurePart(BodyHandle,PartPhysics);
    // Join any two existing bodies. Pivot and hinge axis are world-space.
    JointHandle fasten(BodyHandle a,BodyHandle b,Vec3 pivot,Fastener={});
    // Add a box in parent space, inheriting rigid motion. Mass is additive.
    BodyHandle childBox(BodyHandle parent,Vec3 localCenter,Vec3 fullSize,PartPhysics);
    void driveHinge(JointHandle,float degrees,float maxTorqueNm,float frequencyHz=5);
    float hingeDegrees(JointHandle) const;
    JointLoad load(JointHandle) const;
    void setStrength(JointHandle,JointStrength);
    void release(JointHandle);
    bool hasJoint(JointHandle) const;
    BodyHandle box(Vec3 center,Vec3 fullSize,BodyOptions={});
    BodyHandle sphere(Vec3 center,float radius,BodyOptions={});
    BodyHandle capsule(Vec3 center,float radius,float fullHeight,BodyOptions={});
    BodyHandle convex(Vec3 origin,std::span<const Vec3> localPoints,BodyOptions={});
    BodyHandle terrain(std::span<const Vec3> vertices,std::span<const unsigned> triangles,float friction=.8f);
    // Sedan, local forward -Z. Wheel order FL, FR, RL, RR.
    BodyHandle sedan(Vec3 road,float yawDegrees,float speed=0);
    void puncture(BodyHandle,unsigned wheel,float leakPerSecond=1.2f);
    VehicleWear wear(BodyHandle) const;
    void drive(BodyHandle,float throttle,float steering,float brake,float handbrake=0);
    void fitCarNodes(BodyHandle,std::shared_ptr<CrushFrame>,int style,float mass);
    BodyHandle breakaway(Vec3 base,std::span<const BoxPart>,float kg,float releaseJoules);
    bool mounted(BodyHandle) const;
    void reshapeCar(BodyHandle,std::span<const Vec3> localHull,float mass);
    BodyHandle detachWheel(BodyHandle,unsigned index);
    Matrix4 wheel(BodyHandle,unsigned index) const;
    Matrix4 transform(BodyHandle) const;
    std::span<const Impact> impacts() const;
    BodyHandle limb(Vec3 start,Vec3 end,float radius,float mass,Vec3 speed,BodyHandle group={});
    // Diagnostic for contacts between non-adjacent limbs in one skeleton.
    float selfPenetration(BodyHandle limb) const;
    void hinge(BodyHandle parent,BodyHandle child,Vec3 pivot,Vec3 axis,float minDegrees,float maxDegrees);
    void joint(BodyHandle parent,BodyHandle child,Vec3 pivot,Vec3 axis,float swing,float twist,float lateral);
    BodyHandle fragment(BodyHandle source,Vec3 localCenter,Vec3 size,float mass,float separation);
    void remove(BodyHandle);
    bool contains(BodyHandle) const;
    void impulse(BodyHandle,Vec3 impulse,std::optional<Vec3> worldPoint={});
    void move(BodyHandle,Vec3 target); // kinematic target for next step()
    void teleport(BodyHandle,Vec3 position);
    Vec3 position(BodyHandle) const;
    Vec3 velocity(BodyHandle) const;
    Matrix4 model(BodyHandle) const; // world transform including primitive scale
    BodyMotion motion(BodyHandle) const;
    // Ignore a body or all the limbs of its skeleton.
    std::optional<PhysicsHit> ray(Vec3 from,Vec3 to,BodyHandle ignore={}) const;
    // Controllers may apply impulses before each fixed tick. Do not recurse into step.
    void step(float seconds,const std::function<void(float)>& beforeTick={});
};
}
