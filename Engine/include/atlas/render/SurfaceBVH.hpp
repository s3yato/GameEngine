#pragma once
#include <atlas/render/Renderer3D.hpp>

namespace atlas {
// CPU acceleration structure for baking short-range visibility on an
// indexed surface. Distances are in the same units as the input vertices.
class SurfaceBVH {
    struct Triangle { Vec3 a,ab,ac,center; };
    struct Node { Vec3 lo,hi; unsigned start,count,next; };
    std::vector<Triangle> triangles;
    std::vector<Node> nodes;
    void split(unsigned first,unsigned count);
public:
    SurfaceBVH(std::span<const Vertex3D>,std::span<const unsigned>);
    float trace(Vec3 origin,Vec3 direction,float limit) const;
    float visibility(Vec3 point,Vec3 normal,float reach) const;
};
}
