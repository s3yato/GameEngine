#include <atlas/render/Renderer3D.hpp>
#include <glad/glad.h>
#include <algorithm>
#include <cstdint>

namespace atlas {
Mesh3D::Mesh3D(std::span<const Vertex3D> vertices, std::span<const unsigned> indices, Layout layout)
    : count(static_cast<int>(indices.size())) {
    if (indices.empty() || indices.size()%3) throw std::invalid_argument("Expected triangles");
    for (unsigned i : indices)
        if (i >= vertices.size()) throw std::out_of_range("Mesh index");
    vertexCount=vertices.size();
    low=high=vertices[indices.front()].position;
    for(auto i:indices) {
        auto p=vertices[i].position;
        low={std::min(low.x,p.x),std::min(low.y,p.y),std::min(low.z,p.z)};
        high={std::max(high.x,p.x),std::max(high.y,p.y),std::max(high.z,p.z)};
    }
    std::vector<unsigned> grouped;
    if(layout==Layout::Spatial && indices.size()>=3072) {
        grouped=partition(vertices,indices);
        indices=grouped;
    }
    glGenVertexArrays(1,&vao);
    glBindVertexArray(vao);
    glGenBuffers(2,buffers);
    glBindBuffer(GL_ARRAY_BUFFER,buffers[0]);
    glBufferData(GL_ARRAY_BUFFER,vertices.size_bytes(),vertices.data(),GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,buffers[1]);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,indices.size_bytes(),indices.data(),GL_STATIC_DRAW);
    for (unsigned i=0; i<2; ++i) {
        glEnableVertexAttribArray(i);
        glVertexAttribPointer(i,3,GL_FLOAT,GL_FALSE,sizeof(Vertex3D),
            reinterpret_cast<void*>(i*offsetof(Vertex3D,normal)));
    }
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2,2,GL_FLOAT,GL_FALSE,sizeof(Vertex3D),
        reinterpret_cast<void*>(offsetof(Vertex3D,u)));
    glBindVertexArray(0);
}
Mesh3D::~Mesh3D() {
    glDeleteBuffers(6,buffers);
    glDeleteVertexArrays(1,&vao);
}
// Keep the bind surface resident while streaming animated positions.
void Mesh3D::setRestPositions(std::span<const Vec3> positions,std::span<const float> visibility) {
    if(!visibility.empty() && visibility.size()!=vertexCount) throw std::invalid_argument("Bind visibility size mismatch");
    if(positions.size()!=vertexCount) throw std::invalid_argument("Bind surface size mismatch");
    if(!buffers[2]) glGenBuffers(1,buffers+2);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER,buffers[2]);
    struct Rest { Vec3 point; float access; };
    std::vector<Rest> surface;
    surface.reserve(vertexCount);
    for(size_t i=0;i<vertexCount;i++) surface.push_back({positions[i],visibility.empty()?1.f:visibility[i]});
    glBufferData(GL_ARRAY_BUFFER,vertexCount*sizeof(Rest),surface.data(),GL_STATIC_DRAW);
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3,4,GL_FLOAT,GL_FALSE,sizeof(Rest),nullptr);
    glBindVertexArray(0);
}
// A fiber mesh never carries a skin diffusion surface. Reuse that slot
// for the animated half-width without touching the motion history.
void Mesh3D::setFiberOffsets(std::span<const Vec3> offsets) {
    std::vector<HairFrame> frames;
    frames.reserve(offsets.size());
    for(auto offset:offsets) frames.push_back({offset});
    setHairFrames(frames);
}
void Mesh3D::setFaceStrain(std::span<const float> strain) {
    if(strain.size()!=vertexCount) throw std::invalid_argument("Face strain count changed");
    if(!buffers[5]) glGenBuffers(1,buffers+5);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER,buffers[5]);
    glBufferData(GL_ARRAY_BUFFER,strain.size_bytes(),strain.data(),GL_STREAM_DRAW);
    glEnableVertexAttribArray(6);
    glVertexAttribPointer(6,1,GL_FLOAT,GL_FALSE,0,nullptr);
    glBindVertexArray(0);
}
void Mesh3D::setHairEnds(std::span<const unsigned char> taper) {
    if(taper.size()!=vertexCount) throw std::invalid_argument("Hair taper count changed");
    if(!buffers[4]) glGenBuffers(1,buffers+4);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER,buffers[4]);
    glBufferData(GL_ARRAY_BUFFER,taper.size_bytes(),taper.data(),GL_STATIC_DRAW);
    glEnableVertexAttribArray(5);
    glVertexAttribPointer(5,1,GL_UNSIGNED_BYTE,GL_TRUE,0,nullptr);
    glBindVertexArray(0);
}
void Mesh3D::setHairFrames(std::span<const HairFrame> frames) {
    if(frames.size()!=vertexCount) throw std::invalid_argument("Hair frame count changed");
    if(!buffers[2]) glGenBuffers(1,buffers+2);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER,buffers[2]);
    glBufferData(GL_ARRAY_BUFFER,frames.size_bytes(),frames.data(),GL_STREAM_DRAW);
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3,4,GL_FLOAT,GL_FALSE,sizeof(HairFrame),nullptr);
    glBindVertexArray(0);
}
void Mesh3D::updateIndices(std::span<const unsigned> indices) {
    if(indices.size()%3) throw std::invalid_argument("Incomplete triangle");
    for(auto i:indices) if(i>=vertexCount) throw std::invalid_argument("Invalid vertex");
    clusters.clear();
    glBindVertexArray(vao);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,buffers[1]);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,indices.size_bytes(),indices.data(),GL_STREAM_DRAW);
    glBindVertexArray(0);
    count=indices.size();
    // A tear changes connectivity. A DXR vertex refit cannot reuse the old index buffer.
    identity=++nextIdentity;
}
void Mesh3D::updateVertices(std::span<const Vertex3D> vertices) {
    if(vertices.size()!=vertexCount) throw std::invalid_argument("Mesh vertex count changed");
    animated.assign(vertices.begin(),vertices.end());
    clusters.clear(); // animated positions invalidate the original bounds
    ++generation;
    pendingUpload=true;
}
void Mesh3D::uploadAnimated(){
    pendingUpload=false;
    std::span<const Vertex3D> vertices(animated);
    // Keep the last streamed surface on the GPU. The renderer checks generation
    // numbers before sampling it, since simulation and rendering may differ in rate.
    if(!buffers[3]) glGenBuffers(1,buffers+3);
    std::swap(buffers[0],buffers[3]);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER,buffers[3]);
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4,3,GL_FLOAT,GL_FALSE,sizeof(Vertex3D),nullptr);
    glBindBuffer(GL_ARRAY_BUFFER,buffers[0]);
    glBufferData(GL_ARRAY_BUFFER,vertices.size_bytes(),vertices.data(),GL_STREAM_DRAW);
    glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(Vertex3D),nullptr);
    glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof(Vertex3D),
                          reinterpret_cast<void*>(offsetof(Vertex3D,normal)));
    glVertexAttribPointer(2,2,GL_FLOAT,GL_FALSE,sizeof(Vertex3D),
                          reinterpret_cast<void*>(offsetof(Vertex3D,u)));
    glBindVertexArray(0);
}
void Mesh3D::draw() const {
    if(pendingUpload)const_cast<Mesh3D*>(this)->uploadAnimated();
    glBindVertexArray(vao);
    glDrawElements(GL_TRIANGLES,count,GL_UNSIGNED_INT,nullptr);
}

// Group whole triangles by centroid, then compute exact bounds from
// all three vertices. A branch crossing multiple cells is never clipped.
std::vector<unsigned> Mesh3D::partition(std::span<const Vertex3D> v,std::span<const unsigned> idx) {
    struct Box {
        Vec3 lo,hi;
        void add(Vec3 p) {
            lo={std::min(lo.x,p.x),std::min(lo.y,p.y),std::min(lo.z,p.z)};
            hi={std::max(hi.x,p.x),std::max(hi.y,p.y),std::max(hi.z,p.z)};
        }
    };
    Box box{v.front().position,v.front().position};
    for(auto& vertex:v) box.add(vertex.position);
    auto span=box.hi-box.lo;
    float scale=grid/std::max({.001f,span.x,span.y,span.z});
    auto cell=[scale](float x) { return std::clamp(int(x*scale),0,grid-1); };
    constexpr int bins=grid*grid*grid;
    std::array<int,bins> sizes{},cursor{};
    std::vector<unsigned char> keys(idx.size()/3);
    for(size_t t=0;t<keys.size();++t) {
        auto tri=idx.data()+3*t;
        Vec3 c=(v[tri[0]].position+v[tri[1]].position+v[tri[2]].position)*(1.f/3)-box.lo;
        keys[t]=cell(c.x)+grid*(cell(c.z)+grid*cell(c.y));
        sizes[keys[t]]+=3;
    }
    for(int i=1;i<bins;i++) cursor[i]=cursor[i-1]+sizes[i-1];
    std::vector<unsigned> ordered(idx.size());
    for(size_t t=0;t<keys.size();++t) {
        int& start=cursor[keys[t]];
        std::copy_n(idx.data()+t*3,3,ordered.data()+start);
        start+=3;
    }
    for(int i=0;i<bins;i++) if(sizes[i]) {
        int start=cursor[i]-sizes[i];
        Vec3 p=v[ordered[start]].position;
        Box b{p,p};
        for(int j=start;j<cursor[i];j++) b.add(v[ordered[j]].position);
        clusters.push_back({(b.lo+b.hi)*.5f,(b.hi-b.lo)*.5f,start,sizes[i]});
    }
    return ordered;
}

void Mesh3D::drawVisible(const Matrix4& vp,const Matrix4& model,Vec3 displacement,const float* level) const {
    if(clusters.empty()) return draw();
    auto clip=vp*model;
    struct Plane { Vec3 n,absN; float d; };
    Plane planes[7];
    int n=0;
    auto add=[&](float x,float y,float z,float d) {
        Vec3 a{std::abs(x),std::abs(y),std::abs(z)};
        planes[n++]={{x,y,z},a,d+a.dot(displacement)+.0001f};
    };
    for(int row=0;row<3;row++) for(float sign:{-1.f,1.f}) {
        auto elem=[&](int i){return clip.at(3,i)+sign*clip.at(row,i);};
        add(elem(0),elem(1),elem(2),elem(3));
    }
    if(level) add(model.at(1,0),model.at(1,1),model.at(1,2),model.at(1,3)-*level);

    // Merge consecutive visible ranges. A fully visible patch still
    // issues a single conventional indexed draw without an index copy.
    constexpr int bins=grid*grid*grid;
    int lengths[bins],runs=0,end=-1;
    const void* offsets[bins];
    for(const Cluster& cell:clusters) {
        bool visible=true;
        for(int i=0;i<n;++i) {
            auto& p=planes[i];
            if(p.n.dot(cell.center)+p.d+p.absN.dot(cell.half)<0) {visible=false; break;}
        }
        if(!visible) continue;
        if(cell.first==end) lengths[runs-1]+=cell.length;
        else {
            offsets[runs]=reinterpret_cast<const void*>(uintptr_t(cell.first)*sizeof(unsigned));
            lengths[runs++]=cell.length;
        }
        end=cell.first+cell.length;
    }
    if(!runs) return;
    glBindVertexArray(vao);
    if(runs==1) glDrawElements(GL_TRIANGLES,lengths[0],GL_UNSIGNED_INT,offsets[0]);
    else glMultiDrawElements(GL_TRIANGLES,lengths,GL_UNSIGNED_INT,offsets,runs);
}

Mesh3D Mesh3D::cube() {
    std::vector<Vertex3D> v;
    std::vector<unsigned> idx;
    for (Vec3 n : {Vec3{1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}, {0,0,1}, {0,0,-1}}) {
        Vec3 u = n.y ? Vec3{1,0,0} : Vec3{0,1,0};
        Vec3 w = n.cross(u);
        unsigned a = v.size();
        for (auto p : {n-u-w,n+u-w,n+u+w,n-u+w})
            v.push_back({p*.5f,n,.5f+.5f*p.dot(u),.5f+.5f*p.dot(w)});
        idx.insert(idx.end(),{a,a+1,a+2,a,a+2,a+3});
    }
    return {v,idx};
}

static Mesh3D surface(int columns, int rows, auto sample) {
    if (columns<4 || rows<2) throw std::invalid_argument("Too few segments");
    std::vector<Vertex3D> v;
    std::vector<unsigned> idx;
    for(int y=0;y<=rows;y++) for(int x=0;x<=columns;x++) {
        unsigned a = v.size(), b = a+columns+1;
        v.push_back(sample(2*std::numbers::pi_v<float>*x/columns,float(y)/rows));
        v.back().u=float(x)/columns;
        v.back().v=float(y)/rows;
        if(x<columns && y<rows) idx.insert(idx.end(),{a,a+1,b,b,a+1,b+1});
    }
    return {v,idx};
}
Mesh3D Mesh3D::sphere(int segments) {
    return surface(segments,segments/2,[](float a,float t) {
        float b = std::numbers::pi_v<float>*(t-.5f);
        Vec3 n{cosf(a)*cosf(b),sinf(a)*cosf(b),sinf(b)};
        return Vertex3D{n,n};
    });
}
Mesh3D Mesh3D::torus(float radius,float tube,int segments) {
    return surface(segments,24,[=](float a,float t) {
        float b = 2*std::numbers::pi_v<float>*t;
        Vec3 axis{cosf(a),sinf(a),0};
        Vec3 n = axis*cosf(b)+Vec3{0,0,sinf(b)};
        return Vertex3D{axis*radius+n*tube,n};
    });
}
}
