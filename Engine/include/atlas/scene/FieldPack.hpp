#pragma once
#include <atlas/animation/LoadSuspension.hpp>
#include <atlas/render/Renderer3D.hpp>
#include <array>

namespace atlas {
// Attach to a rigid socket in world space at the centre of the pack,
// upper body facing local +Z. One set of geometry can serve many actors.
class FieldPack {
    enum Layer { Cloth,Flap,Harness,Hide,Roll,Metal,Enamel,Thread,Tab,Count };
    std::array<std::unique_ptr<Mesh3D>,Count> mesh;
    std::array<Material3D,Count> materials;
public:
    struct Motion { LoadSuspension load,pendant; };
    FieldPack();
    void submit(Scene3D&,Motion&,const Matrix4& socket,float seconds) const;
};
}
