#include <atlas/render/RayVolume.hpp>
#include <glad/glad.h>
#include <algorithm>
#include <cmath>

namespace atlas {
RayVolume::RayVolume(Vec3 minimum,Vec3 maximum,float cellSize):corner(minimum),pitch(cellSize) {
    auto dim=[&](float extent) {
        float count=ceilf(extent/pitch);
        if(!(pitch>0 && count>=1 && count<=2048)) throw std::invalid_argument("Invalid ray volume dimensions");
        return int(count);
    };
    Vec3 size=maximum-minimum;
    cells={dim(size.x),dim(size.y),dim(size.z)};
    size_t count=size_t(cells[0])*cells[1]*cells[2];
    if(count>67108864) throw std::invalid_argument("Ray volume exceeds 64M cells");
    voxels.resize(count);
}
RayVolume::~RayVolume() {
    if(texture) glDeleteTextures(1,&texture);
}
void RayVolume::addTriangles(std::span<const Vertex3D> vertices,std::span<const unsigned> indices,
                             Vec3 albedo,const Matrix4& model) {
    if(texture) throw std::logic_error("Ray volume already finalized");
    if(indices.size()%3) throw std::invalid_argument("Expected indexed triangles");
    auto channel=[](float v){return static_cast<unsigned char>(std::clamp(v,0.f,1.f)*255+.5f);};
    std::array<unsigned char,4> sample{channel(albedo.x),channel(albedo.y),channel(albedo.z),255};
    std::vector<Vec3> local;
    local.reserve(vertices.size());
    const float* m=model.data();
    for(auto& v:vertices) {
        auto [x,y,z]=v.position;
        Vec3 p{m[0]*x+m[4]*y+m[8]*z+m[12],m[1]*x+m[5]*y+m[9]*z+m[13],m[2]*x+m[6]*y+m[10]*z+m[14]};
        p=(p-corner)*(1/pitch);
        if(!std::isfinite(p.dot(p))) throw std::invalid_argument("Non-finite ray geometry");
        local.push_back(p);
    }
    // Triangle vs unit voxel separating axes. Project the box once per
    // triangle and use the three coordinate axes for iteration bounds.
    for(size_t i=0;i<indices.size();i+=3) {
        Vec3 a=local.at(indices[i]),b=local.at(indices[i+1]),c=local.at(indices[i+2]);
        auto low=[](float a,float b,float c){return std::max(0.f,floorf(std::min({a,b,c})));};
        auto high=[](float a,float b,float c,int n){return std::min(float(n-1),floorf(std::max({a,b,c})));};
        Vec3 lo{low(a.x,b.x,c.x),low(a.y,b.y,c.y),low(a.z,b.z,c.z)};
        Vec3 hi{high(a.x,b.x,c.x,cells[0]),high(a.y,b.y,c.y,cells[1]),high(a.z,b.z,c.z,cells[2])};
        if(lo.x>hi.x || lo.y>hi.y || lo.z>hi.z) continue;
        Vec3 normal=(b-a).cross(c-a);
        if(normal.dot(normal)<1.e-16f) continue;
        struct Plane { Vec3 axis; float center,radius; };
        Plane planes[10];
        int n=0;
        auto interval=[&](Vec3 axis) {
            float x=axis.dot(a),y=axis.dot(b),z=axis.dot(c);
            float l=std::min({x,y,z}),h=std::max({x,y,z});
            float width=fabsf(axis.x)+fabsf(axis.y)+fabsf(axis.z);
            planes[n++]={axis,.5f*(l+h),.5f*(h-l)+.5001f*width};
        };
        interval(normal);
        for(auto edge:{b-a,c-b,a-c}) {
            interval({0,edge.z,-edge.y});
            interval({-edge.z,0,edge.x});
            interval({edge.y,-edge.x,0});
        }
        for(int z=int(lo.z);z<=int(hi.z);++z) for(int y=int(lo.y);y<=int(hi.y);++y)
            for(int x=int(lo.x);x<=int(hi.x);++x) {
                auto& cell=voxels[(z*cells[1]+y)*cells[0]+x];
                if(cell[3]) continue;
                Vec3 p{x+.5f,y+.5f,z+.5f};
                bool overlaps=true;
                for(auto& plane:planes)
                    if(fabsf(plane.axis.dot(p)-plane.center)>plane.radius) { overlaps=false; break; }
                if(overlaps) {cell=sample; ++occupied;}
            }
    }
}
void RayVolume::upload() {
    if(texture) return;
    GLint limit=0;
    glGetIntegerv(GL_MAX_3D_TEXTURE_SIZE,&limit);
    if(*std::max_element(cells.begin(),cells.end())>limit) throw std::runtime_error("Ray volume too large for GPU");
    glGenTextures(1,&texture);
    bind();
    glTexImage3D(GL_TEXTURE_3D,0,GL_RGBA8,cells[0],cells[1],cells[2],0,GL_RGBA,GL_UNSIGNED_BYTE,voxels.data());
    glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    for(auto axis:{GL_TEXTURE_WRAP_S,GL_TEXTURE_WRAP_T,GL_TEXTURE_WRAP_R})
        glTexParameteri(GL_TEXTURE_3D,axis,GL_CLAMP_TO_BORDER);
    glGenerateMipmap(GL_TEXTURE_3D);
    voxels.clear();
    voxels.shrink_to_fit();
}
void RayVolume::bind() const {
    if(!texture) throw std::logic_error("Call RayVolume::upload before rendering");
    glBindTexture(GL_TEXTURE_3D,texture);
}
}
