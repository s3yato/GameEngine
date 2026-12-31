#pragma once
#include <atlas/physics/PhysicsWorld.hpp>
#include <vector>

namespace atlas::detail {
// One owner per streamed cell. Destroy its colliders before releasing the world.
struct SceneBodies {
    std::shared_ptr<PhysicsWorld> world;
    std::vector<BodyHandle> ids;
    explicit SceneBodies(std::shared_ptr<PhysicsWorld> w={}):world(std::move(w)) {}
    SceneBodies(const SceneBodies&)=delete;
    SceneBodies(SceneBodies&&) noexcept=default;
    ~SceneBodies() {
        if(world) for(auto id:ids) if(world->contains(id)) world->remove(id);
    }
    BodyHandle box(Vec3 center,Vec3 size,BodyMotion type=BodyMotion::Static) {
        ids.push_back(world->box(center,size,{type}));
        return ids.back();
    }
    void mesh(const auto& batch,float friction=.7f) {
        if(!world || batch.indices.empty()) return;
        std::vector<Vec3> positions;
        positions.reserve(batch.vertices.size());
        for(auto& v:batch.vertices) positions.push_back(v.position);
        ids.push_back(world->terrain(positions,batch.indices,friction));
    }
};
}
