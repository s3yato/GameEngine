#pragma once
#include <atlas/render/Renderer3D.hpp>
#include <array>

namespace atlas {
// Static, world-space voxel surface cache. Build from indexed triangles
// once, then upload while the render context is current. No per-frame rebuild.
class RayVolume {
    Vec3 corner;
    float pitch;
    std::array<int,3> cells;
    unsigned texture=0;
    std::vector<std::array<unsigned char,4>> voxels;
    size_t occupied=0;
public:
    RayVolume(Vec3 minimum,Vec3 maximum,float cellSize);
    ~RayVolume();
    RayVolume(const RayVolume&)=delete;
    RayVolume& operator=(const RayVolume&)=delete;
    void addTriangles(std::span<const Vertex3D> vertices,std::span<const unsigned> indices,
                      Vec3 linearAlbedo,const Matrix4& model=Matrix4::identity());
    void upload();
    void bind() const;
    Vec3 minimum() const { return corner; }
    float cellSize() const { return pitch; }
    size_t occupiedCells() const { return occupied; }
};
}
