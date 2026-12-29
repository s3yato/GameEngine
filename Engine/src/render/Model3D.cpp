#include <atlas/render/Renderer3D.hpp>
#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

namespace atlas {
// Bake node transforms into one static triangle mesh. Materials are assigned by the caller.
Mesh3D Mesh3D::loadStatic(const char* path, bool flipV) {
    Assimp::Importer importer;
    const auto* scene=importer.ReadFile(path,aiProcess_PreTransformVertices |
        aiProcess_Triangulate | aiProcess_GenSmoothNormals | aiProcess_JoinIdenticalVertices |
        aiProcess_SortByPType | aiProcess_ValidateDataStructure);
    if (!scene) throw std::runtime_error(importer.GetErrorString());
    std::vector<Vertex3D> vertices;
    std::vector<unsigned> indices;
    for (unsigned i=0;i<scene->mNumMeshes;++i) {
        const auto& mesh=*scene->mMeshes[i];
        if (!(mesh.mPrimitiveTypes & aiPrimitiveType_TRIANGLE)) continue;
        unsigned offset=vertices.size();
        for (unsigned k=0;k<mesh.mNumVertices;k++) {
            auto p=mesh.mVertices[k], n=mesh.mNormals[k];
            auto uv=mesh.HasTextureCoords(0)?mesh.mTextureCoords[0][k]:aiVector3D{};
            vertices.push_back({{p.x,p.y,p.z},{n.x,n.y,n.z},uv.x,flipV?1.f-uv.y:uv.y});
        }
        for (unsigned j=0;j<mesh.mNumFaces;++j) {
            const auto& f=mesh.mFaces[j];
            if (f.mNumIndices==3)
                for(int k=0;k<3;++k) indices.push_back(offset+f.mIndices[k]);
        }
    }
    return {vertices,indices};
}
}
