#pragma once
#include <atlas/Math/Vec3.hpp>
#include <array>
#include <algorithm>
#include <vector>

namespace atlas {
// Local coordinates relative to the suspension frame, in metres.
// The driveline stays rigid. The outer rails yield before the occupant cell.
class CrushFrame {
    struct Node { Vec3 rest,p,v,force; float invMass; };
    struct Beam { int a,b; float initial,length,k,yield; bool broken=false; float fatigue=0; };
    std::array<Node,99> nodes{};
    std::vector<Beam> beams;
    struct Fold {Vec3 center,axis;float amplitude;};
    std::vector<Fold> folds;
    static constexpr int index(int x,int y,int z) { return x+3*y+9*z; }
    static constexpr float dt=1.f/480;
    float remaining=0,carry=0;
    void integrate() {
        for(auto& n:nodes) n.force=n.v*(-82.f);
        for(auto& b:beams) {
            if(b.broken) continue;
            auto& a=nodes[b.a];
            auto& c=nodes[b.b];
            Vec3 d=c.p-a.p;
            float len=std::sqrt(d.dot(d));
            if(len<1e-5f) continue;
            Vec3 axis=d*(1/len);
            float extension=len-b.length;
            float limit=b.yield*b.initial;
            if((len>b.initial*1.48f || b.fatigue>.68f) && b.yield<.09f) {
                b.broken=true;
                // Bound the fold by the shortening of the failed rail.
                float shortening=std::max(0.f,b.initial-len);
                auto center=(a.rest+c.rest)*.5f;
                folds.push_back({center,(c.rest-a.rest).unit(),std::min(.095f,.28f*shortening)});
                ++fractures;
                continue;
            }
            if(std::abs(extension)>limit) {
                float slip=extension-std::copysign(limit,extension);
                float before=b.length;
                b.length=std::clamp(b.length+.45f*slip,.26f*b.initial,1.42f*b.initial);
                b.fatigue+=std::abs(b.length-before)/b.initial;
            }
            auto f=axis*(b.k*(len-b.length)+95.f*(c.v-a.v).dot(axis));
            a.force=a.force+f;
            c.force=c.force-f;
        }
        for(auto& n:nodes) if(n.invMass>0) {
            n.v=n.v+n.force*(dt*n.invMass);
            n.p=n.p+n.v*dt;
            auto off=n.p-n.rest;
            float r=std::sqrt(off.dot(off));
            if(r>.83f) {n.p=n.rest+off*(.83f/r); n.v={};}
        }
    }
public:
    // Compare glazing spans after deformation. Rigid motion leaves lengths unchanged.
    static bool paneFails(Vec3 rest,Vec3 current,float strain=.055f) {
        float length2=rest.dot(rest);
        if(length2<.0004f) return false;
        float actual=current.dot(current);
        return actual>length2*(1+strain)*(1+strain) || actual<length2*(1-strain)*(1-strain);
    }
    unsigned fractures=0,revision=0;
    Vec3 offset(unsigned i) const {return nodes.at(i).p-nodes.at(i).rest;}
    // Local sheet buckling around a failed link. The wavy flange opens
    // under tension at a cut, while nearby intact panels keep their binding.
    float buckle(Vec3 p) const {
        float strongest=0;
        for(auto& fold:folds) {
            Vec3 d=p-fold.center;
            float radius=d.dot(d);
            if(radius>.49f) continue;
            float wave=std::sin(34.f*d.dot(fold.axis)+4.f*d.y);
            float offset=fold.amplitude*wave*(1-radius/.49f);
            if(std::abs(offset)>std::abs(strongest)) strongest=offset;
        }
        return strongest;
    }
    void hitNode(unsigned i,Vec3 direction,float joules) {
        auto& n=nodes.at(i);
        if(n.invMass==0 || joules<=0 || direction.dot(direction)<1e-6f) return;
        n.v=n.v+direction.unit()*std::min(57.f,std::sqrt(1.3f*joules*n.invMass));
        remaining=.55f;
    }
    CrushFrame() {
        for(int z=0;z<11;z++) for(int y=0;y<3;y++) for(int x=0;x<3;x++) {
            Vec3 p{(x-1)*.92f,y*.65f-.45f,(z-5)*.45f};
            int i=index(x,y,z);
            bool anchor=x==1 && y==0 && z>=2 && z<=8;
            nodes[i]={p,p,{},{},anchor?0.f:1.f/6};
            for(int k=0;k<i;k++) {
                auto d=p-nodes[k].p;
                if(std::abs(d.x)>.93f || std::abs(d.y)>.66f || std::abs(d.z)>.46f) continue;
                float length=std::sqrt(d.dot(d));
                bool cabin=std::abs(p.z)<1.13f && std::abs(nodes[k].p.z)<1.13f;
                beams.push_back({i,k,length,length,cabin?117000.f:34500.f,cabin?.105f:.031f});
            }
        }
    }
    void strike(Vec3 point,Vec3 direction,float joules) {
        if(joules<=0 || direction.dot(direction)<1e-6f) return;
        std::array<float,99> weights{};
        float mass=0;
        for(int i=0;i<99;i++) if(nodes[i].invMass>0) {
            auto d=nodes[i].p-point;
            float w=std::max(0.f,1.f-d.dot(d)/1.69f);
            weights[i]=w*w;
            mass+=weights[i]*weights[i]/nodes[i].invMass;
        }
        if(mass<.01f) return;
        auto dv=direction.unit()*std::min(52.f,std::sqrt(1.3f*joules/mass));
        for(int i=0;i<99;i++) nodes[i].v=nodes[i].v+dv*weights[i];
        remaining=.55f;
    }
    bool advance(float seconds) {
        if(remaining<=0) return false;
        carry+=std::clamp(seconds,0.f,.1f);
        bool changed=false;
        while(carry>=dt && remaining>0) {
            integrate();
            changed=true;
            carry-=dt;
            remaining-=dt;
        }
        if(remaining<=0) {
            carry=0;
            for(auto& n:nodes) n.v={};
        }
        if(changed) ++revision;
        return changed;
    }
    // A passing elastic wave must not permanently bend a suspension mount.
    float plasticStrain(Vec3 anchor,float radius) const {
        float maximum=0;
        for(auto& beam:beams) {
            Vec3 d=(nodes[beam.a].rest+nodes[beam.b].rest)*.5f-anchor;
            if(d.dot(d)<radius*radius)
                maximum=std::max(maximum,beam.broken?1.f:std::abs(beam.length/beam.initial-1.f));
        }
        return maximum;
    }
    // Trilinear binding shared by the collision hull and every body panel.
    Vec3 displacement(Vec3 p) const {
        float u=std::clamp(p.x/.92f+1,0.f,2.f),v=std::clamp((p.y+.45f)/.65f,0.f,2.f);
        float w=std::clamp(p.z/.45f+5,0.f,10.f);
        int x=std::min(1,int(u)),y=std::min(1,int(v)),z=std::min(9,int(w));
        u-=x; v-=y; w-=z;
        auto offset=[&](int i){return nodes[i].p-nodes[i].rest;};
        auto row=[&](int i){return offset(i)*(1-u)+offset(i+1)*u;};
        auto layer=[&](int i){return row(i)*(1-v)+row(i+3)*v;};
        int i=index(x,y,z);
        return layer(i)*(1-w)+layer(i+9)*w;
    }
};
}
