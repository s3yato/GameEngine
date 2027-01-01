#pragma once
#include <atlas/Math/Matrix4.hpp>
#include <atlas/Math/Vec3.hpp>
#include <memory>
#include <span>
#include <vector>

namespace atlas {
struct Camera3D {
    Vec3 eye{0,2,10}, target{0,1,0}, up{0,1,0};
    float fov = 50, nearClip = .05f, farClip = 300;
    Matrix4 viewProjection(float aspect) const;
};

class Texture;
struct Vertex3D { Vec3 position, normal; float u{}, v{}; };

// Indexed triangles. Create and destroy while the GL context is current.
class Mesh3D {
    friend class DxrCity;
    inline static unsigned nextIdentity=0;
    unsigned identity=++nextIdentity;
    std::vector<Vertex3D> animated;
    bool pendingUpload=false;
    void uploadAnimated();
    unsigned vao{}, buffers[6]{}, generation{};
    int count{};
    size_t vertexCount{};
    Vec3 low{},high{};
    struct Cluster { Vec3 center,half; int first,length; };
    static constexpr int grid=4;
    std::vector<Cluster> clusters;
    std::vector<unsigned> partition(std::span<const Vertex3D>,std::span<const unsigned>);
public:
    enum class Layout { Ordered, Spatial };
    Mesh3D(std::span<const Vertex3D>, std::span<const unsigned>, Layout=Layout::Ordered);
    ~Mesh3D();
    // Bounds of the original mesh, independent of animated vertex updates.
    Vec3 localCenter() const { return (low+high)*.5f; }
    Vec3 localSize() const { return high-low; }
    Mesh3D(const Mesh3D&) = delete;
    Mesh3D& operator=(const Mesh3D&) = delete;
    void draw() const;
    // Spatial batches only. Pass conservative local displacement bounds
    // and an optional horizontal clip plane in world space for mirrors.
    void drawVisible(const Matrix4& vp,const Matrix4& model,Vec3 displacement,
                     const float* waterLevel=nullptr) const;
    void setRestPositions(std::span<const Vec3> positions,std::span<const float> visibility={});
    // Animated card tangent or paired ribbon half-width, plus bind-pose visibility.
    struct HairFrame { Vec3 axis; float access=1; };
    void setFaceStrain(std::span<const float> strain);
    void setHairEnds(std::span<const unsigned char> taper);
    void setHairFrames(std::span<const HairFrame> frames);
    void setFiberOffsets(std::span<const Vec3> offsets);
    unsigned vertexGeneration() const { return generation; }
    void updateIndices(std::span<const unsigned> indices);
    void updateVertices(std::span<const Vertex3D> vertices);
#ifdef ATLAS_HAS_ASSIMP
    static Mesh3D loadStatic(const char* path, bool flipV = false);
#endif
    static Mesh3D cube();
    static Mesh3D sphere(int segments = 64);
    static Mesh3D torus(float radius, float tube, int segments = 128);
};

enum class Finish3D { Standard, Stucco, CurtainWall, Asphalt, Concrete, Bark, ShallowWater, Deco, Automotive, VehicleGlass, Canvas, Leather, Trail };
struct Material3D {
    Vec3 color{.5f,.5f,.5f}; // linear RGB
    float metallic = 0, roughness = .5f;
    Vec3 emission{};
    float grain = 0;
    const Texture* albedo = nullptr;
    const Texture* normalMap = nullptr;
    const Texture* glossMap = nullptr;
    float skin = 0, normalScale = 1;
    float cloth = 0, weathering = 0;
    float alphaCutoff = 0, cornea = 0, hair = 0, saturation = 1;
    bool faceDetail=false, matteFiber=false, corolla=false, fiberRibbon=false;
    Matrix4 headFrame=Matrix4::identity();
    bool puddles = false;
    float foliage = 0; // wind amplitude in metres
    const Texture *cover=nullptr,*coverNormal=nullptr;
    float diffusionScale = 1; // world units per metre of skin, 0 disables, maximum 32
    Finish3D finish=Finish3D::Standard;
    const Texture* orm=nullptr; // linear occlusion, roughness, metallic in RGB
    float tileMetres=0; // positive for axis-aligned world projection, zero keeps mesh UVs
    Vec3 expression{}; // cheek raise, brow compression, lid closure
    float translucency=0; // 0..1, thin two-sided foliage
    Vec3 bruiseCenter{}; // world-space mark anchored to a skinned part
    float bruiseRadius=0;
    Vec3 hairDye{.115f,.047f,.023f}; // linear pigment for alpha-tested hair cards
};
struct Instance3D {
    const Mesh3D& mesh;
    Matrix4 model;
    Material3D material;
    bool castsShadow = true;
    Vec3 boundsCenter{}, boundsHalfSize{}; // world AABB, zero disables culling
    bool visibleInProbe=true;
    unsigned motionId=0; // stable unique nonzero key for moving instances
    bool receiveFill=false;
};
// Endpoints in metres. Intensity is linear RGB per metre of tube.
struct LineLight {
    Vec3 start,end,intensity;
    float radius=.09f,range=12;
};
struct PointLight {
    Vec3 position, intensity;
    bool fillOnly=false;
    // One fill per scene can cast soft shadows inside a focused frustum.
    float shadowFov=0;
    Vec3 shadowTarget{};
    float sourceRadius=.14f;
};
// Both maps cover the same caster depth so distant occluders remain visible.
struct SunShadows {
    float detailRadius = 0; // world units about camera.target, zero disables
    int detailResolution = 1024;
    float angularRadius = .00465f; // radians, zero for fixed filtering
    Matrix4 projection(Vec3 center,Vec3 direction,float outerRadius,bool detail) const;
};
struct ReflectionProbe {
    int resolution=0; // 0 disables, otherwise 16..1024 texels per cube face
    Vec3 position{};
    float range=60, refreshDistance=3, strength=1;
    float diffuse=0; // ambient irradiance blend in [0,1]
    Vec3 boxHalfSize{}; // optional local parallax correction
    unsigned revision=0; // immediate refresh after a scene cut
    unsigned lightingRevision=0; // request a rolling refresh, even while stationary
    float transitionSeconds=.25f;
    float fillResponse=0; // [0,1] modulate actor fills by directional radiance
    float captureClock=-1; // optional independent time for blending while paused
};
struct Splash3D {
    Vec3 origin{},velocity{}; // surface hit and horizontal motion, metres per second
    float start=0, strength=0;
};
struct WaterMirror {
    Vec3 center{}, extent{}; // world center at water level and XZ half extents
    float weight=0;
};
class RayVolume;
struct Atmosphere {
    // Metres. A positive extinction coefficient enables single scattering.
    float density=0, baseHeight=0, heightFalloff=.24f, anisotropy=.53f;
    float range=26, sunStrength=1;
    int steps=28, downsample=3;
    float variation=0; // 0..1, drifting low-altitude fog banks
};
struct VehicleFootprint {
    float x,z,heading; // heading in radians about Y
    float halfWidth,halfLength,trackRadius,axleOffset;
    float lamps=1; // multiplier for the lights projected onto the road
};
struct PathTriangle { Vec3 a,b,c; int material; };
struct PathScene {
    std::vector<PathTriangle> triangles;
    std::vector<Material3D> materials;
    unsigned revision=0;
};
struct Scene3D {
    const PathScene* paths=nullptr;
    ReflectionProbe probe;
    Camera3D camera;
    Vec3 sunDirection{.6f,.5f,-.7f}, sunlight{4,3,2};
    Vec3 horizon{1,.52f,.28f}, zenith{.04f,.16f,.38f};
    float fog = .025f, exposure = 1, bloom = .15f, shadowRadius = 20;
    SunShadows shadows;
    float focusDistance = 10, aperture = 0, filmGrain = 0;
    float rain = 0, shafts = 0;
    float rainfall = 0, wetness = 0; // world drops and accumulated surface water
    bool contactShadows = false;
    bool brush = false;
    bool citySkyline = false;
    const Texture* skyPanorama = nullptr; // equirectangular linear HDR
    float skyRotation = 0; // U offset in turns at world -Z
    Vec3 skyGain{1,1,1};
    const Texture* skyAccess = nullptr;
    float skyAccessSpan = 1;
    // RGBA transmittance in four horizontal layers, lowest first.
    const Texture* canopy = nullptr;
    float canopyBase=0, canopySpacing=5;
    bool indirectLight = false;
    bool probeLighting = false;
    Vec3 contacts[2]{};
    Vec3 footfalls[2]{{0,0,-1},{0,0,-1}}; // x, z, impact time
    bool planarPuddles=false;
    float puddleLevel=0, planarWeight=1; // world Y and transition weight
    Vec3 planarCenter{},planarExtent{}; // optional bounded mirror, XZ half extents
    bool water = false; // horizontal plane at y = 0
    std::vector<LineLight> strips; // up to twelve finite emitters
    std::vector<PointLight> lights; // up to eight
    std::vector<Instance3D> objects;
    float fadeDistance=0; // blend distant geometry into the sky before unloading
    bool temporalAA=false; // single-view HDR accumulation, bypassed with depth of field
    unsigned historyRevision=0; // increment on cuts or abrupt lighting changes
    std::vector<Splash3D> splashes;
    WaterMirror secondaryMirror{}; // independent shallow water plane
    Atmosphere atmosphere{};
    const RayVolume* rays=nullptr; // static world-space visibility and wet reflections
    float rayStrength=1;
    bool depthPrepass=false; // opaque occluders in the main view
    bool footShadows=false; // use contacts[] for near-ground occlusion
    std::vector<VehicleFootprint> vehicleContacts; // up to 12 nearest asphalt contacts
    float renderScale=1; // 0.5..1, output and shadow map resolution stay fixed
};

class Renderer3D {
    struct Impl;
    std::unique_ptr<Impl> impl;
public:
    Renderer3D();
    ~Renderer3D();
    static bool supportsDxr();
    void render(const Scene3D&, int width, int height, float seconds);
};
}
