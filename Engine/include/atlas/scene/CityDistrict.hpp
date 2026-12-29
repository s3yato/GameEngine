#pragma once
#include <atlas/render/Renderer3D.hpp>
#include <string>

namespace atlas {
// Create with a current GL context. All cells share one set of surface maps.
class CityDistrict {
    struct Impl;
    std::unique_ptr<Impl> data;
public:
    struct Stats { size_t resident, arrivals, evictions; };
    explicit CityDistrict(const std::string& textureDirectory = {});
    ~CityDistrict();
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
