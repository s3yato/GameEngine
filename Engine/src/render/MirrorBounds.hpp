#pragma once
#include <atlas/render/Renderer3D.hpp>
#include <algorithm>
#include <array>

namespace atlas::detail {
struct MirrorBounds {
    float left=1, bottom=1, right=0, top=0;
    bool visible() const { return left<right && bottom<top; }
};

// Clip the convex surface in world space before the perspective divide.
// A corner behind the eye must not expand the mirror to the full frame.
inline MirrorBounds mirrorBounds(const Matrix4& vp, Vec3 center, Vec3 half) {
    std::array<Vec3,10> points{},scratch{}; // quad + one vertex per clip plane
    int count=0;
    for(int i=0;i<4;i++)
        points[count++]=center+Vec3{(i==0 || i==3)?-half.x:half.x,0,i<2?-half.z:half.z};
    auto clip=[&](int row,Vec3 p) {
        return vp.at(row,0)*p.x+vp.at(row,1)*p.y+vp.at(row,2)*p.z+vp.at(row,3);
    };
    for(int row:{2,0,1}) for(float sign:{-1.f,1.f}) {
        auto distance=[&](Vec3 p){ return clip(3,p)+sign*clip(row,p); };
        int n=0;
        Vec3 a=points[count-1];
        float da=distance(a);
        for(int i=0;i<count;i++) {
            Vec3 b=points[i];
            float db=distance(b);
            if((da<0)!=(db<0)) scratch[n++]=a+(b-a)*(da/(da-db));
            if(db>=0) scratch[n++]=b;
            a=b; da=db;
        }
        if(!n) return {};
        points.swap(scratch);
        count=n;
    }
    MirrorBounds rect;
    for(int i=0;i<count;i++) {
        Vec3 p=points[i];
        float w=clip(3,p);
        float u=.5f+.5f*clip(0,p)/w,v=.5f+.5f*clip(1,p)/w;
        // Guard band for perturbed normals and the reflection filter.
        rect.left=std::min(rect.left,std::max(0.f,u-.065f));
        rect.right=std::max(rect.right,std::min(1.f,u+.065f));
        rect.bottom=std::min(rect.bottom,std::max(0.f,v-.105f));
        rect.top=std::max(rect.top,std::min(1.f,v+.105f));
    }
    return rect;
}
}
