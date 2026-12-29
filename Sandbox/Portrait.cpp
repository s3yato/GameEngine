#include <atlas/Application.hpp>
#include <atlas/render/Renderer3D.hpp>
#include <atlas/graphics/Texture.hpp>
#include <algorithm>
#include "Capture.hpp"
#include <iostream>
#include <random>
#include <string_view>

using namespace atlas;
using M=Matrix4;

// Closed circular cross sections with a rolled edge around the face.
static Mesh3D fabric(auto point,int rows) {
    std::vector<Vertex3D> vertices;
    std::vector<unsigned> indices;
    for(int j=0;j<=rows;j++) for(int i=0;i<=192;i++) {
        float a=i*std::numbers::pi_v<float>/96,t=float(j)/rows;
        Vec3 u=point(a+.002f,t)-point(a-.002f,t);
        Vec3 v=point(a,t+.002f)-point(a,t-.002f);
        unsigned k=vertices.size();
        vertices.push_back({point(a,t),u.cross(v).unit(),i/192.f,t});
        if(i<192 && j<rows) indices.insert(indices.end(),{k,k+1,k+193,k+193,k+1,k+194});
    }
    return {vertices,indices};
}

static Vec3 hood(float a,float t) {
    float x=sinf(a),y=cosf(a),b=t*1.83f;
    float fold=.029f*sinf(8*a+2*t)+.014f*cosf(13*a-5*t)+.006f*sinf(31*a+t);
    float r=cosf(b-.43f)+fold+.065f*expf(-t*40.f);
    return {x*1.94f*r,1.05f+3.2f*r*y,
        2.13f+.61f*y+.14f*sinf(3*a)-4.5f*sinf(b)*.97f+.034f*sinf(7*a)};
}
static Vec3 hem(float a,float t) {
    float b=6.283185f*t;
    return hood(a,0)+Vec3{sinf(a)*cosf(b),cosf(a)*cosf(b),sinf(b)}*.045f;
}
static Vec3 collar(float a,float t) {
    float x=sinf(a),z=cosf(a);
    float f=t+.063f*sinf(a*2+3*t)+.045f*sinf(a*3+2*t);
    float r=2.14f+1.1f*t+.14f*sinf(f*23)+.038f*cosf(51*f+2*a)+.035f*sinf(19*a+t);
    return {x*r,-.06f-2.95f*t-.46f*z+.32f*x+.1f*sinf(4*a+t),z*r*.95f};
}
struct Set {
    Renderer3D renderer;
    Texture color{PORTRAIT_DIR "Map-COL.jpg"}, normal{PORTRAIT_DIR "Infinite-Level_02_Tangent_SmoothUV.jpg"};
    Texture gloss{PORTRAIT_DIR "Map-SPEC.jpg"};
    Mesh3D face=Mesh3D::loadStatic(PORTRAIT_DIR "LeePerrySmith.glb",true);
    Mesh3D coat=fabric(hood,95), scarf=fabric(collar,96),seam=fabric(hem,16);
    Mesh3D ball=Mesh3D::sphere(32),box=Mesh3D::cube();
    Scene3D scene;
    Set() {
        auto& s=scene;
        s.sunDirection={-.85f,.58f,.92f};
        s.sunlight={1.34f,1.61f,1.78f};
        s.zenith={.022f,.041f,.058f};
        s.horizon={.048f,.088f,.094f};
        s.fog=.002f;
        s.exposure=1.16f;
        s.bloom=.11f;
        s.filmGrain=.028f;
        s.rain=.115f;

        s.shadowRadius=6;
        s.shadows.detailRadius=2.6f;
        s.camera.fov=20;
        s.lights={{{-5,4,6},{8,14,18}},{{4,2,-3},{37,16,6}},{{2,1,6},{2,1.5f,1.2f}},{{-4,2,-3},{6,14,18}}};
        auto& o=s.objects;
        Material3D skin{{1,1,1},0,.53f,{},0,&color,&normal,&gloss,1,.82f};
        Material3D coatMat{{.044f,.058f,.045f},0,.65f,{},.64f};
        Material3D cloth{{.058f,.046f,.031f},0,.82f,{},.68f};
        skin.diffusionScale=15;
        skin.weathering=.58f;
        coatMat.cloth=cloth.cloth=1;
        o.push_back({face,M::identity(),skin});
        o.push_back({seam,M::identity(),coatMat});
        o.push_back({coat,M::identity(),coatMat});
        o.push_back({scarf,M::identity(),cloth});
        o.push_back({ball,M::translation(0,-4,-.6f)*M::scale(5.5f,2.6f,3.5f),coatMat});
        // Rain-dark tree trunks and a distant line of lanterns.
        std::mt19937 rng(31);
        std::uniform_real_distribution<float> rand(0,1);
        for(int i=0;i<90;i++) {
            float x=rand(rng)*80-40,z=-9-rand(rng)*47,w=.22f+rand(rng)*1.8f;
            o.push_back({box,M::translation(x,0,z)*M::rotationZ(16*rand(rng)-8)*
                M::rotationY(i*35)*M::scale(w,60,w),{{.018f,.024f,.02f},0,.77f},false});
        }
        for(int i=0;i<63;i++) {
            float x=rand(rng)*52-26,z=-8-rand(rng)*25,y=rand(rng)*12-7;
            float w=.035f+rand(rng)*.21f;
            Vec3 light=i%4?Vec3{4,1.15f,.23f}:Vec3{.32f,.68f,.85f};
            o.push_back({ball,M::translation(x,y,z)*M::scale(w,w,w),{{},0,1,light},false});
        }
    }
};

class Portrait final : public IGame {
    std::unique_ptr<Set> set;
    float yaw=.43f, height=1.62f, distance=17.6f, time=0;
    bool capture;
public:
    explicit Portrait(bool save):capture(save) {}
    void initialize() override {
        glfwSetWindowTitle(glfwGetCurrentContext(),"Atlas | Cold Front");
        glfwSwapInterval(1);
        set=std::make_unique<Set>();
    }
    void update(float dt,const Input& input) override {
        auto key=[&](int k) {return input.isKeyPressed(k);};
        if(key(GLFW_KEY_ESCAPE)) glfwSetWindowShouldClose(glfwGetCurrentContext(),1);
        dt=capture?0:std::min(dt,.05f);
        time+=dt;
        yaw=std::clamp(yaw+dt*.56f*(key(GLFW_KEY_D)-key(GLFW_KEY_A)),-.84f,.84f);
        height=std::clamp(height+dt*3*(key(GLFW_KEY_E)-key(GLFW_KEY_Q)),-1.f,4.f);
        distance=std::clamp(distance+dt*5*(key(GLFW_KEY_S)-key(GLFW_KEY_W)),11.f,22.f);
        auto& s=set->scene;
        s.camera.eye={distance*sinf(yaw),height,distance*cosf(yaw)};
        s.camera.target={-1.11f,1.44f,.45f};
        s.focusDistance=distance-2.05f;
        s.aperture=key(GLFW_KEY_SPACE)?0:.029f;
        s.objects[0].material.normalScale=key(GLFW_KEY_N)?0:.82f;
        s.lights[1].intensity=Vec3{37,16,6}*(1+.07f*sinf(6*time)+.05f*sinf(11*time));
    }
    void render() override {
        auto* window=glfwGetCurrentContext();
        int w,h;
        glfwGetFramebufferSize(window,&w,&h);
        set->renderer.render(set->scene,w,h,time);
        if(capture) {
            saveFrame("Portrait.ppm",w,h);
            glfwSetWindowShouldClose(window,1);
        }
    }
    void shutdown() override { set.reset(); }
};
int main(int argc,char** argv) try {
    bool capture=argc>1 && std::string_view(argv[1])=="--capture";
    Portrait game(capture);
    Application app(game,1152,648,!capture);
    app.run();
} catch(const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
