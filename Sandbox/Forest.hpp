#pragma once
#include <atlas/scene/Woodland.hpp>
#include <atlas/graphics/Texture.hpp>

namespace trail {
using namespace atlas;
using namespace atlas::woodland;
struct Batch {
    std::vector<Vertex3D> vertices;
    std::vector<unsigned> indices;
    void quad(unsigned a,unsigned b,unsigned c,unsigned d) {
        indices.insert(indices.end(),{a,b,c,b,d,c});
    }
};
}
