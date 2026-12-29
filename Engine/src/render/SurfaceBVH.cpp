#include <atlas/render/SurfaceBVH.hpp>
#include <algorithm>
#include <array>

namespace atlas {
SurfaceBVH::SurfaceBVH(std::span<const Vertex3D> vertices,std::span<const unsigned> indices) {
    if(indices.size()%3) throw std::invalid_argument("Incomplete surface triangle");
    for(unsigned i:indices) if(i>=vertices.size()) throw std::out_of_range("Surface index");
    triangles.reserve(indices.size()/3);
    for(size_t i=0;i<indices.size();i+=3) {
        auto a=vertices[indices[i]].position,b=vertices[indices[i+1]].position,c=vertices[indices[i+2]].position;
        triangles.push_back({a,b-a,c-a,(a+b+c)*(1.f/3)});
    }
    if(!triangles.empty()) split(0,unsigned(triangles.size()));
}
void SurfaceBVH::split(unsigned first,unsigned count) {
    auto lo=triangles[first].a,hi=lo;
    for(unsigned k=first;k<first+count;k++) {
        const auto& t=triangles[k];
        for(auto p:{t.a,t.a+t.ab,t.a+t.ac}) for(auto axis:{&Vec3::x,&Vec3::y,&Vec3::z}) {
            lo.*axis=std::min(lo.*axis,p.*axis);
            hi.*axis=std::max(hi.*axis,p.*axis);
        }
    }
    size_t index=nodes.size();
    nodes.push_back({lo,hi,first,count,0});
    if(count>6) {
        auto size=hi-lo;
        auto axis=size.x>size.y?&Vec3::x:&Vec3::y;
        if(size.z>size.*axis) axis=&Vec3::z;
        auto begin=triangles.begin()+first;
        std::nth_element(begin,begin+count/2,begin+count,[axis](auto& a,auto& b){
            return a.center.*axis<b.center.*axis;
        });
        nodes[index].count=0;
        split(first,count/2);
        split(first+count/2,count-count/2);
    }
    nodes[index].next=unsigned(nodes.size());
}
float SurfaceBVH::trace(Vec3 origin,Vec3 direction,float limit) const {
    direction=direction.unit();
    auto inv=[](float d){return std::abs(d)>1e-12f?1.f/d:0.f;};
    Vec3 reciprocal{inv(direction.x),inv(direction.y),inv(direction.z)};
    // Nodes are in preorder. A miss skips the entire subtree without a stack.
    for(unsigned i=0;i<nodes.size();) {
        auto& node=nodes[i];
        float near=0,far=limit;
        for(auto axis:{&Vec3::x,&Vec3::y,&Vec3::z}) {
            if(reciprocal.*axis==0) {
                if(origin.*axis<node.lo.*axis || origin.*axis>node.hi.*axis) { far=-1; break; }
                continue;
            }
            float a=(node.lo.*axis-origin.*axis)*(reciprocal.*axis);
            float b=(node.hi.*axis-origin.*axis)*(reciprocal.*axis);
            near=std::max(near,std::min(a,b));
            far=std::min(far,std::max(a,b));
        }
        if(far<near) { i=node.next; continue; }
        ++i;
        for(unsigned j=node.start;j<node.start+node.count;j++) {
            auto& t=triangles[j];
            auto p=direction.cross(t.ac);
            float det=t.ab.dot(p);
            if(std::abs(det)<1e-13f) continue;
            auto s=origin-t.a;
            float u=s.dot(p)/det;
            if(u<0 || u>1) continue;
            auto q=s.cross(t.ab);
            float v=direction.dot(q)/det;
            if(v<0 || v+u>1) continue;
            float hit=t.ac.dot(q)/det;
            if(hit>0) limit=std::min(limit,hit);
        }
    }
    return limit;
}
float SurfaceBVH::visibility(Vec3 point,Vec3 normal,float reach) const {
    if(!(reach>0)) throw std::invalid_argument("Expected a positive visibility radius");
    if(normal.dot(normal)<1e-12f) return 1;
    auto n=normal.unit();
    auto t=n.cross(std::abs(n.y)<.96f?Vec3{0,1,0}:Vec3{1,0,0}).unit();
    auto b=n.cross(t);
    static const auto disk=[] {
        std::array<Vec3,48> rays;
        for(size_t i=0;i<rays.size();i++) {
            float a=float(i)*2.39996323f,r2=(i+.5f)/rays.size();
            rays[i]={std::sqrt(r2)*std::cos(a),std::sqrt(r2)*std::sin(a),std::sqrt(1-r2)};
        }
        return rays;
    }();
    float blocked=0;
    for(auto d:disk) {
        float hit=trace(point+n*(reach*.006f),t*d.x+b*d.y+n*d.z,reach);
        float weight=1-hit/reach;
        blocked+=weight*weight;
    }
    return 1-blocked/disk.size();
}
}
