#pragma once
#include <atlas/Window.hpp>
#include <atlas/GLFWContext.hpp>
#include <atlas/input/input.hpp>
#include <atlas/graphics/Texture.hpp>
#include <atlas/render/Renderer3D.hpp>
#include <atlas/render/RayVolume.hpp>

namespace atlas {
// Single-window RAII host. Declare this before meshes, rigs and textures:
// the context must outlive all resources used in the scene.
class App3D {
    GLFWContext context;
    Window window;
    Input input;
    std::unique_ptr<Renderer3D> renderer;
    double previous=0;
    float elapsed=0;
public:
    Scene3D scene;
    explicit App3D(int width=1152,int height=648,const char* title="Atlas",bool visible=true);
    bool running();
    float deltaTime() const { return dt; }
    float seconds() const { return elapsed; }
    bool key(int code) const { return input.isKeyPressed(code); }
    void present();
private:
    float dt=0;
};
}
