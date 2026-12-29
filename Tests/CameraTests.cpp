#include "../Engine/src/render/MirrorBounds.hpp"
#include <atlas/render/Renderer3D.hpp>
#include <cmath>
#include <stdexcept>

using namespace atlas;
static void check(float actual, float expected) {
    if (!(std::abs(actual-expected)<1e-4f)) throw std::runtime_error("Projection mismatch");
}
int main() {
    Camera3D camera{{5,2,1},{0,2,1},{0,1,0},90,1,10};
    Matrix4 m=camera.viewProjection(2);
    auto ndc=[&](Vec3 p,int axis) {
        auto row=[&](int i) {
            return m.at(i,0)*p.x+m.at(i,1)*p.y+m.at(i,2)*p.z+m.at(i,3);
        };
        return row(axis)/row(3);
    };
    check(ndc(camera.target,0),0);
    check(ndc(camera.target,1),0);
    check(ndc({4,2,1},2),-1);
    check(ndc({-5,2,1},2),1);
    check(ndc({4,3,1},1),1);
    check(ndc({4,2,-1},0),1);
    // Camera looks along -X. The near end of the water lies behind it.
    auto pond=detail::mirrorBounds(m,{4,1,1},{2,0,.4f});
    if(!pond.visible() || pond.top>.45f || pond.left<.3f || pond.right>.7f)
        throw std::runtime_error("Mirror near-plane clipping failed");
    check(pond.bottom,0);
    if(detail::mirrorBounds(m,{8,1,1},{1,0,1}).visible() ||
       detail::mirrorBounds(m,{3,1,15},{1,0,1}).visible())
        throw std::runtime_error("Off-screen mirror was not culled");
    SunShadows shadows{.5f,1024};
    Vec3 sun{0,1,0};
    auto outer=shadows.projection({},sun,20,false);
    auto inner=shadows.projection({},sun,20,true);
    for(int i=0;i<4;i++) check(inner.at(2,i),outer.at(2,i));
    check(std::abs(inner.at(0,2)),2);
    auto shift=shadows.projection({0,0,.0002f},sun,20,true);
    check(inner.at(0,3),shift.at(0,3));
    shift=shadows.projection({0,0,.001f},sun,20,true);
    check(std::abs(shift.at(0,3)-inner.at(0,3)),2.f/1024);
    for(auto invalid:{SunShadows{21},SunShadows{.5f,0},SunShadows{-1}}) {
        try { invalid.projection({},sun,20,true); return 1; }
        catch(const std::invalid_argument&) {}
    }
    camera.target=camera.eye;
    try { camera.viewProjection(1); }
    catch (const std::invalid_argument&) { return 0; }
    return 1;
}
