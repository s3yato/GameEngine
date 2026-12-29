#pragma once
#include "Matrix4.hpp"
#include "Vec3.hpp"
#include <cmath>

namespace atlas {
// Rigid transform r + eps * (translation * r / 2). The zero value
// accumulates weighted transforms. Normalize once after blending.
struct DualQuaternion {
    struct Quat {
        Vec3 v{};
        float w=0;
        float dot(Quat q) const {return v.dot(q.v)+w*q.w;}
        Quat operator+(Quat q) const {return {v+q.v,w+q.w};}
        Quat operator*(float s) const {return {v*s,w*s};}
        Quat operator*(Quat q) const {return {v*q.w+q.v*w+v.cross(q.v),w*q.w-v.dot(q.v)};}
    };
    Quat real{},dual{};
    // Reject scale, shear and reflections. A non-rigid skin palette
    // must keep its original matrix path.
    bool setRigid(const Matrix4& m) {
        auto column=[&](int i){return Vec3{m.at(0,i),m.at(1,i),m.at(2,i)};};
        auto x=column(0),y=column(1),z=column(2);
        Vec3 error=x.cross(y)-z;
        if(!(fabsf(x.dot(x)-1)<1e-4f && fabsf(y.dot(y)-1)<1e-4f &&
             fabsf(x.dot(y))<1e-4f && error.dot(error)<1e-8f &&
             m.at(3,0)==0 && m.at(3,1)==0 && m.at(3,2)==0 && m.at(3,3)==1)) return false;
        float trace=x.x+y.y+z.z;
        if(trace>0) {
            float s=2*sqrtf(1+trace);
            real={{(y.z-z.y)/s,(z.x-x.z)/s,(x.y-y.x)/s},s*.25f};
        } else {
            // Recover from the largest diagonal at and near 180 degrees.
            int i=x.x>y.y?0:1;
            if(z.z>m.at(i,i)) i=2;
            int j=(i+1)%3,k=(i+2)%3;
            float s=2*sqrtf(1+2*m.at(i,i)-trace);
            float a[3];
            a[i]=s*.25f;
            a[j]=(m.at(i,j)+m.at(j,i))/s;
            a[k]=(m.at(i,k)+m.at(k,i))/s;
            real={{a[0],a[1],a[2]},(m.at(k,j)-m.at(j,k))/s};
        }
        dual=Quat{column(3)*.5f,0}*real;
        return true;
    }
    void add(const DualQuaternion& q,float weight,const DualQuaternion& reference) {
        // Both components must use the same hemisphere as the dominant bone.
        float scale=q.real.dot(reference.real)<0?-weight:weight;
        real=real+q.real*scale;
        dual=dual+q.dual*scale;
    }
    void normalize() {
        float length2=real.dot(real);
        if(!(length2>1.e-12f)) throw std::invalid_argument("Empty rigid transform blend");
        float scale=1/sqrtf(length2);
        real=real*scale;
        dual=dual*scale;
        dual=dual+real*(-real.dot(dual));
    }
    Vec3 rotate(Vec3 p) const {
        return p+real.v.cross(real.v.cross(p)+p*real.w)*2;
    }
    Vec3 transform(Vec3 p) const {
        return rotate(p)+(dual.v*real.w-real.v*dual.w+real.v.cross(dual.v))*2;
    }
};
}
