#pragma once
#include <atlas/render/Rig.hpp>
#include <algorithm>
#include <array>
#include <cmath>

namespace atlas::detail {

// Morph targets describe one action at a time. Recover the normal change
// from the combined surface before attaching it to the skeleton.
class ExpressionSurface {
    struct Node {
        unsigned index;
        Vec3 restNormal{},sum{};
        float area=0, strain=0;
    };
    struct Face { unsigned a,b,c; };
    std::vector<Node> nodes;
    std::vector<Face> faces;
    std::vector<int> lookup;
    struct Pad { unsigned index; Vec3 cheek,corner; bool left; };
    std::vector<Pad> pads;

    // Locate the cheek and mouth regions in a face-local frame calibrated
    // from the two upper lid trajectories, independent of world placement.
    template<class Shapes>
    void preparePads(std::span<const Vertex3D> rest,const Shapes& shapes) {
        pads.clear();
        auto anchor=[&](const char* name) {
            Vec3 center{};
            float sum=0;
            auto it=shapes.find(name);
            if(it!=shapes.end()) for(auto& d:it->second) {
                float w=std::max(0.f,-1000*d.position.y);
                w*=w; w*=w;
                sum+=w;
                center=center+rest[d.index].position*w;
            }
            return center*(1/std::max(sum,1.e-7f));
        };
        Vec3 left=anchor("eyeBlinkLeft"),right=anchor("eyeBlinkRight");
        Vec3 mid=(left+right)*.5f;
        float width=left.x-right.x;
        if(width<.045f || width>.085f) return;
        float scale=width/67.5f;
        for(auto& node:nodes) {
            if(node.area==0) continue;
            auto& v=rest[node.index];
            auto p=(v.position-mid)*(1/scale);
            float x=std::abs(p.x),y=p.y;
            if(x<3 || x>68 || y< -105 || y> -8 || p.z< -36) continue;
            auto patch=[](float a,float b){return std::exp(-a*a-b*b);};
            // Lower cheek tracks the oral commissure. The cheek pad rises
            // against the orbital rim and gathers outside the smile fold.
            float line=17.f-.63f*(y+51.f)-.007f*(y+51.f)*(y+51.f);
            float groove=patch((x-line)/2.75f,(y+62)/15);
            float ridge=patch((x-line-5)/5.5f,(y+59)/14);
            float apple=patch((x-38)/16,(y+42)/18);
            float orbit=patch((x-35)/15,(y+23)/7);
            float dimple=patch((x-28+.16f*(y+76))/3.5f,(y+76)/5);
            float outer=patch((x-33)/8,(y+71)/11);
            float lift=patch((x-22)/9,(y+76)/10);
            // Move both sides of the lip seam together, including the
            // inside of the mouth where normals point away from the face.
            Vec3 commissure=Vec3{p.x>0?.46f:-.46f,2.4f,-.35f}*lift;
            float attenuation=std::clamp((v.normal.z-.05f)*2,0.f,1.f)
                *std::clamp((p.z+36)/24,0.f,1.f);
            Vec3 cheek=v.normal*(2.45f*apple+.93f*ridge+.76f*orbit)+Vec3{0,.65f*apple,0};
            Vec3 corner=v.normal*(.84f*outer-1.08f*groove-1.43f*dimple);
            cheek=cheek*attenuation;
            corner=corner*attenuation+commissure*std::clamp((p.z+9)/12,0.f,1.f);
            if(cheek.dot(cheek)+corner.dot(corner)>.0001f)
                pads.push_back({node.index,cheek*scale,corner*scale,p.x>0});
        }
    }

    static Vec3 safeUnit(Vec3 n) {
        return n*(1/std::sqrt(std::max(1e-26f,n.dot(n))));
    }
    void accumulate(std::span<const Vertex3D> surface) {
        for(auto& node:nodes) node.sum={};
        for(auto [i,j,k]:faces) {
            auto& a=nodes[i]; auto& b=nodes[j]; auto& c=nodes[k];
            auto x=surface[a.index].position;
            auto normal=(surface[b.index].position-x).cross(surface[c.index].position-x);
            a.sum=a.sum+normal;
            b.sum=b.sum+normal;
            c.sum=c.sum+normal;
        }
    }
public:
    bool ready() const { return !lookup.empty(); }
    template<class Shapes>
    void bind(std::span<const Vertex3D> rest,std::span<const unsigned> triangles,
              std::span<const unsigned> active,const Shapes& shapes) {
        nodes.clear(); faces.clear();
        lookup.assign(rest.size(),-1);
        auto add=[&](unsigned i) {
            if(lookup[i]<0) {
                lookup[i]=int(nodes.size());
                nodes.push_back({i});
            }
            return unsigned(lookup[i]);
        };
        std::vector<bool> mask(rest.size());
        for(unsigned i:active) mask[i]=true;
        for(size_t t=0;t<triangles.size();t+=3) {
            unsigned i=triangles[t],j=triangles[t+1],k=triangles[t+2];
            if(mask[i] || mask[j] || mask[k]) faces.push_back({add(i),add(j),add(k)});
        }
        accumulate(rest);
        for(auto& node:nodes) {
            node.restNormal=safeUnit(node.sum);
            node.area=mask[node.index]?std::sqrt(node.sum.dot(node.sum)):0;
        }
        preparePads(rest,shapes);
    }
    void update(std::span<const Vertex3D> rest,std::span<Vertex3D> current,const Pose& pose) {
        if(!pads.empty()) {
            auto channel=[&](const char* key,float gain) {
                auto it=pose.expressions.find(key);
                if(it==pose.expressions.end()) return 0.f;
                float w=std::clamp(it->second*gain,0.f,1.f);
                return w*w*(3-2*w);
            };
            float smile[]={channel("mouthSmileRight",2.5f),channel("mouthSmileLeft",2.5f)};
            float cheek[]={channel("cheekSquintRight",1.82f),channel("cheekSquintLeft",1.82f)};
            for(auto& pad:pads) {
                auto& p=current[pad.index].position;
                p=p+pad.cheek*cheek[pad.left]+pad.corner*smile[pad.left];
            }
        }
        accumulate(current);
        for(auto& node:nodes) {
            if(node.area<1e-11f) continue;
            float area=std::sqrt(node.sum.dot(node.sum));
            if(area<1e-11f) { node.strain=0; continue; }
            node.strain=std::clamp(1-area/node.area,-.5f,.5f);
            auto& v=current[node.index];
            auto n=rest[node.index].normal;
            // Keep the original artist-defined tangent plane at rest.
            auto combined=node.sum*(1/area)+(n-node.restNormal);
            if(combined.dot(combined)>.16f && n.dot(node.restNormal)>.5f)
                v.normal=safeUnit(combined*.84f+v.normal*.16f);
        }
    }
    float strain(unsigned index) const {
        return lookup[index]<0?0.f:nodes[lookup[index]].strain;
    }
};

// For rigs with paired facial action channels. Read actual eye rotations
// instead of applying another procedural blink or saccade to the eyes.
struct LidMotion {
    struct Eye {
        float blink=0,down=0,up=0;
        std::string close,lower,raise;
    };
    std::array<Eye,2> eyes;
    explicit LidMotion(const Pose& pose) {
        for(int i=0;i<2;++i) {
            std::string side=i?"Right":"Left";
            auto& e=eyes[i];
            e.close="eyeBlink"+side;
            e.lower="eyeLookDown"+side;
            e.raise="eyeLookUp"+side;
            auto it=pose.expressions.find(e.close);
            if(it!=pose.expressions.end()) e.blink=std::clamp(it->second,0.f,1.f);
            if(pose.expressions.contains(e.raise) || pose.expressions.contains(e.lower)) continue;
            for(auto& [key,rot]:pose.sectionTransforms) if(key.ends_with("/"+side+"Eye")) {
                float pitch=std::clamp(-rot.at(1,2),-.4f,.4f);
                float follow=std::max(0.f,1-e.blink*1.35f);
                e.down=std::max(0.f,pitch)*1.54f*follow;
                e.up=std::max(0.f,-pitch)*1.33f*follow;
            }
        }
    }
    template<class Shapes>
    void apply(std::span<Vertex3D> current,const Shapes& shapes) const {
        for(auto& e:eyes) {
            auto blink=shapes.find(e.close);
            if(blink==shapes.end()) continue;
            auto follow=[&](const std::string& name,float amount) {
                if(amount<=0) return;
                auto it=shapes.find(name);
                if(it==shapes.end()) return;
                for(auto& d:it->second) {
                    auto& v=current[d.index];
                    v.position=v.position+d.position*amount;
                    v.normal=v.normal+d.normal*amount;
                }
            };
            follow(e.lower,e.down);
            follow(e.raise,e.up);
            if(e.blink<=0) continue;
            // Follow an arc over the cornea. Long upper-lid trajectories
            // curl outward while short lower-lid corrections stay linear.
            float closure=std::min(e.blink/.79f,1.f);
            for(auto& d:blink->second) {
                float travel=-d.position.y;
                if(travel<=.003f) continue;
                float arc=std::min(1.f,(travel-.003f)/.011f)*travel*closure;
                auto& p=current[d.index].position;
                p.y+=arc*.093f*closure;
                p.z+=arc*(.154f+.31f*(1-closure));
            }
        }
    }
};
}
