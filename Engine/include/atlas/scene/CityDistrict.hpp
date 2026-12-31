#pragma once
#include <atlas/physics/PhysicsWorld.hpp>
#include <atlas/render/Renderer3D.hpp>
#include <string>

namespace atlas {
// Create with a current GL context. All cells share one set of surface maps.
class CityDistrict {
    struct Impl;
    std::unique_ptr<Impl> data;
public:
    struct Stats { size_t resident, arrivals, evictions; };
    explicit CityDistrict(const std::string& textureDirectory = {},std::shared_ptr<PhysicsWorld> physics = {});
    ~CityDistrict();
    enum class CarPart { Glass,Door,Wheel };
    enum class Panel { Hood,Trunk,FrontBumper,RearBumper,LeftMirror,RightMirror,
        LeftHeadlamp,RightHeadlamp,LeftTailLamp,RightTailLamp,FrontLeftDoor,FrontRightDoor,RearLeftDoor,RearRightDoor };
    struct PanelBinding { BodyHandle body; JointHandle joint; };
    PanelBinding panel(BodyHandle car,Panel) const;
    BodyHandle nearestCar(Vec3 position,float range=3.6f);
    void selectCar(BodyHandle);
    bool hasFrontDoor(BodyHandle,float side) const;
    void openDoor(float side,float degrees);
    void breakPart(BodyHandle,CarPart,unsigned index);
    struct Damage { float crushMetres=0; unsigned lostPanels=0,lostWheels=0,brokenGlass=0,brokenBeams=0,tornPatches=0; };
    Damage damage(BodyHandle) const;
    void processDamage(float seconds=1.f/60);
    void setPlayerCar(BodyHandle car);
    bool isTraffic(BodyHandle body) const;
    void warm(Vec3 position);
    Stats stats() const;
    bool loaded(Vec3 position) const;
    static float ground(float x,float z);
    void collide(Vec3& position,Vec3& velocity) const;
    float camera(Vec3 focus,Vec3 boom) const;
    // Append after clearing the previous frame. Draw before the next update.
    void submit(Scene3D&,Vec3 position,float deltaSeconds);
    static void twilight(Scene3D&);
    static void sunset(Scene3D&);
};
}
