#pragma once
#include <atlas/graphics/Texture.hpp>
#include <atlas/render/Renderer3D.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <vector>

namespace atlas::woodland::detail {
// World-space field shared by all terrain tiles. Red stores visibility
// under debris, green compression, BA its signed spatial differences.
class TrailBed {
    static constexpr int density=64, width=16*density, height=96*density;
    std::vector<unsigned char> field;
    std::unique_ptr<Texture> texture;
    Vec3 previous{};
    bool tracking=false;
    float seen[2]{-1,-1};
    static int pixel(int x,int z) { return 4*(z*width+x); }
    static int col(float x) { return int(floorf(x*density))+width/2; }
    static int row(float z) { return int(floorf(z*density))+height/2; }
    static Vec3 offset(int x,int z,Vec3 center) {
        return {(x+.5f-width/2)/density-center.x,0,(z+.5f-height/2)/density-center.z};
    }

    // Centre of pressure travels from heel to toe. The event is the
    // initial strike. Leave a narrow waist between two rows of lugs.
    static float sole(float across,float along,float side) {
        float toe=std::clamp(along*13.f,0.f,1.f);
        float radius=.047f+.011f*toe-.014f*std::max(0.f,1.f-fabsf(along+.039f)*22.f);
        float u=across+side*toe*.008f;
        float cap=along-std::clamp(along,-.089f,.081f);
        float weight=std::clamp((radius-hypotf(u,cap))*85.f+.5f,0.f,1.f);
        float tread=cosf((along-.43f*fabsf(u))*146.f);
        float pad=.68f+.32f*tread;
        if(fabsf(along+.038f)<.017f && side*u<.018f) pad*=.23f;
        if(fabsf(u)>.036f) pad=.79f;
        return weight*pad;
    }
    void stamp(Vec3 center,Vec3 axis,float side,float pressure) {
        constexpr int size=26;
        int left=col(center.x)-size/2, bottom=row(center.z)-size/2;
        if(left<1 || bottom<1 || left+size>=width || bottom+size>=height) return;
        Vec3 right{axis.z,0,-axis.x};
        for(int z=bottom;z<bottom+size;z++) for(int x=left;x<left+size;x++) {
            Vec3 d=offset(x,z,center);
            auto& depth=field[pixel(x,z)+1];
            float value=sole(d.dot(right),d.dot(axis),side)*pressure;
            depth=std::max(depth,static_cast<unsigned char>(255.f*value));
        }
        std::array<unsigned char,4*size*size> patch;
        for(int z=0;z<size;z++) for(int x=0;x<size;x++) {
            int k=pixel(left+x,bottom+z);
            field[k+2]=128+(field[k+5]-field[k-3])/2;
            field[k+3]=128+(field[k+1+width*4]-field[k+1-width*4])/2;
            std::copy_n(field.data()+k,4,patch.data()+4*(z*size+x));
        }
        texture->updateRegion(left,bottom,size,size,patch);
    }
public:
    TrailBed():field(width*height*4) {
        for(int k=0;k<width*height*4;k+=4) {
            field[k]=255;
            field[k+2]=field[k+3]=128;
        }
    }
    void shade(Vec3 center,Vec3 axis,float length,float breadth,float strength) {
        int r=int(std::max(length,breadth)*density)+1;
        int i=col(center.x),j=row(center.z);
        Vec3 across{axis.z,0,-axis.x};
        for(int z=std::max(0,j-r);z<=std::min(height-1,j+r);z++)
        for(int x=std::max(0,i-r);x<=std::min(width-1,i+r);x++) {
            Vec3 d=offset(x,z,center);
            float a=d.dot(axis)/length,b=d.dot(across)/breadth;
            float w=std::max(0.f,1.f-a*a-b*b);
            field[pixel(x,z)]*=1.f-strength*w*w;
        }
    }
    const Texture* bake() {
        texture=std::make_unique<Texture>(width,height,field,false);
        return texture.get();
    }
    void update(const Scene3D& scene,Vec3 position) {
        Vec3 delta=position-previous;
        delta.y=0;
        float step=delta.dot(delta);
        for(int i=0;i<2;i++) {
            Vec3 hit=scene.footfalls[i];
            if(hit.z==seen[i]) continue;
            seen[i]=hit.z;
            if(hit.z<0 || !tracking || step<1.e-9f || step>1.f) continue;
            float side=i==0?1.f:-1.f;
            Vec3 forward=(delta+Vec3{delta.z,0,-delta.x}*(side*.09f)).unit();
            Vec3 heel{hit.x,0,hit.y};
            stamp(heel+forward*.074f,forward,side,.28f+.72f*std::clamp(scene.wetness,0.f,1.f));
        }
        previous=position;
        tracking=true;
    }
};
}
