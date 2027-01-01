#include <atlas/render/Rig.hpp>
#include <atlas/render/SurfaceBVH.hpp>
#include <atlas/Math/DualQuaternion.hpp>
#include <atlas/graphics/Texture.hpp>
#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <algorithm>
#ifdef _MSC_VER
#include <ppl.h>
#endif
#include <map>
#include "HairField.hpp"
#include "ExpressionSurface.hpp"
#include "HairWisps.hpp"

namespace atlas {
namespace {
using M=Matrix4;
M matrix(const aiMatrix4x4& ai) {
    auto result=M::identity();
    for(int i=0;i<4;i++) for(int j=0;j<4;j++) result.at(i,j)=ai[i][j];
    return result;
}
Vec3 vec(aiVector3D a) { return {a.x,a.y,a.z}; }
Vec3 transform(const M& m, Vec3 p,float w) {
    const auto* a=m.data();
    return {a[0]*p.x+a[4]*p.y+a[8]*p.z+a[12]*w,
            a[1]*p.x+a[5]*p.y+a[9]*p.z+a[13]*w,
            a[2]*p.x+a[6]*p.y+a[10]*p.z+a[14]*w};
}
struct Joint {
    std::string name;
    int parent;
    M bind, delta;
};
struct Delta { unsigned index; Vec3 position,normal; };
struct Influence { unsigned vertex; float weight; };
struct Skin {
    size_t joint;
    M offset;
    std::vector<Influence> weights;
};
struct Section {
    std::string name;
    std::vector<unsigned> source;
    std::vector<Vertex3D> vertices;
    std::unique_ptr<Mesh3D> mesh;
    M local=M::identity();
    bool visible=true,faceSurface=false;
    struct Edge {unsigned a,b,uses;};
    std::vector<Edge> edges;
    std::vector<float> strain;

    // Evaluate cubic Hermite edge midpoints on the deformed surface.
    // Leave section borders linear so neighboring sections meet exactly.
    void smooth() {
        for(size_t i=0;i<edges.size();++i) {
            auto [a,b,count]=edges[i];
            auto& x=vertices[a];
            auto& y=vertices[b];
            Vec3 edge=y.position-x.position;
            auto normal=[](Vec3 n){return n*(1/std::sqrt(std::max(1e-12f,n.dot(n))));};
            Vec3 left=normal(x.normal),right=normal(y.normal);
            float k=count==2?.125f*std::clamp(left.dot(right)*2,0.f,1.f):0.f;
            Vec3 pos=(x.position+y.position)*.5f+(right*right.dot(edge)-left*left.dot(edge))*k;
            Vec3 mid=left+right;
            // Blend toward the quadratic PN normal on smooth interior
            // edges. Never bend borders shared with another region.
            if(faceSurface && k>0) {
                float project=mid.dot(edge)/std::max(1e-14f,edge.dot(edge));
                mid=mid-edge*(project*4.f*k);
            }
            vertices[source.size()+i]={pos,normal(mid),.5f*(x.u+y.u),.5f*(x.v+y.v)};
        }
    }
    void refine(std::vector<unsigned>& indices) {
        std::map<std::pair<unsigned,unsigned>,unsigned> cache;
        auto midpoint=[&](unsigned a,unsigned b) {
            auto [it,added]=cache.emplace(std::minmax(a,b),edges.size());
            if(added) edges.push_back({a,b,0});
            edges[it->second].uses++;
            return unsigned(source.size()+it->second);
        };
        std::vector<unsigned> result;
        result.reserve(indices.size()*4);
        for(size_t i=0;i<indices.size();i+=3) {
            unsigned a=indices[i],b=indices[i+1],c=indices[i+2];
            unsigned u=midpoint(a,b),v=midpoint(b,c),w=midpoint(c,a);
            result.insert(result.end(),{a,u,w,u,b,v,w,v,c,u,v,w});
        }
        indices.swap(result);
        vertices.resize(source.size()+edges.size());
        smooth();
    }
};
struct Part {
    std::vector<Section> sections;
    std::string name;
    std::vector<Vertex3D> rest,morphed,output;
    std::vector<Skin> bones;
    float volume=0;
    bool rigidBlend=false,visible=true;
    std::vector<unsigned> dominant;
    std::vector<DualQuaternion> palette,blends;
    void skin(const std::vector<Joint>& joints) {
        rigidBlend=volume>0;
        if(rigidBlend) {
            for(size_t k=0;k<bones.size();++k) {
                auto& b=bones[k];
                auto& j=joints[b.joint];
                if(!palette[k].setRigid(j.delta*j.bind*b.offset)) {
                    rigidBlend=false;
                    break;
                }
            }
        }
        if(!rigidBlend || volume<1) {
            for(auto& v:output) v.position=v.normal={};
            for(auto& bone:bones) {
                const auto& j=joints[bone.joint];
                M m=j.delta*j.bind*bone.offset;
                for(auto [i,w]:bone.weights) {
                    auto& v=output[i];
                    v.position=v.position+transform(m,morphed[i].position,1)*w;
                    v.normal=v.normal+transform(m,morphed[i].normal,0)*w;
                }
            }
        }
        if(!rigidBlend) return;
        std::fill(blends.begin(),blends.end(),DualQuaternion{});
        for(size_t k=0;k<bones.size();++k)
            for(auto [i,w]:bones[k].weights)
                blends[i].add(palette[k],w,palette[dominant[i]]);
        for(size_t i=0;i<output.size();++i) {
            auto& q=blends[i];
            q.normalize();
            auto& v=output[i];
            v.position=v.position*(1-volume)+q.transform(morphed[i].position)*volume;
            v.normal=v.normal*(1-volume)+q.rotate(morphed[i].normal)*volume;
        }
    }
    std::unordered_map<std::string,std::vector<Delta>> shapes;
    std::unique_ptr<Mesh3D> mesh;
    std::unique_ptr<Texture> color,normal;
    Material3D material;
    struct Lock {
        Vec3 previous{},speed{},bend{},rate{},tip{},tipRate{};
        bool ready=false;
    };
    unsigned samples=0,ribbons=0;
    std::vector<Lock> locks;
    std::vector<Mesh3D::HairFrame> hairFrames;
    float fiberRadius2=0;
    HairWisps wisps;
    void uploadHair() {
        hairFrames.resize(output.size());
        if(material.fiberRibbon) {
            if(output.size()%2) throw std::invalid_argument("Incomplete paired fiber");
            fiberRadius2=0;
            for(size_t i=0;i<output.size();i+=2) {
                Vec3 offset=(output[i].position-output[i+1].position)*.5f;
                hairFrames[i].axis=offset;
                hairFrames[i+1].axis=offset*(-1.f);
                fiberRadius2=std::max(fiberRadius2,offset.dot(offset));
            }
        } else {
            // Differentiate the deformed surface along decreasing V. Sharing
            // the tangent between adjacent faces keeps a highlight continuous.
            for(auto& f:hairFrames) f.axis={};
            for(size_t i=0;i<triangles.size();i+=3) {
                auto k=&triangles[i];
                auto& a=output[k[0]]; auto& b=output[k[1]]; auto& c=output[k[2]];
                float u=b.u-a.u,w=c.u-a.u,det=u*(c.v-a.v)-w*(b.v-a.v);
                if(std::abs(det)<1e-12f) continue;
                Vec3 d=(b.position-a.position)*w-(c.position-a.position)*u;
                d=d*((det<0?-1.f:1.f)/std::sqrt(std::max(d.dot(d),1e-24f)));
                for(int j=0;j<3;j++) {
                    auto& t=hairFrames[k[j]].axis;
                    t=t+d;
                }
            }
            wisps.mergeTangents(hairFrames);
        }
        mesh->setHairFrames(hairFrames);
        if(wisps.mesh) wisps.update(output,hairFrames);
    }
    void animateLocks(const Pose& pose) {
        const size_t count=2*samples*ribbons;
        for(size_t group=0;group<locks.size();++group) {
            auto& lock=locks[group];
            auto first=group*count;
            Vec3 center=output[first+samples].position;
            float dt=pose.dt;
            if(!lock.ready || dt>.12f || dt<0) {
                lock=Lock{};
                lock.previous=center;
                lock.ready=true;
            } else if(dt>.0001f) {
                auto speed=(center-lock.previous)*(1/dt);
                Vec3 force=pose.clothForce*.48f-(speed-lock.speed)*(.24f/dt);
                lock.previous=center;
                lock.speed=speed;
                force=force*(1/std::max(1.f,sqrtf(force.dot(force))/6.f));
                float stiffness=320+130*rest[first].u;
                float damping=16+9*pose.wetness;
                auto step=[&](Vec3& x,Vec3& v,Vec3 drive,float h,float limit) {
                    v=v+(drive-x*stiffness-v*damping)*h;
                    x=x+v*h;
                    float len=sqrtf(x.dot(x));
                    if(len>limit) {
                        auto axis=x*(1/len);
                        x=axis*limit;
                        v=v-axis*std::max(0.f,v.dot(axis));
                    }
                };
                for(float left=dt;left>0;) {
                    float h=std::min(left,1.f/180);
                    left-=h;
                    step(lock.bend,lock.rate,force*.67f,h,.005f);
                    step(lock.tip,lock.tipRate,force+lock.bend*(stiffness*.73f),h,.013f);
                }
            }
            // Quadratic guide with a fixed scalp tangent. Both edges of
            // every ribbon share displacement to preserve strand width.
            for(unsigned k=1;k<samples;k++) {
                float t=float(k)/(samples-1);
                auto offset=(lock.bend*(2*(1-t))+lock.tip*t)*(t*t);
                for(unsigned r=0;r<ribbons;r++) {
                    auto i=first+2*(r*samples+k);
                    for(auto j:{i,i+1}) output[j].position=output[j].position+offset;
                }
            }
        }
    }
    struct FabricPoint {
        Vec3 last{},velocity{};
        float displacement=0,rate=0,force=0,freedom=0;
    };
    std::vector<FabricPoint> fabric;
    std::vector<unsigned> triangles;
    // Constrained normal displacement keeps a fitted garment outside its skinned rest surface.
    void simulate(const Pose& pose) {
        bool init=fabric.empty();
        if(init) fabric.resize(output.size());
        float dt=std::clamp(pose.dt,0.f,.0667f);
        for(size_t i=0;i<output.size();i++) {
            auto& f=fabric[i];
            auto& v=output[i];
            if(init) {
                f.last=v.position;
                auto p=rest[i].position;
                auto band=[&](float y,float radius){return std::max(0.f,1-fabsf(p.y-y)/radius);};
                f.freedom=std::max({band(1.05f,.24f),band(.48f,.19f)*.51f,
                    band(1.31f,.14f)*std::min(1.f,fabsf(p.x)*4)});
            }
            if(dt<.0001f) continue;
            auto speed=(v.position-f.last)*(1/dt);
            auto acc=(speed-f.velocity)*(1/dt);
            f.velocity=speed; f.last=v.position;
            float pressure=v.normal.dot(pose.clothForce-acc*.22f);
            f.force=std::clamp(pressure,-10.f,12.f)*f.freedom;
        }
        for(float remaining=dt;remaining>0;) {
            float h=std::min(remaining,1.f/180);
            remaining-=h;
            for(size_t i=0;i<triangles.size();i+=3) for(int j=0;j<3;j++) {
                auto& a=fabric[triangles[i+j]];
                auto& b=fabric[triangles[i+(j+1)%3]];
                float impulse=(b.displacement-a.displacement)*h*44;
                a.rate+=impulse; b.rate-=impulse;
            }
            for(auto& f:fabric) {
                f.rate+=h*(f.force-584*f.displacement-(17+12*pose.wetness)*f.rate);
                float limit=(.019f-.006f*pose.wetness)*f.freedom;
                f.displacement=std::clamp(f.displacement+h*f.rate,0.f,limit);
                if(f.displacement==0 || f.displacement==limit) f.rate=0;
            }
        }
        for(size_t i=0;i<output.size();i++)
            output[i].position=output[i].position+output[i].normal*fabric[i].displacement;
    }
    detail::ExpressionSurface surface;
    bool facial=false;
    void deform(const Pose& pose,const std::vector<Joint>& joints,const detail::LidMotion& lids) {
        morphed=rest;
        for(auto& [name,weight]:pose.expressions) {
            auto it=shapes.find(name);
            if(it==shapes.end() || weight==0) continue;
            for(auto& d:it->second) {
                auto& v=morphed[d.index];
                v.position=v.position+d.position*weight;
                v.normal=v.normal+d.normal*weight;
            }
        }
        if(facial || material.matteFiber) lids.apply(morphed,shapes);
        if(facial) {
            if(!surface.ready()) {
                std::vector<unsigned> active;
                for(auto& section:sections) if(section.faceSurface)
                    active.insert(active.end(),section.source.begin(),section.source.end());
                surface.bind(rest,triangles,active,shapes);
            }
            surface.update(rest,morphed,pose);
        }
        // Rigid local motion for disconnected parts such as the two eyeballs.
        for(auto& section:sections) {
            auto it=pose.sectionTransforms.find(section.name);
            section.local=it==pose.sectionTransforms.end()?M::identity():it->second;
            if(it==pose.sectionTransforms.end()) continue;
            for(auto index:section.source) {
                auto& v=morphed[index];
                v.position=transform(it->second,v.position,1);
                v.normal=transform(it->second,v.normal,0);
            }
        }
        skin(joints);
        if(material.cloth>0) simulate(pose);
        if(!locks.empty()) animateLocks(pose);
        // GL-only uploads run on the context thread after deformation.
        if(mesh) mesh->updateVertices(output);
        // Copy the same skinned positions and normals to both sides of each seam.
        for(auto& section:sections) {
            for(size_t i=0;i<section.source.size();++i)
                section.vertices[i]=output[section.source[i]];
            section.smooth();
            if(section.faceSurface) {
                auto& strain=section.strain;
                strain.resize(section.vertices.size());
                size_t i=0;
                for(auto index:section.source) strain[i++]=surface.strain(index);
                for(auto edge:section.edges) strain[i++]=.5f*(strain[edge.a]+strain[edge.b]);
                // Uploaded with the other GL attributes on the render thread.
            }
            section.mesh->updateVertices(section.vertices);
        }
    }
};
}
struct Rig::Data {
    std::vector<Joint> joints;
    std::unordered_map<std::string,size_t> lookup;
    std::vector<Part> parts;
    bool surfaceDirty=true;
    // Material assignment can follow partitioning. Wait until submission
    // to collect the coarse hair cards, excluding individual filament strips.
    void prepareSurfaces() {
        std::vector<Vertex3D> cards;
        std::vector<unsigned> indices;
        for(auto& p:parts) if(p.visible && p.mesh && p.material.hair>0 && !p.material.fiberRibbon) {
            unsigned base=unsigned(cards.size());
            cards.insert(cards.end(),p.rest.begin(),p.rest.end());
            for(auto i:p.triangles) indices.push_back(base+i);
        }
        SurfaceBVH hair(cards,indices);
        HairField field(hair);
        for(auto& p:parts) if(p.mesh && p.material.hair>0) {
            p.hairFrames.resize(p.rest.size());
            size_t stride=p.material.fiberRibbon?2:1;
            if(p.rest.size()%stride) throw std::invalid_argument("Incomplete paired fiber");
            for(size_t i=0;i<p.rest.size();i+=stride) {
                Vec3 x=p.rest[i].position;
                if(stride==2) x=(x+p.rest[i+1].position)*.5f;
                float access=cards.empty()?1.f:field.sample(x);
                for(size_t j=0;j<stride;j++) p.hairFrames[i+j].access=access;
            }
            if(!p.material.fiberRibbon && p.material.alphaCutoff>0)
                p.wisps.build(*p.mesh,p.rest,p.triangles,p.hairFrames);
            p.uploadHair();
        }
        for(auto& p:parts) {
            if(std::none_of(p.sections.begin(),p.sections.end(),
                [](const Section& section){ return section.faceSurface; })) continue;
            SurfaceBVH skin(p.rest,p.triangles);
            for(auto& section:p.sections) if(section.faceSurface) {
                std::vector<Vec3> positions;
                std::vector<float> access;
                positions.reserve(section.vertices.size());
                access.reserve(section.vertices.size());
                for(auto i:section.source) {
                    const auto& v=p.rest[i];
                    positions.push_back(v.position);
                    // Keep some fill through porous cards. The larger radius
                    // captures the fringe above the brow and side locks.
                    float canopy=cards.empty()?1.f:hair.visibility(v.position,v.normal,.092f);
                    access.push_back(skin.visibility(v.position,v.normal,.029f)*(.23f+.77f*canopy));
                }
                for(auto edge:section.edges) {
                    positions.push_back((positions[edge.a]+positions[edge.b])*.5f);
                    access.push_back((access[edge.a]+access[edge.b])*.5f);
                }
                section.mesh->setRestPositions(positions,access);
            }
        }
        surfaceDirty=false;
    }
    void visit(const aiNode& n,int parent,M bind) {
        int i=int(joints.size());
        bind=bind*matrix(n.mTransformation);
        lookup.emplace(n.mName.C_Str(),i);
        joints.push_back({n.mName.C_Str(),parent,bind,M::identity()});
        for(unsigned k=0;k<n.mNumChildren;k++) visit(*n.mChildren[k],i,bind);
    }
};

Rig::Rig(const char* path):data(std::make_unique<Data>()) {
    Assimp::Importer importer;
    const auto* scene=importer.ReadFile(path,aiProcess_Triangulate|aiProcess_ValidateDataStructure);
    if(!scene) throw std::runtime_error(importer.GetErrorString());
    data->visit(*scene->mRootNode,-1,M::identity());
    for(unsigned i=0;i<scene->mNumMeshes;i++) {
        const auto& src=*scene->mMeshes[i];
        if(!src.HasNormals() || !src.HasBones()) throw std::runtime_error("Expected a skinned mesh with normals");
        Part& part=data->parts.emplace_back();
        part.name=src.mName.C_Str();
        for(unsigned k=0;k<src.mNumVertices;k++) {
            auto uv=src.HasTextureCoords(0)?src.mTextureCoords[0][k]:aiVector3D{};
            part.rest.push_back({vec(src.mVertices[k]),vec(src.mNormals[k]),uv.x,uv.y});
        }
        part.output=part.rest;
        std::vector<unsigned> indices;
        for(unsigned k=0;k<src.mNumFaces;k++) {
            auto& face=src.mFaces[k];
            if(face.mNumIndices!=3) throw std::runtime_error("Invalid rig triangle");
            indices.insert(indices.end(),face.mIndices,face.mIndices+3);
        }
        part.mesh=std::make_unique<Mesh3D>(part.rest,indices);
        part.triangles=std::move(indices);
        std::vector<float> totals(src.mNumVertices);
        for(unsigned k=0;k<src.mNumBones;k++) {
            const auto& bone=*src.mBones[k];
            Skin skin{data->lookup.at(bone.mName.C_Str()),matrix(bone.mOffsetMatrix),{}};
            for(unsigned l=0;l<bone.mNumWeights;l++) {
                auto w=bone.mWeights[l];
                if(w.mWeight<=0) continue;
                skin.weights.push_back({w.mVertexId,w.mWeight});
                totals.at(w.mVertexId)+=w.mWeight;
            }
            part.bones.push_back(std::move(skin));
        }
        for(auto& bone:part.bones)
            for(auto& w:bone.weights) w.weight/=totals[w.vertex];
        for(unsigned k=0;k<src.mNumAnimMeshes;k++) {
            auto& anim=*src.mAnimMeshes[k];
            auto& list=part.shapes[anim.mName.C_Str()];
            for(unsigned l=0;l<src.mNumVertices;l++) {
                Vec3 p=anim.mVertices?vec(anim.mVertices[l]-src.mVertices[l]):Vec3{};
                Vec3 n=anim.mNormals?vec(anim.mNormals[l]-src.mNormals[l]):Vec3{};
                if(p.dot(p)+n.dot(n)>1.e-14f) list.push_back({l,p,n});
            }
        }
        auto load=[&](aiTextureType type)->std::unique_ptr<Texture> {
            aiString name;
            if(scene->mMaterials[src.mMaterialIndex]->GetTexture(type,0,&name)!=AI_SUCCESS) return {};
            auto* t=scene->GetEmbeddedTexture(name.C_Str());
            if(!t || t->mHeight) throw std::runtime_error("Expected embedded PNG or JPEG");
            return std::make_unique<Texture>(reinterpret_cast<unsigned char*>(t->pcData),t->mWidth);
        };
        part.color=load(aiTextureType_DIFFUSE);
        part.normal=load(aiTextureType_NORMALS);
        part.material.albedo=part.color.get();
        part.material.normalMap=part.normal.get();
        part.material.color={1,1,1};
    }
}
Rig::~Rig()=default;
Material3D& Rig::material(const std::string& name) {
    for(auto& p:data->parts) if(p.name==name) return p.material;
    throw std::runtime_error("Unknown part "+name);
}
std::vector<std::string> Rig::partition(const std::string& name,const Region& region,const std::string& refine) {
    for(auto& p:data->parts) if(p.name==name) {
        std::vector<std::map<std::string,float>> weights(p.rest.size());
        for(auto& bone:p.bones) {
            for(auto w:bone.weights) {
                auto key=region(data->joints[bone.joint].name,p.rest[w.vertex].position);
                weights[w.vertex][key]+=w.weight;
            }
        }
        // Assign whole triangles once, without changing the deformation palette.
        std::map<std::string,std::vector<unsigned>> groups;
        for(size_t i=0;i<p.triangles.size();i+=3) {
            std::map<std::string,float> scores;
            for(int j=0;j<3;j++)
                for(auto& [key,w]:weights[p.triangles[i+j]]) scores[key]+=w;
            if(scores.empty()) throw std::runtime_error("Unweighted triangle in "+name);
            auto best=std::max_element(scores.begin(),scores.end(),
                [](auto& a,auto& b){return a.second<b.second;});
            auto& indices=groups[best->first];
            auto first=p.triangles.begin()+i;
            indices.insert(indices.end(),first,first+3);
        }
        std::vector<Section> sections;
        std::vector<std::string> names;
        for(auto& [key,indices]:groups) {
            auto& part=sections.emplace_back();
            part.name=name+"/"+key;
            names.push_back(part.name);
            std::unordered_map<unsigned,unsigned> local;
            for(auto& index:indices) {
                auto [it,added]=local.emplace(index,part.source.size());
                if(added) {
                    part.source.push_back(index);
                    part.vertices.push_back(p.output[index]);
                }
                index=it->second;
            }
            if(!refine.empty() && key==refine) part.refine(indices);
            part.mesh=std::make_unique<Mesh3D>(part.vertices,indices);
        }
        p.surface={};
        p.facial=false;
        p.sections=std::move(sections);
        p.mesh.reset();
        return names;
    }
    throw std::runtime_error("Unknown part "+name);
}
void Rig::setVisible(const std::string& name,bool visible) {
    for(auto& p:data->parts) if(p.name==name) {
        if(p.visible!=visible && p.material.hair>0 && !p.material.fiberRibbon)
            data->surfaceDirty=true;
        p.visible=visible;
        return;
    }
    for(auto& p:data->parts) for(auto& section:p.sections)
        if(section.name==name) { section.visible=visible; return; }
    throw std::runtime_error("Unknown section "+name);
}
void Rig::preserveVolume(const std::string& mesh,float strength) {
    if(!(strength>=0 && strength<=1)) throw std::invalid_argument("Invalid volume weight");
    for(auto& p:data->parts) if(p.name==mesh) {
        std::vector<float> maxWeight(p.rest.size());
        p.dominant.resize(p.rest.size());
        for(unsigned k=0;k<p.bones.size();++k)
            for(auto [i,w]:p.bones[k].weights)
                if(w>maxWeight[i]) { maxWeight[i]=w; p.dominant[i]=k; }
        if(std::find(maxWeight.begin(),maxWeight.end(),0.f)!=maxWeight.end())
            throw std::invalid_argument("Unweighted vertex in "+mesh);
        p.palette.resize(p.bones.size());
        p.blends.resize(p.rest.size());
        p.volume=strength;
        return;
    }
    throw std::invalid_argument("Missing mesh "+mesh);
}
bool Rig::usingRigidBlend(const std::string& mesh) const {
    for(auto& p:data->parts) if(p.name==mesh) return p.rigidBlend;
    throw std::invalid_argument("Missing mesh "+mesh);
}
void Rig::addCorrective(const std::string& mesh,const std::string& name,
                        const std::function<Vec3(Vec3,Vec3)>& displacement) {
    for(auto& p:data->parts) if(p.name==mesh) {
        if(p.shapes.contains(name)) throw std::invalid_argument("Duplicate corrective "+name);
        std::vector<Vec3> offsets,base(p.rest.size()),posed(p.rest.size());
        for(auto& v:p.rest) offsets.push_back(displacement(v.position,v.normal));
        // Preserve the artist's smoothing and UV seams by adding only
        // the change in area-weighted geometric normals.
        for(size_t t=0;t<p.triangles.size();t+=3) {
            auto i=p.triangles[t],j=p.triangles[t+1],k=p.triangles[t+2];
            auto a=p.rest[j].position-p.rest[i].position,b=p.rest[k].position-p.rest[i].position;
            auto n=a.cross(b),m=(a+offsets[j]-offsets[i]).cross(b+offsets[k]-offsets[i]);
            for(auto index:{i,j,k}) {
                base[index]=base[index]+n;
                posed[index]=posed[index]+m;
            }
        }
        std::vector<Delta> deltas;
        for(unsigned i=0;i<p.rest.size();i++) {
            Vec3 dn{};
            if(base[i].dot(base[i])>1.e-14f && posed[i].dot(posed[i])>1.e-14f)
                dn=posed[i].unit()-base[i].unit();
            if(offsets[i].dot(offsets[i])+dn.dot(dn)>1.e-12f) deltas.push_back({i,offsets[i],dn});
        }
        p.shapes.emplace(name,std::move(deltas));
        return;
    }
    throw std::invalid_argument("Missing mesh "+mesh);
}
void Rig::bindFaceSurface(const std::string& section) {
    for(auto& p:data->parts) for(auto& s:p.sections) if(s.name==section) {
        data->surfaceDirty=true;
        s.faceSurface=true;
        p.facial=true;
        p.surface={};
        return;
    }
    throw std::invalid_argument("Missing facial section "+section);
}
void Rig::configureFibers(const std::string& mesh) {
    for(auto& p:data->parts) if(p.name==mesh) {
        if(p.rest.size()%2) throw std::invalid_argument("Incomplete paired fiber");
        // Preserve the original shade in the integer part and interpolate a
        // width coordinate within each triangle. Constant-U lines now follow
        // the actual strand even after skinning and secondary motion.
        for(size_t i=0;i<p.rest.size();i+=2) {
            auto& a=p.rest[i]; auto& b=p.rest[i+1];
            if(a.u!=b.u || a.v!=b.v || !(a.u>=0 && a.u<=1 && a.v>=0 && a.v<=1))
                throw std::invalid_argument("Expected paired fiber UVs");
        }
        for(size_t i=0;i<p.rest.size();i+=2) {
            float shade=std::floor(p.rest[i].u*1023.f);
            p.output[i].u=shade+.125f;
            p.output[i+1].u=shade+.875f;
        }
        p.material.fiberRibbon=true;
        data->surfaceDirty=true;
        if(p.mesh) p.uploadHair();
        return;
    }
    throw std::invalid_argument("Missing fiber mesh "+mesh);
}
void Rig::configureLocks(const std::string& mesh,unsigned samples,unsigned ribbons) {
    for(auto& p:data->parts) if(p.name==mesh) {
        if(samples<2 || !ribbons || samples>p.rest.size()/2/ribbons)
            throw std::invalid_argument("Invalid lock dimensions");
        const size_t count=2*size_t(samples)*ribbons;
        if(p.rest.size()%count) throw std::invalid_argument("Incomplete hair guide");
        for(size_t i=0;i<p.rest.size();i+=2) {
            auto& a=p.rest[i]; auto& b=p.rest[i+1];
            float t=float((i/2)%samples)/(samples-1);
            if(a.u!=b.u || a.v!=b.v || std::abs(a.v-(p.rest.front().v>.5f?1-t:t))>.001f)
                throw std::invalid_argument("Hair guide UV order changed");
        }
        p.samples=samples;
        p.ribbons=ribbons;
        p.locks.resize(p.rest.size()/count);
        return;
    }
    throw std::invalid_argument("Missing hair guide "+mesh);
}
float Rig::maxLockOffset() const {
    float maximum=0;
    for(const auto& part:data->parts) for(const auto& lock:part.locks) {
        float distance=sqrtf(lock.tip.dot(lock.tip));
        if(!std::isfinite(distance)) throw std::runtime_error("Invalid hair displacement");
        maximum=std::max(maximum,distance);
    }
    return maximum;
}
void Rig::evaluate(const Pose& pose) {
    for(auto& j:data->joints) {
        j.delta=j.parent<0?M::identity():data->joints[j.parent].delta;
        auto physical=pose.physicsPose.find(j.name);
        if(physical!=pose.physicsPose.end() && pose.physicsWeight>=1) {
            j.delta=physical->second;
            continue;
        }
        auto found=pose.joints.find(j.name);
        if(found==pose.joints.end() && physical==pose.physicsPose.end()) continue;
        Vec3 p=transform(j.bind,{},1);
        if(found!=pose.joints.end())
            j.delta=j.delta*M::translation(p.x,p.y,p.z)*found->second*M::translation(-p.x,-p.y,-p.z);
        if(physical==pose.physicsPose.end() || pose.physicsWeight<=0) continue;
        // Interpolate rotations around the parent's current joint anchor.
        // Fade solver anchor errors continuously when leaving a physical pose.
        DualQuaternion animated,fallen,blend;
        if(!animated.setRigid(j.delta) || !fallen.setRigid(physical->second)) continue;
        float t=pose.physicsWeight;
        blend.add(animated,1-t,animated);
        blend.add(fallen,t,animated);
        blend.normalize();
        auto anchor=animated.transform(p);
        float u=std::clamp((t-.72f)/.28f,0.f,1.f);
        float translation=j.name=="Hips"?t:u*u*(3-2*u);
        anchor=anchor*(1-translation)+fallen.transform(p)*translation;
        Vec3 columns[]={blend.rotate({1,0,0}),blend.rotate({0,1,0}),blend.rotate({0,0,1}),anchor-blend.rotate(p)};
        for(int i=0;i<4;i++) {
            j.delta.at(0,i)=columns[i].x;
            j.delta.at(1,i)=columns[i].y;
            j.delta.at(2,i)=columns[i].z;
        }
    }
    detail::LidMotion lids(pose);
    auto deformPart=[&](Part& p){if(p.visible)p.deform(pose,data->joints,lids);};
#ifdef _MSC_VER
    concurrency::parallel_for_each(data->parts.begin(),data->parts.end(),deformPart);
#else
    std::for_each(data->parts.begin(),data->parts.end(),deformPart);
#endif
    for(auto& p:data->parts)if(p.visible){
        if(p.mesh && (p.material.hair>0 || p.material.fiberRibbon))p.uploadHair();
        for(auto& section:p.sections)if(section.faceSurface)section.mesh->setFaceStrain(section.strain);
    }
}
std::unique_ptr<Mesh3D> Rig::bakePart(const std::string& name) const {
    for(const auto& part:data->parts) if(part.name==name && part.mesh && part.visible)
        return std::make_unique<Mesh3D>(part.output,part.triangles);
    throw std::invalid_argument("Expected a visible whole part: "+name);
}
Vec3 Rig::bindPosition(const std::string& name) const {
    return transform(data->joints.at(data->lookup.at(name)).bind,{},1);
}
Matrix4 Rig::attachment(const std::string& name) const {
    return data->joints.at(data->lookup.at(name)).delta;
}
void Rig::submit(Scene3D& scene,const Matrix4& model) const {
    if(data->surfaceDirty) data->prepareSurfaces();
    // Bound the deformed surface, including cloth and smoothed seams.
    // The tight reflected frustum of a puddle often misses the head entirely.
    auto submitPart=[&](const Mesh3D& mesh,const Material3D& material,
                        const std::vector<Vertex3D>& vertices,float radius2=0) {
        auto& obj=scene.objects.emplace_back(Instance3D{mesh,model,material});
        if(vertices.empty() || material.foliage>0 || (material.fiberRibbon && radius2==0)) return;
        Vec3 lo=vertices.front().position,hi=lo;
        for(auto& v:vertices) {
            Vec3 p=v.position;
            lo={std::min(lo.x,p.x),std::min(lo.y,p.y),std::min(lo.z,p.z)};
            hi={std::max(hi.x,p.x),std::max(hi.y,p.y),std::max(hi.z,p.z)};
        }
        // A camera-facing fiber can rotate out of its original plane.
        float stretch2=0;
        if(radius2>0) for(int r=0;r<3;r++) for(int c=0;c<3;c++)
            stretch2+=model.at(r,c)*model.at(r,c);
        float margin=.0005f+2.f*std::sqrt(radius2*stretch2);
        Vec3 h=(hi-lo)*.5f;
        auto support=[&](int i) {
            return std::abs(model.at(i,0))*h.x+std::abs(model.at(i,1))*h.y+
                std::abs(model.at(i,2))*h.z+margin;
        };
        obj.boundsCenter=transform(model,(lo+hi)*.5f,1);
        obj.boundsHalfSize={support(0),support(1),support(2)};
    };
    for(auto& p:data->parts) {
        if(!p.visible) continue;
        if(p.mesh) submitPart(*p.mesh,p.material,p.output,p.fiberRadius2);
        if(p.mesh && p.wisps.mesh && p.material.hair>0 && !p.material.fiberRibbon) {
            Material3D fiber;
            fiber.hair=p.material.hair;
            fiber.fiberRibbon=true;
            fiber.color=p.material.hairDye;
            fiber.roughness=.64f;
            submitPart(*p.wisps.mesh,fiber,p.wisps.vertices,p.wisps.radius2);
        }
        for(auto& part:p.sections) if(part.visible) {
            auto material=p.material;
            material.faceDetail=part.faceSurface;
            if(material.cornea>0) material.headFrame=material.headFrame*part.local;
            submitPart(*part.mesh,material,part.vertices);
        }
    }
}
}
