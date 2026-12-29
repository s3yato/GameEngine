#pragma once
#include <atlas/animation/MotionClip.hpp>
#include <atlas/animation/Stride.hpp>

namespace atlas {
// Bake one cycle with the engine's foot placement solver. All walkers share
// these immutable GPU buffers and a single set of textures and bind data.
class Promenade {
    using M=Matrix4;
    static constexpr float clip[]={
#include "../../assets/people/Walk.inc"
    };
    static constexpr int steps=36;
    static constexpr const char* names[]={"base","female_casualsuit01","high-poly","ponytail01"};
    struct Frame {
        std::array<std::unique_ptr<Mesh3D>,4> meshes;
        float altitude;
    };
    Rig walker{ATLAS_WALKER_MODEL};
    std::array<Frame,steps+2> poses;
    std::array<Material3D,4> materials;
    double time=0;
public:
    Promenade() {
        for(int i=0;i<4;i++) materials[i]=walker.material(names[i]);
        materials[1].saturation=.32f;
        materials[1].roughness=.83f;
        materials[3].alphaCutoff=.29f;
        materials[3].roughness=.74f;
        for(int sample=0;sample<steps+2;sample++) {
            auto& frame=poses[sample];
            Pose pose;
            float walk=sample<steps?1.f:0.f;
            float phase=float(sample)/steps;
            auto angles=MotionClip<18>::sample(clip,phase);
            auto& j=pose.joints;
            j["Hips"]=M::rotationY(angles[0]*walk)*M::rotationZ(angles[1]*.55f*walk);
            j["Spine"]=M::rotationY((angles[2]-angles[0])*walk)*M::rotationX(1+angles[3]*walk);
            j["Head"]=M::rotationY(walk?-angles[2]*.74f:sample==steps?14.f:-8.f);
            for(float side:{1.f,-1.f}) {
                int k=side>0?4:9;
                std::string joint=side>0?"Left":"Right";
                bool gesture=sample==steps && side>0;
                float bend=walk?angles[k+4]:gesture?88.f:18.f;
                j[joint+"Arm"]=M::rotationX(3+angles[k+3]*walk)*M::rotationZ(-34*side);
                j[joint+"ForeArm"]=M::rotationZ(39*side)*M::rotationY(-side*(gesture?26:2))
                    *M::rotationX(43-bend)*M::rotationZ(-44*side);
            }
            Stride gait;
            frame.altitude=gait.apply(walker,pose,{},{},0,phase,walk,0,0,0,0,[](float,float){return 0.f;});
            walker.evaluate(pose);
            for(int i=0;i<4;i++) frame.meshes[i]=walker.bakePart(names[i]);
        }
    }

    void submit(Scene3D& s,Vec3 eye,float dt) {
        time+=dt;
        if(std::abs(eye.x)>50 || std::abs(eye.z)>85) return;
        static constexpr Vec3 coats[]={{2.6f,.68f,.36f},{.32f,.92f,1.42f},{.41f,.32f,.28f},
            {1.88f,1.73f,1.37f},{.69f,.25f,.54f},{.35f,.83f,.52f},{2.1f,1.34f,.45f}};
        auto place=[&](int id,Vec3 pos,int index,float yaw,float scale) {
            Vec3 delta=pos-eye;
            if(delta.dot(delta)>44*44) return;
            auto& pose=poses[index];
            float width=scale*(.95f+.042f*(id%5));
            M body=M::translation(pos.x,.136f+pose.altitude*scale,pos.z)*M::rotationY(yaw)*M::scale(width,scale,width);
            for(int i=0;i<4;i++) {
                if(i==2 && delta.dot(delta)>15*15) continue;
                auto material=materials[i];
                if(i==0) material.color=Vec3{1,.94f,.87f}*(.43f+.19f*(id%4));
                if(i==1) material.color=coats[id%7];
                if(i==3) material.color=id%3==0?Vec3{.33f,.21f,.19f}:id%3==1?Vec3{1.37f,.87f,.49f}:Vec3{.78f,.51f,.31f};
                s.objects.push_back({*pose.meshes[i],body,material,i!=2 && delta.dot(delta)<23*23,
                    pos+Vec3{0,1.06f,0},{.72f,1.06f,.72f},false,unsigned(20000+4*id+i)});
            }
        };
        // Capsule-shaped routes in the gap between palms and cafe furniture.
        constexpr float radius=.294f,span=30.f,arc=3.141593f*radius;
        for(int block=0;block<4;block++) {
            float x=block%2?1.f:-1.f,z=block<2?-1.f:1.f;
            for(int i=0;i<4;i++) {
                int id=block*6+i;
                float scale=.93f+.026f*((id*7)%6);
                double distance=time*(1.16+.027*block)+block*6.82+i*15.46+(i==1?1.31:0)+4.69;
                float path=float(fmod(distance,2*(span+arc)));
                float dir=path>=span+arc?-1.f:1.f;
                if(dir<0) path-=span+arc;
                float turn=std::max(0.f,path-span)/radius;
                Vec3 pos{x*7.74f+dir*radius*cosf(turn),0,
                         z*24+dir*(std::min(path,span)-span*.5f+radius*sinf(turn))};
                int sample=int(fmod(distance/(scale*Stride::lengthAt(0))+.173*id,1.)*steps);
                place(id,pos,sample,(dir<0?180.f:0.f)-57.29578f*turn,scale);
            }
            for(int i=0;i<2;i++) {
                float heading=i?177.f:8.f;
                place(block*6+4+i,{x*(8.92f-.22f*i),0,z*(block%2?30.7f:16.87f)+i*.975f-.486f},
                      steps+i,heading+3.4f*sinf(float(time)*1.13f+i),i?.954f:1.034f);
            }
        }
    }
};
}
