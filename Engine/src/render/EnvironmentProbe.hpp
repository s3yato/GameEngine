#pragma once
#include <atlas/render/Renderer3D.hpp>
#include <atlas/graphics/Shader.hpp>
#include <glad/glad.h>
#include <algorithm>
#include <stdexcept>

namespace atlas::detail {
// Publish a complete cubemap only. The other texture is either being
// captured or is the previous environment during a short crossfade.
class ProbeCache {
    Shader filter{ATLAS_SHADER_DIR "/screen.vert",ATLAS_SHADER_DIR "/prefilter.frag"};
    GLuint maps[3]{},fbo{},depth{};
    int size=0,front=0,next=0;
    Vec3 centers[2]{};
    unsigned version=0,lighting=0,pendingLighting=0;
    const Scene3D* owner=nullptr;
    float published=0,blend=1;
    bool valid=false;
    void prefilter(GLuint screen,int back) {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_CUBE_MAP,maps[2]);
        glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,0);
        glDisable(GL_DEPTH_TEST);
        glBindVertexArray(screen);
        filter.use();
        glUniform1i(filter.location("radiance"),0);
        for(int level=1;level<=lastMip();level++) {
            glViewport(0,0,size>>level,size>>level);
            glUniform1f(filter.location("roughness"),float(level)/lastMip());
            for(int face=0;face<6;face++) {
                glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,
                    GL_TEXTURE_CUBE_MAP_POSITIVE_X+face,maps[back],level);
                glUniform1i(filter.location("face"),face);
                glDrawArrays(GL_TRIANGLES,0,3);
            }
        }
        glEnable(GL_DEPTH_TEST);
        glBindTexture(GL_TEXTURE_CUBE_MAP,0);
        glBindFramebuffer(GL_FRAMEBUFFER,0);
    }
    void allocate(int n) {
        if(size==n) return;
        glActiveTexture(GL_TEXTURE10);
        for(auto id:maps) {
            glBindTexture(GL_TEXTURE_CUBE_MAP,id);
            for(int i=0;i<6;i++) glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X+i,0,GL_RGBA16F,n,n,0,GL_RGBA,GL_FLOAT,nullptr);
            glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
            glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            for(auto axis:{GL_TEXTURE_WRAP_S,GL_TEXTURE_WRAP_T,GL_TEXTURE_WRAP_R})
                glTexParameteri(GL_TEXTURE_CUBE_MAP,axis,GL_CLAMP_TO_EDGE);
            glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
        }
        glBindRenderbuffer(GL_RENDERBUFFER,depth);
        glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT24,n,n);
        size=n;
        valid=false;
    }
public:
    ProbeCache() {
        glGenTextures(3,maps);
        glGenFramebuffers(1,&fbo);
        glGenRenderbuffers(1,&depth);
        allocate(1);
        glActiveTexture(GL_TEXTURE0);
    }
    ProbeCache(const ProbeCache&)=delete;
    ~ProbeCache() {
        glDeleteTextures(3,maps);
        glDeleteFramebuffers(1,&fbo);
        glDeleteRenderbuffers(1,&depth);
    }
    void bind(bool reading) const {
        glActiveTexture(GL_TEXTURE10);
        glBindTexture(GL_TEXTURE_CUBE_MAP,maps[front]);
        glActiveTexture(GL_TEXTURE11);
        glBindTexture(GL_TEXTURE_CUBE_MAP,maps[reading && blend<1?1-front:front]);
        glActiveTexture(GL_TEXTURE0);
    }
    int lastMip() const { return std::max(1,int(std::log2(float(size)))-2); }
    Vec3 position() const { return centers[front]; }
    Vec3 previous() const { return centers[1-front]; }
    float transition() const { return blend; }
    template<class Render>
    void update(const Scene3D& scene,float time,GLuint screen,Render render) {
        auto& p=scene.probe;
        if(!p.resolution) { valid=false; next=0; blend=1; return; }
        if(p.resolution<16 || p.resolution>1024 || !(p.range>.1f && p.range<1e6f) ||
           !(p.refreshDistance>=0 && p.strength>=0 && p.transitionSeconds>0))
            throw std::invalid_argument("Invalid reflection probe settings");
        allocate(p.resolution);
        bool reset=!valid || owner!=&scene || version!=p.revision;
        if(reset) { next=0; blend=1; }
        else {
            if(blend<1) blend=time<published?1:std::clamp((time-published)/p.transitionSeconds,0.f,1.f);
            Vec3 delta=p.position-position();
            if(blend<1 || (!next && lighting==p.lightingRevision && delta.dot(delta)<=p.refreshDistance*p.refreshDistance)) return;
        }
        const int back=1-front;
        // Remember which request began this capture. Changes during the
        // six faces are coalesced into the next complete cube.
        if(!next) {
            centers[back]=p.position;
            pendingLighting=p.lightingRevision;
        }
        constexpr Vec3 directions[]={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
        constexpr Vec3 ups[]={{0,-1,0},{0,-1,0},{0,0,1},{0,0,-1},{0,-1,0},{0,-1,0}};
        glBindFramebuffer(GL_FRAMEBUFFER,fbo);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,depth);
        glViewport(0,0,size,size);
        bind(false);
        do {
            glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,
                GL_TEXTURE_CUBE_MAP_POSITIVE_X+next,maps[2],0);
            if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)
                throw std::runtime_error("Incomplete environment capture");
            Camera3D cam{centers[back],centers[back]+directions[next],ups[next],90,.05f,p.range};
            render(cam);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_CUBE_MAP,maps[back]);
            glCopyTexSubImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X+next,0,0,0,0,0,size,size);
            glBindTexture(GL_TEXTURE_CUBE_MAP,0);
            ++next;
        } while(reset && next<6);
        if(next==6) {
            prefilter(screen,back);
            front=back; next=0; owner=&scene; version=p.revision; valid=true;
            lighting=pendingLighting; published=time; blend=reset?1:0;
        }
    }
};
}
