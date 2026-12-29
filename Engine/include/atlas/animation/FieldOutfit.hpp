#pragma once
#include <atlas/render/Rig.hpp>
#include <atlas/scene/FieldPack.hpp>
#include <algorithm>
#include <cmath>

namespace atlas {
// Tailored shell in the character's bind space. Each panel follows the same
// spine palette as the base layer, including the raised collar and webbing.
struct FieldOutfit {
    struct Ring {float y,x,back,front;};
    static constexpr Ring pattern[]={
        {.962f,.19f,-.132f,.177f},{.974f,.19f,-.132f,.177f},
        {1.01f,.19f,-.121f,.18f},{1.09f,.173f,-.088f,.182f},
        {1.16f,.177f,-.09f,.192f},{1.22f,.19f,-.096f,.217f},
        {1.275f,.195f,-.106f,.233f},{1.34f,.194f,-.111f,.18f},
        {1.42f,.185f,-.106f,.139f},{1.47f,.157f,-.088f,.104f},
        {1.493f,.11f,-.082f,.094f},{1.515f,.104f,-.08f,.095f},
        {1.53f,.105f,-.081f,.094f},{1.533f,.092f,-.071f,.086f},
        {1.464f,.079f,-.052f,.066f}};
    struct Panel {
        std::vector<Vertex3D> bind,current;
        std::vector<unsigned> indices;
        std::unique_ptr<Mesh3D> mesh;
        void upload() {
            current=bind;
            mesh=std::make_unique<Mesh3D>(bind,indices);
        }
    };
    Panel shell,trim,zip,flaps,wool;
    FieldPack pack;
    FieldPack::Motion motion;
    static float soft(float x) {return copysignf(powf(fabsf(x),.76f),x);}
    static Vec3 knot(int i,float a,float extra) {
        auto [y,x,b,f]=pattern[i];
        float dy=i<10?.005f*sinf(6*a+i*.67f):0;
        return {(x+extra)*soft(sinf(a)),y+dy,(b+f)*.5f+((f-b)*.5f+extra)*soft(cosf(a))};
    }
    static Vec3 point(float row,float a,float extra) {
        row=std::clamp(row,0.f,10.f);
        int i=std::min(int(row),9);
        float t=row-i;
        Vec3 p=knot(i,a,extra),q=knot(i+1,a,extra);
        Vec3 v=(q-knot(std::max(i-1,0),a,extra))*.5f;
        Vec3 w=(knot(i+2,a,extra)-p)*.5f;
        Vec3 pos=p+(q-p)*(t*t*(3-2*t))+v*(t*(1-t)*(1-t))-w*(t*t*(1-t));
        // Sample matching folds for the shell, seams, pockets and straps.
        float waist=std::max(0.f,1.f-fabsf(pos.y-1.11f)*6.f);
        float fold=.0036f*waist*sinf(106*pos.y+3*sinf(3*a)+1.4f*cosf(5*a));
        return pos+Vec3{sinf(a),0,cosf(a)}*fold;
    }
    void strip(Panel& part,int lo,int hi,float a,float b,float extra,int segments) {
        size_t first=part.bind.size();
        constexpr int divisions=5;
        for(int r=0;r<=(hi-lo)*divisions;r++) for(int j=0;j<=segments;j++) {
            float i=lo+float(r)/divisions;
            float u=float(j)/segments,theta=std::lerp(a,b,u);
            auto p=point(i,theta,extra);
            auto across=point(i,theta+.001f,extra)-point(i,theta-.001f,extra);
            auto up=point(i+.04f,theta,extra)-point(i-.04f,theta,extra);
            auto n=(across.cross(up)*1000.f).unit();
            part.bind.push_back({p,n,u,p.y});
            if(r && j) {
                unsigned k=unsigned(first+r*(segments+1)+j),w=segments+1;
                part.indices.insert(part.indices.end(),{k-w-1,k-w,k-1,k-1,k-w,k});
            }
        }
    }
    // Rounded shoulder pads and hardware in the rest pose.
    static void pocket(Panel& part,Vec3 center,Vec3 size) {
        auto shape=[](float a){return copysignf(powf(fabsf(a),.34f),a);};
        auto surface=[&](float a,float b) {
            float belt=shape(cosf(b));
            return center+Vec3{size.x*shape(sinf(a))*belt,size.y*shape(sinf(b)),
                size.z*shape(cosf(a))*belt};
        };
        for(int i=0;i<=8;i++) for(int j=0;j<=16;j++) {
            float a=(j/16.f-.5f)*6.283185f+3.141593f,b=(i/8.f-.5f)*3.141592f;
            Vec3 q=surface(a,b);
            Vec3 n;
            if(i==0 || i==8) {
                n={0,i==0?-1.f:1.f,0};
                q=center+n*size.y;
            } else {
                auto across=surface(a+.02f,b)-surface(a-.02f,b);
                auto up=surface(a,b+.02f)-surface(a,b-.02f);
                n=(across.cross(up)*10000.f).unit();
            }
            unsigned k=part.bind.size();
            part.bind.push_back({q,n,j/16.f,q.y});
            if(i && j) part.indices.insert(part.indices.end(),{k-18,k-17,k-1,k-1,k-17,k});
        }
    }
    // Draped wool cowl with a doubled upper edge and bias-cut folds.
    static Vec3 drape(float a,float t) {
        float front=std::max(0.f,cosf(a-.27f));
        float drop=front*front*(.086f-.052f*t);
        float y=1.437f+.128f*t-drop+.009f*sinf(3*a+1.6f*t)+.004f*sinf(7*a-2*t);
        float fold=.007f*sinf(22*t+2.7f*sinf(2*a+t))+.0028f*sinf(43*t-3*a);
        float radius=.144f-.044f*t+fold*(1-.79f*t*t)+.006f*sinf(5*a+4*t);
        return {sinf(a)*radius,y,.009f+cosf(a)*(radius+.086f*(1-t)*front)};
    }
    void collar() {
        for(int i=0;i<=60;i++) for(int j=0;j<=128;j++) {
            float u=j/128.f,t=i/52.f,a=(u-.5f)*6.283185f;
            float turn=std::max(t-1.f,0.f)*6.5f;
            t=std::min(t,1.f);
            auto p=drape(a,t);
            p.x-=sinf(a)*.021f*turn;
            p.z-=cosf(a)*.021f*turn;
            p.y+=.003f*sinf(turn*3.14159f)-.048f*turn;
            auto along=drape(a+.01f,t)-drape(a-.01f,t);
            auto up=drape(a,t+.005f)-drape(a,t-.005f);
            auto n=(along.cross(up)*1000.f).unit();
            if(i>52) n=n*(-1.f);
            unsigned k=wool.bind.size();
            wool.bind.push_back({p,n,u,t});
            if(i && j) wool.indices.insert(wool.indices.end(),{k-130,k-129,k-1,k-1,k-129,k});
        }
    }
    FieldOutfit() {
        collar();
        strip(shell,0,10,0,6.283185f,0,96);
        strip(trim,0,1,0,6.283185f,.002f,80);
        strip(trim,0,10,-.033f,.033f,.003f,6);
        strip(zip,0,10,-.006f,.006f,.005f,2);
        for(float s:{-1.f,1.f}) {
            strip(flaps,2,4,s*.21f,s*.9f,.008f,14);
            strip(trim,3,4,s*.21f,s*.27f,.011f,4);
            strip(flaps,5,6,s*.17f,s*.69f,.005f,14);
            strip(flaps,6,7,s*.17f,s*.69f,.005f,14);
            strip(trim,5,7,s*.65f,s*.68f,.008f,3);
            strip(zip,6,7,s*.653f,s*.662f,.01f,2);
            strip(trim,1,9,s*2.15f,s*2.22f,.004f,4);
        }
        for(float s:{-1.f,1.f}) {
            strip(trim,3,9,s*.52f,s*.83f,.017f,12);
            pocket(trim,{s*.124f,1.456f,.012f},{.026f,.036f,.105f});
            pocket(zip,point(6,.36f*s,.014f),{.005f,.005f,.004f});
            for(float angle:{.54f,.81f})
                strip(zip,5,6,s*angle,s*(angle+.017f),.021f,2);
        }
        for(auto p:{&shell,&trim,&zip,&flaps,&wool}) p->upload();
    }
    void draw(Scene3D& scene,const Rig& rig,Matrix4 model,Vec3 force,float time) {
        Matrix4 joints[]={rig.attachment("Hips"),rig.attachment("Spine"),rig.attachment("Spine1"),rig.attachment("Spine2")};
        auto drawPanel=[&](Panel& part,Vec3 color,float metallic) {
            for(size_t i=0;i<part.bind.size();i++) {
                auto src=part.bind[i];
                auto p=src.position;
                float t=std::clamp((p.y-.96f)*7.5f,0.f,3.f);
                int k=std::min(int(t),2);
                float blend=t-k;
                auto apply=[&](Vec3 v,float w) {
                    auto transform=[&](const Matrix4& m) {
                        auto row=[&](int j){return m.at(j,0)*v.x+m.at(j,1)*v.y+m.at(j,2)*v.z+m.at(j,3)*w;};
                        return Vec3{row(0),row(1),row(2)};
                    };
                    return transform(joints[k])*(1-blend)+transform(joints[k+1])*blend;
                };
                float hem=std::max(0.f,1-t*.58f);
                if(&part==&wool) {
                    float wind=(1-src.v)*.00096f;
                    p=p+force*wind+src.normal*(.001f*sinf(time*3+src.u*24));
                } else p=p+force*(hem*.002f)+src.normal*(.003f*sinf(p.y*79+p.x*25+p.z*18+hem*sinf(time*3)));
                part.current[i].position=apply(p,1);
                part.current[i].normal=apply(src.normal,0);
            }
            part.mesh->updateVertices(part.current);
            Material3D mat{color,metallic,metallic>.5f?.38f:.86f,{},.76f};
            mat.cloth=metallic>.5f?0:(&part==&wool?.59f:.46f);
            if(metallic<.5f) mat.grain=0;
            scene.objects.push_back({*part.mesh,model,mat});
        };
        drawPanel(wool,{.234f,.057f,.031f},0);
        drawPanel(shell,{.169f,.175f,.105f},0);
        drawPanel(trim,{.082f,.074f,.046f},0);
        drawPanel(flaps,{.135f,.14f,.086f},0);
        drawPanel(zip,{.42f,.29f,.126f},.76f);
        pack.submit(scene,motion,model*joints[2]*Matrix4::translation(0,1.22f,-.187f),time);
    }
};
}
