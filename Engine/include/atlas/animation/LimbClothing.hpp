#pragma once
#include <atlas/render/Rig.hpp>
#include <atlas/Math/TwoBone.hpp>
#include <algorithm>
#include <cmath>

namespace atlas {
struct LimbClothing {
    static float soft(float t) {
        t=std::clamp(t,0.f,1.f);
        return t*t*(3-2*t);
    }
    static float bell(float t) { return expf(-t*t); }
    // A continuous surface from the shoulder cap around the elbow and
    // back inside the rolled cuff. Rings follow the actual limb lengths.
    struct Sleeve {
        static constexpr int sides=48,rows=94;
        static constexpr int pitch=sides+1;
        std::vector<Vertex3D> vertices;
        std::unique_ptr<Mesh3D> mesh;
        Vec3 shoulder,elbow,wrist;
        std::string arm,forearm;
        float side=1,compression=0;
        void init(const Rig& rig,const std::string& name,float sign) {
            side=sign;
            arm=name+"Arm";
            forearm=name+"ForeArm";
            shoulder=rig.bindPosition(arm);
            elbow=rig.bindPosition(forearm);
            wrist=rig.bindPosition(name+"Hand");
            vertices.resize(pitch*(rows+1));
            std::vector<unsigned> indices;
            for(int i=1;i<=rows;i++) for(int j=1;j<=sides;j++) {
                unsigned k=i*pitch+j;
                indices.insert(indices.end(),{k-pitch-1,k-pitch,k-1,k-1,k-pitch,k});
            }
            mesh=std::make_unique<Mesh3D>(vertices,indices);
        }
        void draw(Scene3D& s,const Rig& rig,const Matrix4& model,const Pose& pose) {
            Matrix4 upper=rig.attachment(arm),lower=rig.attachment(forearm);
            Vec3 hinge=rotateVector(upper,elbow)+Vec3{upper.at(0,3),upper.at(1,3),upper.at(2,3)};
            Vec3 a=rotateVector(upper,elbow-shoulder),b=rotateVector(lower,wrist-elbow);
            float length=sqrtf(a.dot(a));
            a=a.unit(); b=b.unit();
            float flex=std::clamp(1-a.dot(b),0.f,1.3f);
            float response=pose.dt<=0?1:1-expf(-pose.dt*(pose.wetness*6+16));
            compression+=response*(flex-compression);
            Vec3 out=rotateVector(upper,{side,0,0});
            out=(out-a*a.dot(out)).unit();
            Vec3 turn=a.cross(b);
            // Parallel transport the section without twisting at full extension.
            auto carry=[&](Vec3 n){return n+turn.cross(n)+turn.cross(turn.cross(n))*(1/std::max(.15f,1+a.dot(b)));};
            Vec3 endOut=carry(out);
            for(int i=0;i<=rows;i++) {
                float d=i<16?-.083f*cosf(.5f*3.141593f*i/16):
                    i<82?(length+.136f)*(i-16)/66.f:length+.136f;
                float cap=i<16?sinf(.5f*3.141593f*i/16):1;
                float along=d-length;
                float hem=std::max(0,i-82)/12.f;
                float rim=hem*3.141593f;
                float y=along+.011f*sinf(rim);
                float easing=.081f+.035f*flex;
                float t=std::clamp(.5f+.5f*y/easing,0.f,1.f);
                Vec3 center=hinge+a*y+(b-a)*(easing*t*t+std::max(0.f,y-easing));
                // Keep the outside of the elbow full as the inner fabric gathers.
                Vec3 axis=(a*(1-t)+b*t).unit();
                Vec3 u=out*(1-t)+endOut*t;
                u=(u-axis*u.dot(axis)).unit();
                Vec3 v=axis.cross(u);
                float radius=.076f-.017f*soft(d/.21f)-.006f*soft(along/.13f);
                radius+=.004f*bell((d-.065f)/.052f)+.005f*bell((along-.046f)/.041f);
                radius+=.008f*soft((along-.077f)/.012f)-.002f*bell((along-.076f)/.004f);
                radius-=.016f*(1-cosf(rim));
                for(int j=0;j<=sides;j++) {
                    float f=float(j)/sides,angle=6.2831853f*(j%sides)/sides;
                    float c=cosf(angle),sn=sinf(angle);
                    Vec3 n=u*c+v*sn;
                    float inside=n.dot(b-a);
                    float pressure=std::clamp(.46f+.58f*inside,0.f,1.f);
                    float crease=y*107+2.3f*sn+side*.83f*c+.52f*sinf(5*angle+y*25);
                    float fold=.0022f*sinf(74*d+2.7f*c)*sinf(3*angle+11*d)+.0016f*cosf(5*angle-9*d);
                    fold+=bell(y/.106f)*(.0026f+.0053f*compression*pressure)
                        *(.72f*sinf(crease)+.31f*sinf(crease*2+.6f));
                    fold*=soft((d+.033f)/.093f)*(1-.83f*soft((along-.073f)/.02f));
                    float outer=std::max(0.f,-inside)*bell(y/.072f);
                    float inner=std::max(0.f,inside)*bell(y/.066f);
                    float r=cap*(radius+fold+.017f*outer-.009f*inner);
                    float cuff=soft((along-.042f)/.035f);
                    Vec3 p=center+n*r+axis*(cuff*(.004f*sinf(3*angle)+.008f*c));
                    p=p+pose.clothForce*(.00032f*cap*bell((d-.16f)/.121f));
                    vertices[i*pitch+j]={p,n,f,d};
                }
            }
            for(int i=0;i<=rows;i++) for(int j=0;j<=sides;j++) {
                auto& vert=vertices[i*pitch+j];
                if(i==0) { vert.normal=a*(-1); continue; }
                auto along=vertices[std::min(i+1,rows)*pitch+j].position-vertices[(i-1)*pitch+j].position;
                auto across=vertices[i*pitch+(j+1)%sides].position-vertices[i*pitch+(j+sides-1)%sides].position;
                Vec3 n=across.cross(along);
                if(n.dot(n)>1.e-14f) vert.normal=n.unit();
            }
            mesh->updateVertices(vertices);
            Material3D mat;
            mat.color={.207f,.26f,.23f};
            mat.cloth=.71f; mat.roughness=.82f;
            s.objects.push_back({*mesh,model,mat});
            s.objects.back().boundsCenter=rotateVector(model,hinge)+Vec3{model.at(0,3),model.at(1,3),model.at(2,3)};
        }
    } sleeves[2];
    void init(Rig& rig,const std::string& suit) {
        for(int i=0;i<2;++i) {
            std::string name=i?"Right":"Left";
            float side=i?-1.f:1.f;
            sleeves[i].init(rig,name,side);
            Vec3 knee=rig.bindPosition(name+"Leg");
            rig.addCorrective(suit,name+"KneeFold",[=](Vec3 p,Vec3 n) {
                if(side*p.x<=0 || fabsf(p.y-knee.y)>.185f) return Vec3{};
                float x=(p.x-knee.x)*side,y=p.y-knee.y,z=p.z-knee.z;
                float back=soft(.5f-9*z);
                float wave=94*y+32*x+side*.37f+1.35f*sinf(35*x+26*y);
                float fold=(.005f*sinf(wave)+.0023f*sinf(wave*1.86f+.4f))*bell(y/.084f);
                float patella=.008f*bell(y/.049f)*bell(x/.044f)*soft(18*z);
                return n*(patella+(.0018f*bell(y/.087f)+fold)*(.2f+.8f*back));
            });
        }
    }
    void draw(Scene3D& s,const Rig& rig,const Matrix4& model,const Pose& pose) {
        for(auto& sleeve:sleeves) sleeve.draw(s,rig,model,pose);
    }
    void bend(const Rig& rig,Pose& pose) {
        for(auto name:{std::string("Left"),std::string("Right")}) {
            Vec3 hip=rig.bindPosition(name+"UpLeg"),knee=rig.bindPosition(name+"Leg");
            Vec3 shin=rotateVector(pose.joints.at(name+"Leg"),rig.bindPosition(name+"Foot")-knee);
            float flex=1-(knee-hip).unit().dot(shin.unit());
            pose.expressions[name+"KneeFold"]=soft((flex-.01f)/.94f);
        }
    }
};
}
