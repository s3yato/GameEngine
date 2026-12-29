#pragma once
#include "Matrix4.hpp"
#include "Vec3.hpp"
#include <algorithm>

namespace atlas {
inline Vec3 rotateVector(const Matrix4& m, Vec3 v) {
    auto row=[&](int i){return m.at(i,0)*v.x+m.at(i,1)*v.y+m.at(i,2)*v.z;};
    return {row(0),row(1),row(2)};
}
inline Matrix4 inverseRotation(const Matrix4& m) {
    auto r=Matrix4::identity();
    for(int i=0;i<3;i++) for(int j=0;j<3;j++) r.at(i,j)=m.at(j,i);
    return r;
}
// All inputs in one coordinate system. Absolute rotations relative to
// bind axes, with local child rotation = inverseRotation(upper)*lower.
struct TwoBone {
    Matrix4 upper,lower;
    Vec3 hinge,end;
    static TwoBone solve(Vec3 root,Vec3 first,Vec3 second,Vec3 target,Vec3 pole,
                         float minFlex=4,float maxFlex=148) {
        float a=sqrtf(first.dot(first)),b=sqrtf(second.dot(second));
        if(!(a>1e-5f && b>1e-5f && minFlex>=0 && maxFlex>=minFlex && maxFlex<180))
            throw std::invalid_argument("Invalid two-bone chain");
        auto safeNormal=[](Vec3 axis,Vec3 hint) {
            Vec3 n=axis.cross(hint);
            if(n.dot(n)<1e-10f) n=axis.cross(fabsf(axis.x)<.8f?Vec3{1,0,0}:Vec3{0,1,0});
            return n.unit();
        };
        Vec3 delta=target-root;
        float length=sqrtf(delta.dot(delta));
        Vec3 axis=length>1e-6f?delta.unit():first.unit();
        auto reach=[&](float angle){return sqrtf(std::max(0.f,a*a+b*b+2*a*b*cosf(angle*.017453293f)));};
        float d=std::clamp(length,reach(maxFlex),reach(minFlex));
        float along=(d*d+a*a-b*b)/(2*d);
        Vec3 normal=safeNormal(axis,pole);
        Vec3 arm=axis*along+normal.cross(axis)*sqrtf(std::max(0.f,a*a-along*along));
        Vec3 restNormal=safeNormal(second.unit(),first.unit());
        auto frame=[](Vec3 segment,Vec3 n) {
            auto m=Matrix4::identity();
            int col=0;
            for(auto v:{segment.unit(),n.cross(segment.unit()),n}) {
                m.at(0,col)=v.x; m.at(1,col)=v.y; m.at(2,col++)=v.z;
            }
            return m;
        };
        return {frame(arm,normal)*inverseRotation(frame(first,restNormal)),
                frame(axis*d-arm,normal)*inverseRotation(frame(second,restNormal)),
                root+arm,root+axis*d};
    }
};
}
