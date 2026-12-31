#pragma once
namespace atlas {
// Preorder layout. An escape offset skips the entire subtree on a miss.
// Each node uses two RGBA texels followed by four texels per leaf triangle.
class PathTree {
    struct Pixel { Vec3 v; float w; };
    std::vector<Pixel> pixels;
    std::vector<PathTriangle> tris;
    const PathScene* owner=nullptr;
    unsigned stamp=0;
    GLuint texture=0;
    void build(int first,int end) {
        Vec3 lo=tris[first].a,hi=lo;
        for(int i=first;i<end;i++)
            for(auto p:{tris[i].a,tris[i].b,tris[i].c})
                for(auto axis:{&Vec3::x,&Vec3::y,&Vec3::z}) {
                    lo.*axis=std::min(lo.*axis,p.*axis);
                    hi.*axis=std::max(hi.*axis,p.*axis);
                }
        int node=int(pixels.size());
        pixels.push_back({lo,0});
        pixels.push_back({hi,0});
        if(end-first<=4) {
            pixels[node+1].w=float(end-first);
            for(int i=first;i<end;i++) {
                auto& t=tris[i];
                auto& m=owner->materials[t.material];
                pixels.push_back({t.a,m.metallic});
                pixels.push_back({t.b-t.a,m.roughness});
                pixels.push_back({t.c-t.a,float(m.finish==Finish3D::CurtainWall)});
                pixels.push_back({m.color+m.emission,float(m.emission.dot(m.emission)>0)});
            }
        } else {
            Vec3 span=hi-lo;
            auto axis=span.x>span.y?&Vec3::x:&Vec3::y;
            if(span.z>span.*axis) axis=&Vec3::z;
            int mid=(first+end)/2;
            std::nth_element(tris.begin()+first,tris.begin()+mid,tris.begin()+end,
                [axis](const auto& a,const auto& b){
                    return (a.a+a.b+a.c).*axis<(b.a+b.b+b.c).*axis;
                });
            build(first,mid);
            build(mid,end);
        }
        pixels[node].w=float(pixels.size());
    }
public:
    ~PathTree(){glDeleteTextures(1,&texture);}
    void upload(const PathScene& scene) {
        if(!texture) glGenTextures(1,&texture);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D,texture);
        if(owner==&scene && stamp==scene.revision) return;
        owner=&scene; stamp=scene.revision;
        tris=scene.triangles;
        pixels.clear();
        build(0,int(tris.size()));
        int rows=int((pixels.size()+1023)/1024);
        if(rows>16384) throw std::runtime_error("Path BVH exceeds exact float offsets");
        pixels.resize(rows*1024);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA32F,1024,rows,0,GL_RGBA,GL_FLOAT,pixels.data());
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    }
};
}
