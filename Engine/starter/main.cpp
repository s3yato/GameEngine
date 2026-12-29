#include <atlas/App3D.hpp>
#include <cmath>

using namespace atlas;
int main() {
    App3D app;
    auto floor=Mesh3D::cube();
    auto ring=Mesh3D::torus(1.f,.23f);
    auto& scene=app.scene;
    scene.camera={{3,2,5},{0,1.2f,0},{0,1,0},42};
    scene.shadows.detailRadius=3;
    scene.objects.push_back({floor,Matrix4::scale(24,.1f,24),{{.22f,.19f,.17f}}});
    scene.objects.push_back({ring,Matrix4::identity(),{{.86f,.41f,.12f},.84f,.22f}});
    scene.objects.back().motionId=1;
    float angle=.55f;
    while(app.running()) {
        angle+=(app.key(GLFW_KEY_D)-app.key(GLFW_KEY_A))*app.deltaTime();
        scene.camera.eye={6*std::sin(angle),2,6*std::cos(angle)};
        scene.objects.back().model=Matrix4::translation(0,1.45f,0)
            *Matrix4::rotationY(app.seconds()*37.f)*Matrix4::rotationX(48.f);
        app.present();
    }
}
