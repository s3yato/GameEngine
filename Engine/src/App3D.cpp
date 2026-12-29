#include <atlas/App3D.hpp>
#include <algorithm>
#include <stdexcept>

namespace atlas {
App3D::App3D(int width,int height,const char* title,bool visible)
    :window(width,height,visible),input(window) {
    if(!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)))
        throw std::runtime_error("Cannot initialize OpenGL 3.3");
    glfwSetWindowTitle(glfwGetCurrentContext(),title);
    glfwSwapInterval(visible?1:0);
    renderer=std::make_unique<Renderer3D>();
    scene.temporalAA=true;
    scene.contactShadows=true;
    scene.indirectLight=true;
    scene.atmosphere.density=.018f;
}
bool App3D::running() {
    window.pollEvents();
    if(window.shouldClose() || key(GLFW_KEY_ESCAPE)) return false;
    double now=glfwGetTime();
    dt=previous>0?float(std::clamp(now-previous,0.,.1)):0.f;
    previous=now;
    elapsed+=dt;
    return true;
}
void App3D::present() {
    int w,h;
    glfwGetFramebufferSize(glfwGetCurrentContext(),&w,&h);
    if(w>0 && h>0) {
        renderer->render(scene,w,h,elapsed);
        window.swapBuffers();
    } else {
        glfwWaitEventsTimeout(.05);
    }
}
}
