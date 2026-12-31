#pragma once
#include <atlas/physics/PhysicsWorld.hpp>
#include <atlas/render/Renderer3D.hpp>
#include <algorithm>
#include <filesystem>

namespace atlas::woodland {
inline float path(float z) { return 2.8f*sinf(.19f*z)-1.2f*sinf(.36f*z); }
inline float hillside(float x,float z) {
    float edge=std::min(1.f,.16f*fabsf(x-path(z)));
    return .94f*sinf(.12f*x+.072f*z)+.51f*sinf(.23f*z)+.08f*sinf(.64f*x-.43f*z)
        +edge*edge*(1.15f+.74f*cosf(.38f*x)*sinf(.35f*z)+.18f*cosf(x+.85f*z));
}
// The same shaped bed supports feet, gravel and the terrain mesh. A
// level sheet intersects its raised rim, so the waterline follows depth.
struct Basin {
    Vec3 center;
    float width,length;
    Basin(float z,float lateral,float w,float l):width(w),length(l) {
        float x=path(z)+lateral;
        center={x,hillside(x,z)-.009f,z};
    }
    float radius(float x,float z) const {
        float u=(x-center.x)/width,v=(z-center.z)/length;
        if(fabsf(u)>2.3f || fabsf(v)>2.3f) return 3;
        u-=.17f*sinf(3.9f*v+center.z);
        return sqrtf(u*u+v*v)+.074f*sinf(x*12+z*6)+.058f*cosf(z*17-x*4)
               +.035f*sinf(x*32+z*19);
    }
    float bed(float x,float z,float y) const {
        float r=radius(x,z);
        if(r>=2.03f) return y;
        float t=std::clamp((r-1.11f)/.92f,0.f,1.f);
        float bank=center.y+std::clamp((r-.92f)*.104f,-.044f,.022f);
        return std::lerp(bank,y,t*t*(3-2*t));
    }
};
inline const Basin basins[]={{1.05f,-.24f,1.14f,.71f},{-5.8f,.42f,.83f,1.08f},
    {-12.4f,-.42f,1.21f,.85f},{-21.1f,.14f,.74f,1.26f},{-29.5f,-.21f,1.04f,.78f},
    {-37.f,.49f,.65f,.91f},{9.5f,.41f,.84f,.67f},{17.f,-.29f,1.16f,.98f},
    {24.f,.18f,.89f,1.04f},{34.f,-.37f,1.15f,.72f}};
inline float ground(float x,float z) {
    float y=hillside(x,z);
    if(fabsf(x)<8) for(const auto& b:basins)
        if(fabsf(z-b.center.z)<2.3f*b.length) return b.bed(x,z,y);
    return y;
}
inline Vec3 surface(float x,float z) {return {x,ground(x,z),z};}
struct Obstacle {Vec3 root; float radius,height;};

// All geometry and light fields belong to the forest. As with Mesh3D,
// keep it alive until rendering is done and destroy it before the context.
class Forest {
    struct Data;
    std::unique_ptr<Data> data;
public:
    explicit Forest(const std::filesystem::path& textureDirectory,std::shared_ptr<PhysicsWorld> physics = {});
    ~Forest();
    Forest(const Forest&)=delete;
    Forest& operator=(const Forest&)=delete;
    const std::span<const Obstacle> solid;
    void submit(Scene3D& scene, Vec3 observer) const;
};
}
