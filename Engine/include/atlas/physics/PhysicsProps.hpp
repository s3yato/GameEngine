#pragma once
#include <atlas/physics/PhysicsWorld.hpp>
#include <atlas/render/Renderer3D.hpp>
#include <deque>
#include <cmath>

namespace atlas {
// Create after the GL context. Only one cube and one sphere mesh per collection.
class PhysicsProps {
    struct Prop {
        BodyHandle body;
        const Mesh3D* mesh;
        Material3D material;
        unsigned motionId;
        Matrix4 local=Matrix4::identity();
        float toughness=0,mass=0;
        Vec3 size{};
    };
    std::shared_ptr<PhysicsWorld> world;
    Mesh3D cube=Mesh3D::cube(), ball=Mesh3D::sphere(32);
    std::deque<Prop> props;
    unsigned next;
public:
    explicit PhysicsProps(std::shared_ptr<PhysicsWorld> physics,unsigned firstId=1000000)
        :world(std::move(physics)),next(firstId) {
        if(!world) throw std::invalid_argument("Missing physics world");
    }
    ~PhysicsProps() {clear();}
    void clear() {
        for(auto& p:props) if(world->contains(p.body)) world->remove(p.body);
        props.clear();
    }
    // Takes ownership of the body. Custom mesh and textures must outlive the prop.
    BodyHandle attach(BodyHandle id,const Mesh3D& mesh,Material3D material) {
        if(!world->contains(id)) throw std::invalid_argument("Unknown body");
        props.push_back({id,&mesh,material,next++});
        return id;
    }
    BodyHandle attachBox(BodyHandle id,Material3D material) { return attach(id,cube,material); }
    BodyHandle box(Vec3 center,Vec3 size,Material3D material,BodyOptions options={}) {
        return attach(world->box(center,size,options),cube,material);
    }
    BodyHandle sphere(Vec3 center,float radius,Material3D material,BodyOptions options={}) {
        return attach(world->sphere(center,radius,options),ball,material);
    }
    // Center is the desired world-space center of the fitted box.
    BodyHandle fit(const Mesh3D& mesh,Vec3 center,Material3D material,BodyOptions options={},float scale=1) {
        if(!std::isfinite(scale) || scale<=0) throw std::invalid_argument("Invalid mesh scale");
        auto s=mesh.localSize()*scale;
        Vec3 size{std::max(s.x,.01f),std::max(s.y,.01f),std::max(s.z,.01f)};
        auto id=box(center,size,material,options);
        auto& p=props.back();
        p.mesh=&mesh;
        auto c=mesh.localCenter();
        p.local=Matrix4::scale(scale/size.x,scale/size.y,scale/size.z)*Matrix4::translation(-c.x,-c.y,-c.z);
        return id;
    }
    BodyHandle breakableBox(Vec3 center,Vec3 size,Material3D material,float joules,BodyOptions options={}) {
        if(!(joules>0) || options.motion!=BodyMotion::Dynamic) throw std::invalid_argument("Expected dynamic breakable");
        auto h=box(center,size,material,options);
        auto& p=props.back();
        p.toughness=joules; p.mass=options.mass; p.size=size;
        return h;
    }
    // Call once after step, outside the contact solver. Split the shell into eight boards.
    unsigned fracture() {
        unsigned count=0;
        for(auto hit:world->impacts()) for(auto id:{hit.a,hit.b}) {
            if(!world->contains(id)) continue;
            auto it=std::find_if(props.begin(),props.end(),[&](auto& p){return p.body==id;});
            if(it==props.end() || !it->toughness || hit.energy<it->toughness) continue;
            auto p=*it;
            auto s=p.size;
            float kick=std::min(5.f,std::sqrt((hit.energy-p.toughness)*1.6f/(p.mass*s.dot(s))));
            auto board=[&](Vec3 offset,Vec3 size,float tint) {
                auto h=world->fragment(id,offset,size*.985f,p.mass/8,kick);
                auto material=p.material;
                material.color=material.color*tint;
                attach(h,cube,material);
            };
            for(float sign:{-1.f,1.f}) {
                board({0,sign*.46f*s.y,0},{s.x,s.y*.08f,s.z},.83f);
                board({sign*.46f*s.x,0,0},{s.x*.08f,s.y*.84f,s.z},1.13f);
                for(float y:{-.21f,.21f})
                    board({0,y*s.y,sign*.46f*s.z},{s.x*.84f,s.y*.42f,s.z*.08f},1+y);
            }
            world->remove(id);
            ++count;
        }
        return count;
    }
    void limit(size_t count) {
        while(props.size()>count) {
            if(world->contains(props.front().body)) world->remove(props.front().body);
            props.pop_front();
        }
    }
    void submit(Scene3D& scene) {
        std::erase_if(props,[&](auto& prop){return !world->contains(prop.body);});
        for(auto& p:props) {
            auto m=world->model(p.body)*p.local;
            if(p.toughness>0) {
                auto trim=p.material;
                trim.color=trim.color*1.48f;
                for(float sign:{-1.f,1.f}) {
                    scene.objects.push_back({cube,m*Matrix4::translation(sign*.38f,0,0)*Matrix4::scale(.084f,1.035f,1.04f),trim});
                    scene.objects.push_back({cube,m*Matrix4::translation(0,sign*.43f,0)*Matrix4::scale(1.02f,.10f,1.025f),trim});
                }
            }
            scene.objects.push_back({*p.mesh,m,p.material});
            scene.objects.back().motionId=p.motionId;
        }
    }
};
}
