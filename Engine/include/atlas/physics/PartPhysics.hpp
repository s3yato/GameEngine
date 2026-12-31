#pragma once
#include <atlas/Math/Vec3.hpp>
#include <cstdint>

namespace atlas {
// SI units. Presets are starting points for dry surfaces, not measured pairs.
struct PhysicalMaterial {
    float density=600,friction=.55f,restitution=.12f;
};
namespace materials {
inline constexpr PhysicalMaterial wood{600,.58f,.14f},steel{7850,.48f,.10f},
    aluminium{2700,.43f,.12f},glass{2500,.40f,.18f},rubber{1100,.92f,.62f},
    plastic{1050,.39f,.21f},concrete{2350,.72f,.06f};
}
struct PartPhysics {
    PhysicalMaterial material=materials::wood;
    float massKg=0; // zero uses solid volume * density
    bool continuous=true;
};
struct JointStrength {
    float forceN=0,torqueNm=0; // zero disables that limit
    float fatigueSeconds=0; // fatigue timescale above half load
    float impactJ=0; // direct strike on second body only
};
struct Fastener {
    enum class Type { Fixed,Hinge };
    Type type=Type::Fixed;
    JointStrength strength{};
    Vec3 axis{0,1,0};
    float minDegrees=-90,maxDegrees=90,frictionNm=0;
};
struct JointHandle {
    uint64_t value{};
    bool operator==(const JointHandle&) const=default;
};
struct JointLoad {
    float forceN=0,torqueNm=0,damage=0;
    bool attached=true;
    float impactJ=0;
};
}
