#include <atlas/scene/FieldPack.hpp>
#include <atlas/render/SurfaceBVH.hpp>
#include <array>
#include <numbers>

namespace atlas {
namespace {
constexpr float pi=std::numbers::pi_v<float>;
float rounded(float x,float power=.51f) {return std::copysign(std::pow(std::abs(x),power),x);}
struct Pattern {
    std::vector<Vertex3D> vertices;
    std::vector<unsigned> indices;

    void grid(int cols,int rows,auto position,bool reverse=false) {
        for(int j=0;j<=rows;j++) for(int i=0;i<=cols;i++) {
            float u=float(i)/cols,v=float(j)/rows;
            auto p=position(u,v);
            auto du=position(std::min(u+.002f,1.f),v)-position(std::max(u-.002f,0.f),v);
            auto dv=position(u,std::min(v+.002f,1.f))-position(u,std::max(v-.002f,0.f));
            auto n=du.cross(dv)*(reverse?-1e7f:1e7f);
            if(n.dot(n)<1e-12f) n={0,v<.5f?-1.f:1.f,0};
            unsigned k=unsigned(vertices.size()),w=cols+1;
            vertices.push_back({p,n.unit(),u,v});
            if(i && j) {
                unsigned a=k-1,b=k-w;
                if(reverse) std::swap(a,b);
                indices.insert(indices.end(),{k-w-1,b,a,a,b,k});
            }
        }
    }
    void gusset(Vec3 c,Vec3 r,float crease,int around=40,int rows=18) {
        // Evenly spaced samples along the height with eased top/bottom edges.
        grid(around,rows,[=](float u,float v) {
            float a=u*2*pi,h=-cosf(v*pi);
            float belt=std::pow(std::max(0.f,1.f-h*h*h*h),.24f);
            float x=rounded(sinf(a),.58f),z=rounded(cosf(a),.58f);
            float wrinkle=sinf(14*h+3*x+2*z)+.48f*sinf(31*h-6*x+z);
            float pinch=.4f+.55f*std::abs(x)+.24f*sinf(8*a+3*h);
            float fold=crease*wrinkle*pinch;
            return c+Vec3{belt*x*(r.x+fold)*(1.f-.041f*h),h*r.y+.31f*fold*belt,
                          belt*z*(r.z+fold+.003f*sinf(x*6+4*h))};
        });
    }
    void tube(Vec3 a,Vec3 b,float ra,float rb,int sides=8) {
        auto axis=(b-a).unit();
        auto right=axis.cross(std::abs(axis.y)>.9f?Vec3{1,0,0}:Vec3{0,1,0}).unit();
        auto up=axis.cross(right);
        grid(sides,1,[&](float u,float v){
            return a+(b-a)*v+(right*cosf(2*pi*u)+up*sinf(2*pi*u))*std::lerp(ra,rb,v);
        });
    }
    void edge(int segments,float radius,auto curve,int sides=6) {
        for(int j=0;j<segments;j++)
            tube(curve(float(j)/segments),curve(float(j+1)/segments),radius,radius,sides);
    }
    // A ribbon with a round bound edge, oriented across local X.
    void strap(int segments,float width,auto curve) {
        grid(4,segments,[=](float u,float v){
            return curve(v)+Vec3{(u-.5f)*width,0,.0013f*cosf(2*pi*u)};
        },true);
        for(float s:{-1.f,1.f}) edge(segments,.00125f,[=](float t){
            return curve(t)+Vec3{s*width*.5f,0,.0011f};
        },4);
    }
};
Vec3 centerOf(const Matrix4& m) {return {m.at(0,3),m.at(1,3),m.at(2,3)};}
Vec3 localVector(const Matrix4& m,Vec3 v) {
    auto axis=[&](int i){return m.at(0,i)*v.x+m.at(1,i)*v.y+m.at(2,i)*v.z;};
    return {axis(0),axis(1),axis(2)};
}
}

FieldPack::FieldPack() {
    std::array<Pattern,Count> parts;
    auto& canvas=parts[Cloth];
    auto& trim=parts[Harness];
    auto& metal=parts[Metal];
    auto& hide=parts[Hide];
    auto& welt=parts[Thread];
    auto& roll=parts[Roll];
    canvas.gusset({0,.014f,.011f},{.154f,.191f,.098f},.0041f,64,32);
    hide.gusset({0,-.119f,.009f},{.155f,.048f,.098f},.0016f);
    canvas.gusset({0,-.043f,-.077f},{.135f,.09f,.046f},.0034f,48,22);
    // Convex lid with two indentations under the compression straps.
    auto lid=[](float u,float v) {
        float a=(u-.5f)*2;
        float falloff=std::exp(-std::pow((std::abs(a)-.58f)*8,2.f));
        float r=.015f*(1.f-a*a)-falloff*.009f+.0028f*sinf(11*a+2*v);
        float depth=.092f+.014f*sinf(pi*v)+r;
        float y=.049f+.165f*v-.024f*(1-a*a)*(1-v)+.003f*sinf(5*a+2*v);
        return Vec3{.161f*rounded(a,.88f),y,-depth+.086f*std::pow(v,5.f)+.082f*std::pow(a,8.f)};
    };
    parts[Flap].grid(56,24,lid,true);
    for(float side:{0.f,1.f})
        trim.edge(18,.0038f,[=](float t){return lid(side,t);});
    hide.grid(56,4,[=](float u,float v){return lid(u,.085f*v)+Vec3{0,0,-.002f};},true);
    welt.edge(48,.0011f,[=](float t){return lid(t,.07f)+Vec3{0,0,-.004f};});
    trim.edge(24,.005f,[](float t){
        return Vec3{.064f*cosf(t*pi),.198f+.046f*sinf(pi*t),.046f};
    });
    // Embossed hide patch and a two-peak embroidered emblem.
    hide.gusset({0,.121f,-.122f},{.045f,.025f,.005f},0,20,8);
    Vec3 peak[]={{-.032f,.112f,-.133f},{-.011f,.134f,-.133f},{.009f,.112f,-.133f},
                 {.019f,.125f,-.133f},{.031f,.112f,-.133f}};
    for(int i=1;i<5;i++) welt.tube(peak[i-1],peak[i],.0018f,.0018f);
    welt.tube(peak[0],peak[4],.0012f,.0012f);
    for(float side:{-1.f,1.f}) {
        float x=.097f*side;
        auto loadStrap=[=](float t){
            float v=std::clamp((t-.36f)/.64f,0.f,1.f);
            auto anchor=lid(.5f+side*.282f,v);
            if(t<.36f) return Vec3{x,std::lerp(-.066f,anchor.y,t/.36f),std::lerp(-.132f,anchor.z-.01f,t/.36f)};
            return Vec3{x,anchor.y,anchor.z-.01f};
        };
        trim.strap(32,.024f,loadStrap);
        hide.strap(10,.02f,[=](float t){
            return Vec3{x+.002f*side*sinf(4*t),-.094f+.099f*t,-.139f+.007f*t};
        });
        // Sliding brass loop, pin and leather keeper.
        for(float a:{-1.f,1.f}) {
            float y=a*.015f-.003f;
            metal.tube({x-.016f,y,-.138f},{x+.016f,y,-.138f},.003f,.003f);
            metal.tube({x+a*.016f,-.018f,-.138f},{x+a*.016f,.012f,-.138f},.003f,.003f);
        }
        metal.tube({x,-.021f,-.141f},{x,.006f,-.141f},.0016f,.0016f);
        metal.tube({x,-.078f,-.135f},{x,-.078f,-.144f},.004f,.0036f);
        hide.tube({x-.013f,-.048f,-.142f},{x+.013f,-.048f,-.142f},.004f,.004f);
        canvas.gusset({side*.156f,-.056f,-.013f},{.037f,.086f,.067f},.002f);
        trim.gusset({side*.156f,.019f,-.013f},{.0375f,.011f,.068f},0,28,8);
        // Pleated edge of the large outside pocket.
        trim.edge(20,.0028f,[=](float t) {
            return Vec3{side*(.129f-.029f*std::pow(1-t,6.f)),-.124f+.16f*t,-.104f+.013f*std::pow(2*t-1,4.f)};
        });
    }
    // Enamel flask with spun shoulder, screw cap and steel retaining loop.
    Vec3 bottle{.166f,.022f,-.027f};
    Vec3 up{0,1,0};
    auto& flask=parts[Enamel];
    flask.tube(bottle-up*.041f,bottle+up*.061f,.037f,.037f,24);
    flask.tube(bottle+up*.061f,bottle+up*.078f,.037f,.022f,24);
    metal.tube(bottle+up*.078f,bottle+up*.084f,.022f,.022f,20);
    trim.tube(bottle+up*.084f,bottle+up*.103f,.024f,.024f,24);
    trim.tube(bottle+up*.103f,bottle+up*.104f,.024f,.0001f,24);
    metal.edge(12,.0023f,[=](float t) {
        return bottle+Vec3{.017f*cosf(pi*t),.103f+.019f*sinf(pi*t),0};
    });
    // Rolled groundsheet. Ends have a visible spiral and the cloth is
    // compressed beneath the two belts.
    auto bedding=[](float u,float v,float extra=0.f) {
        float a=u*2*pi,x=v*.413f-.2065f;
        float r=.053f-.009f*expf(-std::pow((fabsf(x)-.122f)*51.f,2.f))
                +.0022f*sinf(a*4+x*6)+.0018f*cosf(a*9-x*15)+extra;
        return Vec3{x,-.171f+r*cosf(a)+.0027f*sinf(x*31),-.066f-r*sinf(a)};
    };
    roll.grid(32,44,[&](float u,float v){return bedding(u,v);},true);
    for(float side:{-1.f,1.f}) {
        roll.grid(32,3,[&](float u,float v){
            auto p=bedding(u,side>0?1.f:0.f);
            Vec3 center{p.x,-.171f,-.066f};
            return center+(p-center)*v;
        },side<0);
        trim.edge(64,.0026f,[=](float t){
            float a=t*7.8f*pi,r=.004f+t*.046f;
            return Vec3{side*.207f,-.171f+r*cosf(a),-.066f+r*sinf(a)};
        },4);
        trim.grid(32,4,[=](float u,float v){
            return bedding(u,.5f+(.122f*side+(v-.5f)*.026f)/.413f,.003f);
        },true);
        hide.strap(10,.021f,[=](float t) {
            return Vec3{.122f*side,-.17f+t*.077f,-.116f-.006f*sinf(t*pi)};
        });
    }
    // A small pull loop pivots separately from the load.
    metal.tube({-.049f,.035f,-.128f},{-.049f,.032f,-.145f},.005f,.004f);
    parts[Tab].edge(20,.003f,[](float t){
        return Vec3{-.049f+.009f*sinf(2*pi*t),.012f+.021f*cosf(2*pi*t),-.145f};
    });
    materials[Cloth]={{.39f,.189f,.077f},0,.83f};
    materials[Flap]={{.48f,.265f,.109f},0,.75f};
    materials[Harness]={{.073f,.062f,.044f},0,.77f};
    materials[Hide]={{.159f,.057f,.024f},0,.49f};
    materials[Roll]={{.096f,.171f,.152f},0,.78f};
    materials[Metal]={{.72f,.496f,.21f},.74f,.34f};
    materials[Enamel]={{.062f,.247f,.263f},.41f,.25f};
    materials[Thread]={{.89f,.68f,.39f},0,.7f};
    materials[Tab]={{.88f,.14f,.032f},0,.71f};
    // Bake proximity shadows from the entire assembled load, including
    // between different materials. All geometry is rigid after upload.
    std::vector<Vertex3D> vertices;
    std::vector<unsigned> indices;
    for(auto& part:parts) {
        for(auto i:part.indices) indices.push_back(unsigned(vertices.size())+i);
        vertices.insert(vertices.end(),part.vertices.begin(),part.vertices.end());
    }
    SurfaceBVH tree(vertices,indices);
    for(int i=0;i<Count;i++) {
        auto& part=parts[i];
        if(i==Cloth || i==Flap || i==Roll || i==Harness) {
            materials[i].finish=Finish3D::Canvas;
            materials[i].cloth=.28f;
        } else if(i==Hide) materials[i].finish=Finish3D::Leather;
        mesh[i]=std::make_unique<Mesh3D>(part.vertices,part.indices);
        if(materials[i].finish==Finish3D::Standard) continue;
        std::vector<Vec3> rest;
        std::vector<float> access;
        for(auto& vertex:part.vertices) {
            rest.push_back(vertex.position);
            access.push_back(tree.visibility(vertex.position,vertex.normal,.042f));
        }
        mesh[i]->setRestPositions(rest,access);
    }
}

void FieldPack::submit(Scene3D& scene,Motion& motion,const Matrix4& socket,float seconds) const {
    using M=Matrix4;
    auto d=localVector(socket,motion.load.sample(centerOf(socket),seconds));
    auto frame=socket*M::translation(.39f*d.x,.73f*d.y,std::min(.003f,.32f*d.z))
        *M::translation(0,.16f,0)*M::rotationZ(178*d.x)*M::rotationX(-116*d.z)
        *M::translation(0,-.16f,0);
    auto pivot=frame*M::translation(-.049f,.033f,-.145f);
    auto p=localVector(pivot,motion.pendant.sample(centerOf(pivot),seconds,19.f,.32f,.043f));
    auto tab=pivot*M::rotationZ(873*p.x)*M::rotationX(std::max(0.f,-812*p.z))
        *M::translation(.049f,-.033f,.145f);
    for(int i=0;i<Count;i++)
        scene.objects.push_back({*mesh[i],i==Tab?tab:frame,materials[i]});
}
}
