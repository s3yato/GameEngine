#pragma once
#include <atlas/render/Renderer3D.hpp>
#include <array>
#include <map>
#include <random>
#include <algorithm>
#include <numeric>

namespace atlas {
// Extra strands along the long edges of hair cards. Build guides once in
// UV space, then sample the animated positions so roots stay attached.
struct HairWisps {
    struct Point { unsigned source,before,after; float across,lift,extension,width; };
    std::vector<Point> samples;
    std::vector<std::pair<unsigned,unsigned>> seams;
    void mergeTangents(std::span<Mesh3D::HairFrame> guides) const {
        for(auto [root,copy]:seams) guides[root].axis=guides[root].axis+guides[copy].axis;
        for(auto [root,copy]:seams) guides[copy].axis=guides[root].axis;
    }
    std::vector<Vertex3D> vertices;
    std::vector<Mesh3D::HairFrame> frames;
    std::unique_ptr<Mesh3D> mesh;
    float radius2=0;

    static Vec3 normalized(Vec3 v) {
        return v*(1.f/std::sqrt(std::max(v.dot(v),1e-20f)));
    }
    void build(Mesh3D& cards,std::span<const Vertex3D> rest,std::span<const unsigned> triangles,
               std::span<const Mesh3D::HairFrame> guides) {
        *this=HairWisps{};
        // Exporters can split a card at a triangle boundary. Reconnect its
        // guides without welding separate UV islands or changing skin indices.
        std::map<std::array<float,8>,unsigned> keys;
        std::vector<unsigned> canonical(rest.size());
        for(unsigned i=0;i<rest.size();++i) {
            const auto& v=rest[i];
            Vec3 p=v.position,n=v.normal;
            std::array<float,8> key{p.x,p.y,p.z,n.x,n.y,n.z,v.u,v.v};
            canonical[i]=keys.try_emplace(key,i).first->second;
            if(canonical[i]!=i) seams.emplace_back(canonical[i],i);
        }
        std::vector<int> next(rest.size(),-1);
        std::vector<bool> incoming(rest.size());
        for(size_t i=0;i<triangles.size();i+=3) for(int j=0;j<3;j++) {
            unsigned a=canonical[triangles[i+j]],b=canonical[triangles[i+(j+1)%3]];
            if(rest[b].v>rest[a].v) std::swap(a,b);
            float dv=rest[a].v-rest[b].v;
            if(dv<.0001f || std::abs(rest[a].u-rest[b].u)>.06f*dv) continue;
            if(next[a]<0 || rest[b].v>rest[next[a]].v) next[a]=int(b);
        }
        for(int i:next) if(i>=0) incoming[i]=true;
        // Traverse from the ends toward the scalp. Only taper long guides,
        // never the short cross-edges between isolated texture islands.
        std::vector<unsigned> order(rest.size());
        std::iota(order.begin(),order.end(),0);
        std::sort(order.begin(),order.end(),[&](unsigned a,unsigned b){return rest[a].v<rest[b].v;});
        std::vector<float> length(rest.size());
        for(unsigned i:order) if(next[i]>=0) {
            Vec3 edge=rest[i].position-rest[next[i]].position;
            length[i]=length[next[i]]+std::sqrt(edge.dot(edge));
        }
        std::vector<unsigned char> taper(rest.size());
        std::vector<unsigned> indices,path;
        std::minstd_rand rng(826);
        auto rand01=[&](){return float(rng()%65536)/65536.f;};
        for(size_t k=0;k<rest.size();++k) {
            if(incoming[k] || next[k]<0) continue;
            path.clear();
            float access=0;
            for(int i=int(k);i>=0;i=next[i]) {
                path.push_back(unsigned(i));
                access=std::max(access,guides[i].access);
            }
            if(path.size()<5 || length[k]<.06f) continue;
            for(unsigned i:path) taper[i]=static_cast<unsigned char>(255.f*std::max(0.f,1.f-length[i]/.031f));
            if(access<.42f) continue;
            for(int strand=0;strand<3;++strand) {
                const bool loose=strand==2;
                float phase=rand01()*6.283185f,spread=.001f+.004f*rand01();
                float lift=loose?(.005f+.006f*rand01()):(.0014f+.0038f*rand01());
                if(strand==0 || (loose && rand01()<.5f)) lift=-lift;
                float extension=.001f+.014f*rand01();
                float width=loose?(.000050f+.00004f*rand01()):(.000075f+.000092f*rand01());
                float wave=5.f+6.f*rand01();
                radius2=std::max(radius2,width*width);
                float shade=std::floor(rand01()*1023.f);
                for(size_t j=0;j<path.size();++j) {
                    unsigned i=path[j],base=unsigned(vertices.size());
                    // Measure along the curve so varying tessellation never
                    // changes the frizz wavelength or moves the root.
                    float f=1.f-length[i]/length[k],tip=f*f*f;
                    float a=spread*std::sin(f*wave+phase)*(loose?2.f:1.f)*f;
                    float h=lift*(.72f-.28f*std::cos(f*wave+phase))*std::min(1.f,4*f);
                    unsigned before=j?path[j-1]:i,after=j+1<path.size()?path[j+1]:i;
                    samples.push_back({i,before,after,a,h,extension*tip,width*(1-.94f*tip)});
                    for(float side:{.125f,.875f}) {
                        vertices.push_back({rest[i].position,rest[i].normal,shade+side,1-f});
                        frames.push_back({{},guides[i].access});
                    }
                    if(j) indices.insert(indices.end(),{base-2,base-1,base,base-1,base+1,base});
                }
            }
        }
        for(auto [root,copy]:seams) taper[copy]=taper[root];
        cards.setHairEnds(taper);
        if(!indices.empty()) mesh=std::make_unique<Mesh3D>(vertices,indices);
    }
    void update(std::span<const Vertex3D> cards,std::span<const Mesh3D::HairFrame> guides) {
        for(size_t j=0;j<samples.size();++j) {
            const auto& s=samples[j];
            const auto& v=cards[s.source];
            Vec3 t=normalized(guides[s.source].axis),n=normalized(v.normal);
            Vec3 across=normalized(t.cross(n));
            Vec3 center=v.position+across*s.across+n*s.lift+t*s.extension;
            if(s.before!=s.source && s.after!=s.source) {
                Vec3 l=cards[s.before].position-v.position,r=cards[s.after].position-v.position;
                center=center+(l+r)*.16f;
            }
            Vec3 half=across*s.width;
            for(size_t i=2*j;i<2*j+2;i++) {
                frames[i].axis=i%2?half:half*(-1.f);
                vertices[i].position=center+frames[i].axis;
                vertices[i].normal=n;
            }
        }
        mesh->updateVertices(vertices);
        mesh->setHairFrames(frames);
    }
};
}
