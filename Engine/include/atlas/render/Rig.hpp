#pragma once
#include <atlas/render/Renderer3D.hpp>
#include <string>
#include <functional>
#include <unordered_map>

namespace atlas {
// Rotations relative to the rest pose, expressed in bind-model axes.
struct Pose {
    float dt=0,wetness=0;
    std::unordered_map<std::string,Matrix4> sectionTransforms;
    Vec3 clothForce{}; // local acceleration from wind and body inertia
    std::unordered_map<std::string,Matrix4> joints;
    std::unordered_map<std::string,float> expressions;
    float physicsWeight=1;
    std::unordered_map<std::string,Matrix4> physicsPose; // absolute bind-to-model overrides
};

class Rig {
    struct Data;
    std::unique_ptr<Data> data;
public:
    explicit Rig(const char* path);
    ~Rig();
    Material3D& material(const std::string& mesh);
    using Region = std::function<std::string(const std::string&,Vec3)>;
    std::vector<std::string> partition(const std::string& mesh,const Region&,const std::string& refine="");
    void setVisible(const std::string& section,bool visible);
    // Blend between linear and rigid dual-quaternion skinning per mesh.
    // Scaled or sheared palettes fall back to linear for the frame.
    void preserveVolume(const std::string& mesh,float strength);
    bool usingRigidBlend(const std::string& mesh) const;
    // Register a bind-space displacement as a named Pose::expressions channel.
    void addCorrective(const std::string& mesh,const std::string& name,
                       const std::function<Vec3(Vec3,Vec3)>& displacement);
    // Bind before evaluation. For high-detail portraits pass the name
    // of the head region to partition's optional refinement argument.
    void bindFaceSurface(const std::string& section);
    // Paired ribbon vertices share U (strand shade), V increases along the guide.
    void configureFibers(const std::string& mesh);
    // Each guide drives an ordered group of paired-vertex ribbons.
    void configureLocks(const std::string& mesh,unsigned samples,unsigned ribbons);
    float maxLockOffset() const;
    void evaluate(const Pose&);
    // Freeze a whole skinned part after evaluation for shared background animation.
    std::unique_ptr<Mesh3D> bakePart(const std::string& name) const;
    Vec3 bindPosition(const std::string& joint) const;
    Matrix4 attachment(const std::string& joint) const;
    void submit(Scene3D&,const Matrix4& model) const;
};
}
