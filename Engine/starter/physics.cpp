#include <atlas/App3D.hpp>
#include <atlas/physics/PhysicsProps.hpp>

using namespace atlas;
int main() {
    App3D app(1152,648,"Atlas Physics | Space: throw   R: rebuild");
    auto world=std::make_shared<PhysicsWorld>();
    PhysicsProps stage(world), projectiles(world,2000000);
    auto& scene=app.scene;
    scene.camera={{4,2.7f,7},{0,1.3f,0},{0,1,0},42};
    scene.shadows.detailRadius=6;
    auto reset=[&] {
        stage.clear();
        projectiles.clear();
        stage.box({0,-.1f,0},{25,.2f,25},{{.23f,.25f,.26f}},{BodyMotion::Static});
        for(int row=0;row<6;++row) for(int i=0;i<5;++i)
            stage.box({(i-2)*.75f+(row%2)*.36f,.205f+row*.405f,0},{.735f,.4f,.42f},
                {{.56f,.2f+.025f*row,.065f},0,.65f},{.mass=2});
    };
    reset();
    bool held=false,rebuild=false;
    while(app.running()) {
        scene.objects.clear();
        if(app.key(GLFW_KEY_R) && !rebuild) reset();
        rebuild=app.key(GLFW_KEY_R);
        if(app.key(GLFW_KEY_SPACE) && !held) {
            auto dir=(scene.camera.target-scene.camera.eye).unit();
            projectiles.sphere(scene.camera.eye+dir,.19f,{{.08f,.34f,.65f},.6f,.24f},
                {.mass=5,.bounce=.4f,.continuous=true,.velocity=dir*21});
            projectiles.limit(24);
        }
        held=app.key(GLFW_KEY_SPACE);
        world->step(app.deltaTime());
        stage.submit(scene);
        projectiles.submit(scene);
        app.present();
    }
}
