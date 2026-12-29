#include <atlas/Math/DualQuaternion.hpp>
#include <atlas/Math/TwoBone.hpp>
#include <iostream>
#include <atlas/animation/LoadSuspension.hpp>
#include <atlas/render/SurfaceBVH.hpp>

using namespace atlas;
using M=Matrix4;
void near(Vec3 a,Vec3 b) {
    auto error=a-b;
    if(!(error.dot(error)<1e-10f)) throw std::runtime_error("Rigid skinning error");
}
int main() {
    LoadSuspension pack;
    for(int i=0;i<60;i++) near(pack.sample({i/60.f,0,0},i/60.f),{});
    Vec3 impulse=pack.sample({1.02f,0,0},1);
    if(!(impulse.x<0 && impulse.x>=-.028f)) throw std::runtime_error("Incorrect load response");
    near(pack.sample({1.02f,0,0},1),impulse);
    for(int i=61;i<=120;i++) pack.sample({1.02f,0,0},i/60.f);
    near(pack.sample({1.02f,0,0},2),{});
    pack.sample({1.06f,0,0},2.02f);
    near(pack.sample({5,0,0},2.04f),{});
    Vertex3D patch[]={{{-1,0,-1}},{{1,0,-1}},{{1,0,1}},{{-1,0,1}}};
    unsigned faces[]={0,1,2,2,3,0};
    SurfaceBVH floor(patch,faces);
    if(std::abs(floor.trace({0,.5f,0},{0,-1,0},2)-.5f)>1.e-6f ||
       floor.trace({1,.5f,0},{0,-1,0},2)!=.5f ||
       floor.trace({2,.5f,0},{0,-1,0},2)!=2 ||
       floor.visibility({0,.001f,0},{0,-1,0},.1f)>.12f ||
       floor.visibility({0,.001f,0},{0,1,0},.1f)!=1)
        throw std::runtime_error("Incorrect surface visibility");
    Vec3 point{.18f,.34f,.09f},origin{.1f,1.3f,-.21f};
    for(float a:{-180.f,-130.f,-61.f,0.f,37.f,126.f,179.99f,180.f})
        for(float b:{-177.f,-61.f,0.f,93.f,148.f}) {
            auto rotation=M::rotationX(a)*M::rotationY(b)*M::rotationZ(b-a);
            DualQuaternion q;
            if(!q.setRigid(M::translation(origin.x,origin.y,origin.z)*rotation))
                throw std::runtime_error("Rejected rotation");
            q.normalize();
            near(q.rotate(point),rotateVector(rotation,point));
            near(q.transform(point),rotateVector(rotation,point)+origin);
        }
    DualQuaternion p,q;
    if(p.setRigid(M::scale(1,1.1f,1)) || p.setRigid(M::scale(1,-1,1)))
        throw std::runtime_error("Nonrigid palette");
    auto twist=[&](float a) {
        return M::translation(origin.x,origin.y,origin.z)*M::rotationX(a)
            *M::translation(-origin.x,-origin.y,-origin.z);
    };
    float minRadius=1;
    for(float angle:{10.f,90.f,148.f,178.f}) {
        p.setRigid(twist(0));
        q.setRigid(twist(angle));
        for(int i=0;i<=100;i++) {
            float u=i*.01f;
            DualQuaternion blend;
            blend.add(p,1-u,q);
            blend.add(q,u,q);
            blend.normalize();
            near(blend.transform(origin),origin);
            auto delta=blend.transform(origin+Vec3{0,.06f,0})-origin;
            float radius=sqrtf(delta.dot(delta));
            if(!(fabsf(radius-.06f)<1.e-6f)) throw std::runtime_error("Pinched joint");
            minRadius=std::min(minRadius,radius);
        }
    }
    // A twist straddling a quaternion sign change must take the short arc.
    p.setRigid(twist(115));
    q.setRigid(twist(-115));
    DualQuaternion blend;
    blend.add(p,.5f,p);
    blend.add(q,.5f,p);
    blend.normalize();
    near(blend.transform(origin+Vec3{0,1,0}),origin+Vec3{0,-1,0});
    std::cout<<"Minimum radius "<<minRadius<<" m\n";
}
