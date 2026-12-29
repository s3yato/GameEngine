#include <atlas/Application.hpp>
#include <atlas/render/Renderer3D.hpp>
#include <algorithm>
#include "Capture.hpp"
#include <iostream>
#include <memory>
#include <random>
#include <string_view>

using namespace atlas;
using M = Matrix4;

static M at(float x,float y,float z,float size = 1) {
    return M::translation(x,y,z)*M::scale(size,size,size);
}

// Faceted ridgelines, generated once and shared between landscape layers.
static Mesh3D mountains() {
    std::vector<Vertex3D> vertices;
    std::vector<unsigned> indices;
    std::mt19937 rng(71);
    std::uniform_real_distribution<float> jitter(-.5f,.5f);
    auto triangle = [&](Vec3 a,Vec3 b,Vec3 c) {
        Vec3 n=(b-a).cross(c-a).unit();
        for(auto p : {a,b,c}) {
            indices.push_back(vertices.size());
            vertices.push_back({p,n});
        }
    };
    Vec3 grid[17][241];
    for(int z=0;z<=16;z++) for(int x=0;x<=240;x++) {
        float u=x-120.f;
        float height=9+4*sinf(.19f*u)+3*cosf(.39f*u)+1.2f*sinf(1.19f*u);
        grid[z][x]={u+jitter(rng),height*(1-std::abs(z-8)/8.f)+2*jitter(rng)-1,2.f*z+jitter(rng)};
        if(z && x) {
            Vec3 a=grid[z-1][x-1], b=grid[z][x-1], c=grid[z][x], d=grid[z-1][x];
            triangle(a,b,c);
            triangle(a,c,d);
        }
    }
    return {vertices,indices};
}

struct World {
    Renderer3D renderer;
    Mesh3D box=Mesh3D::cube(), sphere=Mesh3D::sphere(96), ridge=mountains();
    Mesh3D rim=Mesh3D::torus(2.36f,.15f), halo=Mesh3D::torus(2.36f,.046f);
    Scene3D scene;
    size_t orb{};
    World() {
        auto& s=scene;
        s.water=true;
        s.probe.resolution=256;
        s.probe.position={0,2.64f,0};
        s.probe.boxHalfSize={5,4,6};
        s.probe.range=210;
        s.fog=.008f;
        s.zenith={.012f,.056f,.17f};
        s.horizon={.58f,.31f,.29f};
        s.sunDirection={-.46f,.15f,-1};
        s.sunlight={3.5f,1.56f,.62f};
        s.bloom=.32f;
        s.camera.fov=43;
        s.camera.target={0,2.1f,0};
        Material3D rock{{.034f,.055f,.085f},.23f,.48f,{},.42f};
        Material3D gold{{.92f,.43f,.12f},.96f,.23f};
        Material3D fire{{1,.38f,.06f},0,.4f,{12,3,.42f}};
        Material3D ice{{.1f,.8f,1},0,.4f,{.25f,5,8}};
        auto& o=s.objects;
        o.push_back({ridge,at(0,0,-103,1.65f),rock,false});
        o.push_back({ridge,at(14,0,-53)*M::scale(1,.52f,1),rock,false});
        std::mt19937 rng(22);
        std::uniform_real_distribution<float> unit(0,1);
        for(float side : {-1.f,1.f}) {
            for(int i=0;i<75;i++) {
                float x=side*(4+unit(rng)*14), z=unit(rng)*19-13;
                float h=.25f+unit(rng)*(.82f*std::abs(x)-2);
                float w=.6f+unit(rng)*1.3f;
                M m=at(x,0,z)*M::rotationY(unit(rng)*65)*M::rotationZ(-side*9);
                o.push_back({box,m*M::scale(w,h*2,w),rock});
                if(i%5==0) o.push_back({box,m*at(0,h-.14f,0)*M::scale(w+.01f,.035f,w+.01f),ice});
            }
            for(int i=0;i<6;i++) {
                float z=i*1.65f-1, h=.32f+.13f*(i%2);
                o.push_back({box,at(2.44f*side,0,z)*M::scale(.32f,h*2,.32f),rock});
                o.push_back({box,at(2.44f*side,h,z)*M::scale(.29f,.056f,.29f),ice});
            }
        }
        for(int i=0;i<10;i++)
            o.push_back({box,at(0,.01f,1.45f+i*1.01f)*M::scale(2.65f,.15f,.94f),rock});
        o.push_back({box,at(0,0,0)*M::scale(5,.4f,2),rock});
        o.push_back({rim,at(0,2.64f,0),gold});
        o.push_back({halo,at(0,2.64f,.145f),fire,false});
        o.push_back({halo,at(0,2.64f,-.2f,1.12f)*M::rotationY(22),gold});
        for(int i=0;i<60;i++) {
            float len=i%5==0?.33f:.12f;
            o.push_back({box,at(0,2.64f,0)*M::rotationZ(6.f*i)*at(0,2.53f+len*.5f,0)
                *M::scale(.038f,len,.09f),gold});
        }
        orb=o.size();
        o.push_back({sphere,M::identity(),{{.016f,.13f,.24f},.74f,.26f,{},.17f}});
        o.push_back({halo,M::identity(),ice,false});
        o[orb].visibleInProbe=o[orb+1].visibleInProbe=false;
        for(float side : {-1.f,1.f}) {
            s.lights.push_back({{side*2,2.7f+side*1.1f,.48f},{19,4,.65f}});
            s.lights.push_back({{side*3,.76f,3.8f+side*1.5f},{.1f,2.2f,4}});
        }
        s.lights.push_back({{-.7f,.68f,.65f},{7,1.6f,.2f}});
    }
};

class Showcase : public IGame {
    std::unique_ptr<World> world;
    float angle=.155f, distance=11, height=2.45f, time=0;
    bool capture;
public:
    explicit Showcase(bool save) : capture(save) {}
    void initialize() override {
        glfwSwapInterval(1);
        glfwSetWindowTitle(glfwGetCurrentContext(),"Atlas | Meridian");
        world=std::make_unique<World>();
    }
    void update(float dt,const Input& input) override {
        dt=capture?0:std::min(dt,.05f);
        time+=dt;
        auto axis=[&](int a,int b){return input.isKeyPressed(a)-input.isKeyPressed(b);};
        angle+=axis(GLFW_KEY_D,GLFW_KEY_A)*dt*.6f;
        distance=std::clamp(distance+axis(GLFW_KEY_S,GLFW_KEY_W)*dt*4,5.f,16.f);
        height=std::clamp(height+axis(GLFW_KEY_E,GLFW_KEY_Q)*dt*3,.45f,10.f);
        if(input.isKeyPressed(GLFW_KEY_ESCAPE)) glfwSetWindowShouldClose(glfwGetCurrentContext(),1);
        auto& s=world->scene;
        s.camera.eye={distance*sinf(angle),height,distance*cosf(angle)};
        auto pose=at(0,2.64f+.17f*sinf(time),0);
        s.objects[world->orb].model=pose*M::scale(1.1f,1.1f,1.1f);
        s.objects[world->orb+1].model=pose*M::rotationZ(24)*M::rotationY(time*14)
            *M::rotationX(73)*M::scale(.64f,.64f,.64f);
    }
    void render() override {
        auto window=glfwGetCurrentContext();
        int w,h;
        glfwGetFramebufferSize(window,&w,&h);
        world->renderer.render(world->scene,w,h,time);
        if(capture) {
            saveFrame("Meridian.ppm",w,h);
            glfwSetWindowShouldClose(window,1);
        }
    }
    void shutdown() override { world.reset(); }
};

int main(int argc,char** argv) try {
    bool capture=argc>1 && std::string_view(argv[1])=="--capture";
    Showcase game(capture);
    Application app(game,1152,648,!capture);
    app.run();
} catch(const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
