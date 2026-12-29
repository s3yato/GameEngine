#include <atlas/App3D.hpp>
#include <atlas/scene/CityDistrict.hpp>
#include <algorithm>
#include <cmath>

using namespace atlas;
int main() {
    App3D app(1152,648,"Atlas | City   WASD  Shift  Arrows  Esc");
    CityDistrict city;
    Vec3 player{1.8f,0,11};
    city.warm(player);
    auto& scene=app.scene;
    CityDistrict::twilight(scene);
    scene.probe.resolution=128;
    scene.probe.diffuse=.33f;
    scene.probe.boxHalfSize={9,11,9};
    scene.probe.transitionSeconds=.68f;
    float yaw=-.49f,pitch=.12f;
    while(app.running()) {
        float dt=app.deltaTime();
        yaw+=(app.key(GLFW_KEY_RIGHT)-app.key(GLFW_KEY_LEFT))*dt*1.6f;
        pitch=std::clamp(pitch+(app.key(GLFW_KEY_UP)-app.key(GLFW_KEY_DOWN))*dt,-1.f,1.f);
        Vec3 forward{std::sin(yaw),0,-std::cos(yaw)},side{-forward.z,0,forward.x};
        Vec3 velocity=forward*(app.key(GLFW_KEY_W)-app.key(GLFW_KEY_S))+
                      side*(app.key(GLFW_KEY_D)-app.key(GLFW_KEY_A));
        if(velocity.dot(velocity)>0)
            velocity=velocity.unit()*(app.key(GLFW_KEY_LEFT_SHIFT)?4.5f:1.6f);
        player=player+velocity*dt;
        city.collide(player,velocity);
        player.y=CityDistrict::ground(player.x,player.z);
        scene.camera.eye=player+Vec3{0,1.63f,0};
        scene.camera.target=scene.camera.eye+forward+Vec3{0,std::tan(pitch),0};
        scene.probe.position=scene.camera.eye;
        scene.objects.clear();
        scene.lights.clear();
        city.submit(scene,player,dt);
        app.present();
    }
}
