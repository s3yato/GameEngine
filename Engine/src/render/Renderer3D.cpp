#include <atlas/render/Renderer3D.hpp>
#include <atlas/render/RayVolume.hpp>
#include <atlas/graphics/Shader.hpp>
#include <atlas/graphics/Texture.hpp>
#include "EnvironmentProbe.hpp"
#include "MirrorBounds.hpp"
#include <algorithm>
#include <array>
#include <string>
#include <unordered_map>
#include "PathTree.hpp"
#ifdef ATLAS_HAS_DXR
#include "DxrCity.hpp"
#endif

namespace atlas {
#ifndef ATLAS_HAS_DXR
bool Renderer3D::supportsDxr() { return false; }
#endif
namespace {
Matrix4 lookAt(Vec3 eye, Vec3 target, Vec3 up) {
    Vec3 z = (eye-target).unit(), x = up.cross(z).unit(), y = z.cross(x);
    Matrix4 m = Matrix4::identity();
    int i=0;
    for (Vec3 n : {x,y,z}) {
        m.at(i,0)=n.x; m.at(i,1)=n.y; m.at(i,2)=n.z;
        m.at(i++,3)=-n.dot(eye);
    }
    return m;
}

// Separate passes have distinct clip planes, especially for offscreen casters.
bool outside(const Matrix4& vp,const Instance3D& obj) {
    auto h=obj.boundsHalfSize;
    if(h.dot(h)==0) return false;
    for(int row=0;row<3;row++) for(float sign:{-1.f,1.f}) {
        auto plane=[&](int i){return vp.at(3,i)+sign*vp.at(row,i);};
        Vec3 n{plane(0),plane(1),plane(2)};
        float support=std::abs(n.x)*h.x+std::abs(n.y)*h.y+std::abs(n.z)*h.z;
        if(n.dot(obj.boundsCenter)+plane(3)+support<0) return true;
    }
    return false;
}

// Conservative maxima from vegetation.glsl, including contact with both feet.
Vec3 windBounds(float amplitude) {
    return amplitude>0 ? Vec3{.26f+1.32f*amplitude,.24f,.26f+.36f*amplitude} : Vec3{};
}

void bind(int slot, GLuint texture) {
    glActiveTexture(GL_TEXTURE0+slot);
    glBindTexture(GL_TEXTURE_2D,texture);
}

struct Target {
    GLuint fbo{}, texture{}, depth{}, film{}, motion{};
    int width{}, height{};
    Target() {
        glGenFramebuffers(1,&fbo);
        glGenTextures(1,&texture);
        glGenRenderbuffers(1,&depth);
    }
    ~Target() {
        glDeleteFramebuffers(1,&fbo);
        glDeleteTextures(1,&texture);
        glDeleteTextures(1,&film);
        glDeleteTextures(1,&motion);
        glDeleteRenderbuffers(1,&depth);
    }
    enum Kind { Color, Scene, Shadow, WetScene, Pair };
    void begin(int w, int h, Kind kind, bool track=false) {
        glBindFramebuffer(GL_FRAMEBUFFER,fbo);
        glViewport(0,0,w,h);
        if (w==width && h==height && (kind==WetScene || kind==Pair)==bool(film) && track==bool(motion)) return;
        if(motion) {
            glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT2,GL_TEXTURE_2D,0,0);
            glDeleteTextures(1,&motion);
            motion=0;
            glDrawBuffer(GL_COLOR_ATTACHMENT0);
        }
        if(film) { glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT1,GL_TEXTURE_2D,0,0);
            glDeleteTextures(1,&film); film=0; glDrawBuffer(GL_COLOR_ATTACHMENT0); }
        bool shadow = kind==Shadow;
        bind(0,texture);
        glTexImage2D(GL_TEXTURE_2D,0,shadow?GL_DEPTH_COMPONENT24:GL_RGBA16F,
            w,h,0,shadow?GL_DEPTH_COMPONENT:GL_RGBA,GL_FLOAT,nullptr);
        for (auto p : {GL_TEXTURE_MIN_FILTER,GL_TEXTURE_MAG_FILTER})
            glTexParameteri(GL_TEXTURE_2D,p,GL_LINEAR);
        for (auto p : {GL_TEXTURE_WRAP_S,GL_TEXTURE_WRAP_T})
            glTexParameteri(GL_TEXTURE_2D,p,GL_CLAMP_TO_EDGE);
        glFramebufferTexture2D(GL_FRAMEBUFFER,shadow?GL_DEPTH_ATTACHMENT:GL_COLOR_ATTACHMENT0,
            GL_TEXTURE_2D,texture,0);
        if (shadow) {
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_COMPARE_MODE,GL_COMPARE_REF_TO_TEXTURE);
            glDrawBuffer(GL_NONE);
            glReadBuffer(GL_NONE);
        }
        if(kind==WetScene || kind==Pair) {
            glGenTextures(1,&film);
            bind(0,film);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA16F,w,h,0,GL_RGBA,GL_FLOAT,nullptr);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
            glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT1,GL_TEXTURE_2D,film,0);
            const GLenum outputs[]={GL_COLOR_ATTACHMENT0,GL_COLOR_ATTACHMENT1};
            glDrawBuffers(2,outputs);
        }
        if(track) {
            glGenTextures(1,&motion);
            bind(0,motion);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA16F,w,h,0,GL_RGBA,GL_FLOAT,nullptr);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
            glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT2,GL_TEXTURE_2D,motion,0);
            const GLenum outputs[]={GL_COLOR_ATTACHMENT0,film?GLenum(GL_COLOR_ATTACHMENT1):GLenum(GL_NONE),GL_COLOR_ATTACHMENT2};
            glDrawBuffers(3,outputs);
        }
        if (kind==Scene || kind==WetScene) {
            glBindRenderbuffer(GL_RENDERBUFFER,depth);
            glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT24,w,h);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,depth);
        }
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)
            throw std::runtime_error("Incomplete 3D framebuffer");
        width=w; height=h;
    }
};
// Multisample the portrait only. Keep the four depths available for the
// focus pass instead of averaging foreground hair with distant scenery.
struct PortraitSamples {
    GLuint fbo{},depth{},tex[2]{};
    GLint maxSamples{};
    int width=0,height=0;
    PortraitSamples() {
        glGetIntegerv(GL_MAX_COLOR_TEXTURE_SAMPLES,&maxSamples);
    }
    void release() {
        if(!fbo) return;
        glDeleteFramebuffers(1,&fbo);
        glDeleteRenderbuffers(1,&depth);
        glDeleteTextures(2,tex);
        fbo=0; width=height=0;
    }
    ~PortraitSamples() { release(); }
    bool begin(int w,int h) {
        if(maxSamples<4) return false;
        if(w!=width || h!=height) {
            release();
            glGenFramebuffers(1,&fbo);
            glGenTextures(2,tex);
            glGenRenderbuffers(1,&depth);
            glBindFramebuffer(GL_FRAMEBUFFER,fbo);
            glBindRenderbuffer(GL_RENDERBUFFER,depth);
            glRenderbufferStorageMultisample(GL_RENDERBUFFER,4,GL_DEPTH_COMPONENT24,w,h);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,depth);
            const GLenum outputs[]={GL_COLOR_ATTACHMENT0,GL_COLOR_ATTACHMENT1};
            for(int i=0;i<2;++i) {
                glBindTexture(GL_TEXTURE_2D_MULTISAMPLE,tex[i]);
                glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE,4,GL_RGBA16F,w,h,GL_TRUE);
                glFramebufferTexture2D(GL_FRAMEBUFFER,outputs[i],GL_TEXTURE_2D_MULTISAMPLE,tex[i],0);
            }
            glBindTexture(GL_TEXTURE_2D_MULTISAMPLE,0);
            glDrawBuffers(2,outputs);
            if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE) {
                release(); maxSamples=0;
                return false;
            }
            width=w; height=h;
        }
        glBindFramebuffer(GL_FRAMEBUFFER,fbo);
        glViewport(0,0,w,h);
        glEnable(GL_MULTISAMPLE);
        return true;
    }
    void resolve(Target& target,Shader& shader,float focus) {
        target.begin(width,height,Target::WetScene);
        shader.use();
        glUniform1f(shader.location("focus"),focus);
        glUniform1i(shader.location("sceneSamples"),0);
        glUniform1i(shader.location("filmSamples"),1);
        for(int i=0;i<2;i++) {
            glActiveTexture(GL_TEXTURE0+i);
            glBindTexture(GL_TEXTURE_2D_MULTISAMPLE,tex[i]);
        }
        glDrawArrays(GL_TRIANGLES,0,3);
        for(int i=1;i>=0;i--) {
            glActiveTexture(GL_TEXTURE0+i);
            glBindTexture(GL_TEXTURE_2D_MULTISAMPLE,0);
        }
    }
};
void vec(const Shader& s,const char* name,Vec3 v) {
    glUniform3f(s.location(name),v.x,v.y,v.z);
}
}
Matrix4 Camera3D::viewProjection(float aspect) const {
    if (aspect<=0 || fov<=0 || fov>=180 || nearClip<=0 || farClip<=nearClip)
        throw std::invalid_argument("Invalid camera frustum");
    return Matrix4::perspective(fov,aspect,nearClip,farClip)*lookAt(eye,target,up);
}

Matrix4 SunShadows::projection(Vec3 center,Vec3 direction,float outerRadius,bool detail) const {
    float radius=detail?detailRadius:outerRadius;
    int resolution=detail?detailResolution:2048;
    if(!(radius>0 && radius<=outerRadius && outerRadius>.01f && std::isfinite(outerRadius))
        || resolution<64 || resolution>4096)
        throw std::invalid_argument("Invalid sun shadow extent or resolution");
    auto sun=direction.unit();
    auto vp=Matrix4::orthographic(-radius,radius,-radius,radius,.01f,4*outerRadius) *
        lookAt(center+sun*(2*outerRadius),center,std::abs(sun.y)>.99f?Vec3{1,0,0}:Vec3{0,1,0});
    for(int i=0;i<2;i++)
        vp.at(i,3)=std::round(vp.at(i,3)*(.5f*resolution))*(2.f/resolution);
    return vp;
}

struct Renderer3D::Impl {
    Shader depth{ATLAS_SHADER_DIR "/depth.vert",ATLAS_SHADER_DIR "/depth.frag"};
    Shader prepass{ATLAS_SHADER_DIR "/lit.vert",ATLAS_SHADER_DIR "/depth.frag"};
    Shader landscape{ATLAS_SHADER_DIR "/lit.vert",ATLAS_SHADER_DIR "/lit.frag","LANDSCAPE_PASS"};
    Shader filaments{ATLAS_SHADER_DIR "/lit.vert",ATLAS_SHADER_DIR "/lit.frag","FIBER_PASS"};
    Shader face{ATLAS_SHADER_DIR "/lit.vert",ATLAS_SHADER_DIR "/lit.frag","FACE_PASS"};
    Shader lit{ATLAS_SHADER_DIR "/lit.vert",ATLAS_SHADER_DIR "/lit.frag"};
    Shader leaves{ATLAS_SHADER_DIR "/lit.vert",ATLAS_SHADER_DIR "/lit.frag","FOLIAGE_PASS"};
    std::vector<const Instance3D*> greenery;
    Shader disc{ATLAS_SHADER_DIR "/screen.vert",ATLAS_SHADER_DIR "/disc.frag"};
    Shader isolate{ATLAS_SHADER_DIR "/screen.vert",ATLAS_SHADER_DIR "/backdrop.frag"};
    Shader down{ATLAS_SHADER_DIR "/screen.vert",ATLAS_SHADER_DIR "/down.frag"};
    Shader drops{ATLAS_SHADER_DIR "/rain.vert",ATLAS_SHADER_DIR "/rain.frag"};
    Shader volume{ATLAS_SHADER_DIR "/screen.vert",ATLAS_SHADER_DIR "/atmosphere.frag"};
    Shader airFilter{ATLAS_SHADER_DIR "/screen.vert",ATLAS_SHADER_DIR "/air_filter.frag"};
    Shader transport{ATLAS_SHADER_DIR "/screen.vert",ATLAS_SHADER_DIR "/transport.frag"};
    Shader pathShader{ATLAS_SHADER_DIR "/screen.vert",ATLAS_SHADER_DIR "/paths.frag"};
    PathTree pathTree;
#ifdef ATLAS_HAS_DXR
    std::shared_ptr<DxrCity> dxr;
#endif
    Target pathLight;
    unsigned sampleIndex=0;
    Shader temporal{ATLAS_SHADER_DIR "/screen.vert",ATLAS_SHADER_DIR "/temporal.frag"};
    Shader post{ATLAS_SHADER_DIR "/screen.vert",ATLAS_SHADER_DIR "/post.frag"};
    Mesh3D box = Mesh3D::cube();
    Shader resolveShader{ATLAS_SHADER_DIR "/screen.vert",ATLAS_SHADER_DIR "/resolve.frag"};
    PortraitSamples samples;
    detail::ProbeCache environment;
    struct Pose { const Mesh3D* mesh; unsigned generation; Matrix4 model; };
    std::unordered_map<unsigned,Pose> priorPoses,nextPoses;
    Vec3 feet[2]{},steps[2]{};
    bool wasBrushing=false;
    Target history[2];
    const Scene3D* owner=nullptr;
    unsigned revision=0, phase=0;
    int last=0;
    float lastTime=0;
    Camera3D previousCamera;
    Matrix4 previousVP=Matrix4::identity();
    Target atmosphere,filteredAir,shadow, detailShadow, fillShadow, reflection, secondary, hdr, processed, backdrop, blurred, glow[5];
    GLuint screen{}, white{}, emptyGrid{}, rawDepth{};
    Impl() {
        glGenSamplers(1,&rawDepth);
        glSamplerParameteri(rawDepth,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glSamplerParameteri(rawDepth,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glSamplerParameteri(rawDepth,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glSamplerParameteri(rawDepth,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        glGenVertexArrays(1,&screen);
        glGenTextures(1,&white);
        bind(0,white);
        const unsigned pixel=0xffffffff;
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,&pixel);
        glGenTextures(1,&emptyGrid);
        glBindTexture(GL_TEXTURE_3D,emptyGrid);
        const unsigned clear=0;
        glTexImage3D(GL_TEXTURE_3D,0,GL_RGBA8,1,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,&clear);
    }
    ~Impl() { glDeleteTextures(1,&emptyGrid); glDeleteSamplers(1,&rawDepth); glDeleteTextures(1,&white); glDeleteVertexArrays(1,&screen); }

    void draw(const Scene3D& s,int width,int height,float time) {
#ifdef ATLAS_HAS_DXR
        if(s.citySkyline && s.indirectLight && !s.objects.empty() && Renderer3D::supportsDxr()) {
            drawDxr(dxr,s,width,height,time);
            return;
        }
#endif
        if(!(s.renderScale>=.5f && s.renderScale<=1))
            throw std::invalid_argument("Invalid render scale");
        int w=std::max(1,int(std::lround(width*s.renderScale)));
        int h=std::max(1,int(std::lround(height*s.renderScale)));
        if(s.canopy && !(s.skyAccessSpan>0 && s.canopySpacing>0))
            throw std::invalid_argument("Invalid canopy dimensions");
        auto vp = s.camera.viewProjection(float(width)/height);
        const auto& air=s.atmosphere;
        bool withRays=s.rays && s.rayStrength>0;
        bool withVolume=air.density>0 || withRays;
        if(!(air.density>=0 && std::isfinite(air.density))) throw std::invalid_argument("Invalid air density");
        if(withVolume && !(air.steps>=4 && air.steps<=96 && air.downsample>=1 && air.downsample<=6 &&
                            air.density>=0 && air.range>0 && air.heightFalloff>=0 &&
                            air.variation>=0 && air.variation<=1 && air.sunStrength>=0 && std::abs(air.anisotropy)<.95f))
            throw std::invalid_argument("Invalid atmosphere settings");
        bool accumulate=s.temporalAA && s.aperture==0;
        auto delta=s.camera.eye-previousCamera.eye;
        bool reuse=accumulate && owner==&s && revision==s.historyRevision &&
            w==history[last].width && h==history[last].height &&
            time>=lastTime && time-lastTime<.15f && delta.dot(delta)<2.25f &&
            std::abs(previousCamera.fov-s.camera.fov)<3 &&
            (previousCamera.target-previousCamera.eye).unit().dot((s.camera.target-s.camera.eye).unit())>.9f;
        owner=nullptr;
        if(reuse) {
            // Eight stratified subpixel positions, zero mean on both axes.
            constexpr int pattern[8][2]={{1,-3},{-3,5},{5,1},{-5,-5},{3,7},{-1,-1},{7,-7},{-7,3}};
            auto& shift=pattern[phase++%8];
            for(int i=0;i<4;i++) {
                vp.at(0,i)+=shift[0]*vp.at(3,i)/(8.f*w);
                vp.at(1,i)+=shift[1]*vp.at(3,i)/(8.f*h);
            }
        } else phase=0;
        Vec3 sun = s.sunDirection.unit();
        float r = s.shadowRadius;
        if (r<=0 || s.lights.size()>8) throw std::invalid_argument("Invalid lighting settings");
        auto center = s.camera.target;
        auto lightVP=s.shadows.projection(center,sun,r,false);
        bool detailed=s.shadows.detailRadius!=0;
        auto detailVP=detailed?s.shadows.projection(center,sun,r,true):lightVP;
        glDisable(GL_BLEND);
        glDisable(GL_CULL_FACE);
        glDisable(GL_FRAMEBUFFER_SRGB);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        depth.use();
        auto plantMotion=[&](Shader& shader) {
            glUniform1f(shader.location("time"),time);
            glUniform1i(shader.location("brush"),s.brush);
            vec(shader,"footfalls[0]",s.footfalls[0]);
            vec(shader,"footfalls[1]",s.footfalls[1]);
            vec(shader,"contacts[0]",s.contacts[0]);
            vec(shader,"contacts[1]",s.contacts[1]);
        };
        plantMotion(depth);
        auto renderShadow=[&](Target& target,int size,const Matrix4& matrix,bool fill=false) {
            target.begin(size,size,Target::Shadow);
            glClear(GL_DEPTH_BUFFER_BIT);
            for (auto& obj : s.objects) if (obj.castsShadow && (!fill || obj.receiveFill) && !outside(matrix,obj)) {
                bind(0,white);
                if(obj.material.albedo && obj.material.alphaCutoff>0) obj.material.albedo->bind();
                glUniform1f(depth.location("cutoff"),obj.material.alphaCutoff);
                if(obj.material.alphaCutoff>0)
                    glUniform1i(depth.location("tapered"),obj.material.hair>0 && !obj.material.fiberRibbon);
                glUniform1f(depth.location("foliage"),obj.material.foliage);
                depth.setMat4("mvp",matrix*obj.model);
                obj.mesh.drawVisible(matrix,obj.model,windBounds(obj.material.foliage));
            }
        };
        renderShadow(shadow,2048,lightVP);
        if(detailed) renderShadow(detailShadow,s.shadows.detailResolution,detailVP);

        const PointLight* key=nullptr;
        Matrix4 keyVP=Matrix4::identity();
        float keyScale=0,keySlope=0;
        for(auto& l:s.lights) if(l.fillOnly && l.shadowFov!=0) {
            Vec3 axis=l.shadowTarget-l.position;
            if(key || !(axis.dot(axis)>.04f && l.sourceRadius>=0 && l.shadowFov>0 && l.shadowFov<175))
                throw std::invalid_argument("Invalid or duplicate shadowed fill");
            key=&l;
            Vec3 up=std::abs(axis.unit().y)>.99f?Vec3{1,0,0}:Vec3{0,1,0};
            Camera3D cone{l.position,l.shadowTarget,up,l.shadowFov,.2f,8.f};
            keyVP=cone.viewProjection(1);
            // Multiply the difference in inverse depths by the projected source radius.
            float focal=Matrix4::perspective(l.shadowFov,1,.2f,8.f).at(0,0);
            keyScale=.5f*l.sourceRadius*focal;
            keySlope=2.f/(4.875f*focal);
            renderShadow(fillShadow,s.aperture>0?1024:512,keyVP,true);
        }

        bind(15,white);
        if(s.skyPanorama) s.skyPanorama->bind();
        auto setupLighting=[&](Shader& pass) {
            pass.use();
            pass.setMat4("lightVP",lightVP);
            pass.setMat4("detailVP",detailVP);
            glUniform1f(pass.location("detailTexel"),detailed?
                s.shadows.detailRadius/(2*r*s.shadows.detailResolution):0.f);
            glUniform1i(pass.location("detailShadow"),8);
            glUniform2f(pass.location("storm"),s.rainfall,s.wetness);
            vec(pass,"sun",sun);
            vec(pass,"sunlight",s.sunlight);
            vec(pass,"zenith",s.zenith);
            glUniform1f(pass.location("fadeDistance"),s.fadeDistance);
            glUniform1i(pass.location("contactShadows"),s.contactShadows);
            glUniform1i(pass.location("footShadows"),s.footShadows);
            vec(pass,"horizon",s.horizon);
            glUniform1i(pass.location("citySkyline"),s.citySkyline);
            glUniform1i(pass.location("panorama"),15);
            glUniform1i(pass.location("hasPanorama"),s.skyPanorama!=nullptr);
            glUniform1f(pass.location("skyRotation"),s.skyRotation);
            vec(pass,"skyGain",s.skyGain);
            glUniform1f(pass.location("fog"),s.fog);
            plantMotion(pass);
            glUniform1i(pass.location("shadowMap"),1);
            glUniform1i(pass.location("skyAccess"),5);
            glUniform1f(pass.location("accessScale"),s.skyAccess && s.skyAccessSpan>0?1.f/s.skyAccessSpan:0);
            pass.setMat4("oldVP",previousVP);
            glUniform2f(pass.location("pixelSize"),1.f/w,1.f/h);
            glUniform1f(pass.location("oldTime"),lastTime);
            glUniform1i(pass.location("oldBrush"),wasBrushing);
            vec(pass,"oldFeet[0]",feet[0]);
            vec(pass,"oldFeet[1]",feet[1]);
            vec(pass,"oldSteps[0]",steps[0]);
            vec(pass,"oldSteps[1]",steps[1]);
        };
        auto isPlant=[](const Instance3D& obj) {
            return obj.material.foliage>0 && !obj.motionId && !obj.material.matteFiber &&
                   !obj.material.faceDetail && !obj.material.fiberRibbon && obj.material.skin==0 &&
                   obj.material.hair==0;
        };
        bool naturalLight=!s.citySkyline && s.strips.empty() &&
            std::none_of(s.lights.begin(),s.lights.end(),[](auto& l){return !l.fillOnly;});
        auto isLandscape=[&](const Instance3D& obj) {
            const auto& m=obj.material;
            return naturalLight && !obj.receiveFill && m.foliage==0 && !m.matteFiber &&
                !m.faceDetail && !m.fiberRibbon && m.skin==0 && m.hair==0 && m.cornea==0 &&
                m.alphaCutoff==0 && m.cloth==0 && (m.finish==Finish3D::Standard ||
                    m.finish==Finish3D::Trail || m.finish==Finish3D::Bark);
        };
        bool terrain=std::any_of(s.objects.begin(),s.objects.end(),isLandscape);
        setupLighting(leaves);
        auto setupSurface=[&](Shader& pass) {
            setupLighting(pass);
            glUniform1i(pass.location("blockerDepth"),9);
            glUniform1f(pass.location("sunSlope"),std::tan(std::clamp(s.shadows.angularRadius,0.f,.1f)));
            glUniform1i(pass.location("normalMap"),3);
            glUniform1i(pass.location("glossMap"),4);
            glUniform1i(pass.location("cover"),6);
            glUniform1i(pass.location("coverNormal"),7);
        };
        if(terrain) setupSurface(landscape);
        // Opaque ribbon geometry needs neither the card alpha test nor
        // texture maps. Keep the general path for custom fiber materials.
        auto isFilament=[](const Instance3D& obj) {
            const auto& m=obj.material;
            return m.fiberRibbon && m.hair>0 && !m.albedo && !m.normalMap && !m.glossMap &&
                !m.orm && !m.faceDetail && !m.matteFiber && !m.puddles && m.foliage==0 &&
                m.finish==Finish3D::Standard && m.alphaCutoff==0 && m.skin==0 && m.cornea==0 &&
                m.grain==0 && m.cloth==0 && m.weathering==0 && m.saturation==1;
        };
        bool hasFilaments=std::any_of(s.objects.begin(),s.objects.end(),isFilament);
        bool hasFaces=std::any_of(s.objects.begin(),s.objects.end(),
            [](auto& object){return object.material.faceDetail;});
        int worldLights=0,totalLights=0;
        bind(12,key?fillShadow.texture:shadow.texture);
        bind(13,key?fillShadow.texture:shadow.texture);
        glBindSampler(13,rawDepth);
        bind(8,detailed?detailShadow.texture:shadow.texture);
        bind(9,shadow.texture);
        glBindSampler(9,rawDepth);
        if(s.strips.size()>12) throw std::invalid_argument("Too many line lights");
        auto setupActorLighting=[&](Shader& pass) {
            worldLights=totalLights=0;
            setupSurface(pass);
            pass.setMat4("keyVP",keyVP);
            glUniform1f(pass.location("keyScale"),keyScale);
            glUniform1f(pass.location("keySlope"),keySlope);
            glUniform1i(pass.location("keyIndex"),-1);
            glUniform1i(pass.location("keyShadow"),12);
            glUniform1i(pass.location("keyDepth"),13);
            glUniform1i(pass.location("stripCount"),int(s.strips.size()));
            if(!s.strips.empty()) {
                float centers[12][4],axes[12][4],power[12][4];
                Vec3 low=s.strips.front().start,high=low;
                for(size_t i=0;i<s.strips.size();++i) {
                    auto& strip=s.strips[i];
                    auto half=(strip.end-strip.start)*.5f,c=strip.start+half;
                    float length=std::sqrt(half.dot(half));
                    if(!(length>.0001f && strip.radius>0 && strip.range>0))
                        throw std::invalid_argument("Invalid line light");
                    for(int j=0;j<3;j++) {
                        auto a=std::array{&Vec3::x,&Vec3::y,&Vec3::z}[j];
                        low.*a=std::min(low.*a,std::min(strip.start.*a,strip.end.*a)-strip.range);
                        high.*a=std::max(high.*a,std::max(strip.start.*a,strip.end.*a)+strip.range);
                        centers[i][j]=c.*a;
                        axes[i][j]=(half.*a)/length;
                        power[i][j]=strip.intensity.*a;
                    }
                    centers[i][3]=length;
                    axes[i][3]=strip.radius;
                    power[i][3]=1.f/(strip.range*strip.range);
                }
                vec(pass,"stripLow",low);
                vec(pass,"stripHigh",high);
                int count=int(s.strips.size());
                glUniform4fv(pass.location("stripCenter[0]"),count,centers[0]);
                glUniform4fv(pass.location("stripAxis[0]"),count,axes[0]);
                glUniform4fv(pass.location("stripPower[0]"),count,power[0]);
            }
            for(bool fill:{false,true}) for(const auto& l:s.lights) if(l.fillOnly==fill) {
                if(&l==key) glUniform1i(pass.location("keyIndex"),totalLights);
                auto suffix = "["+std::to_string(totalLights++)+"]";
                vec(pass,("positions"+suffix).c_str(),l.position);
                vec(pass,("intensities"+suffix).c_str(),l.intensity);
                if(!fill) ++worldLights;
            }
            glUniform1i(pass.location("worldLights"),worldLights);
            glUniform1f(pass.location("fillResponse"),std::clamp(s.probe.fillResponse,0.f,1.f));
        };
        if(hasFilaments) setupActorLighting(filaments);
        if(hasFaces) setupActorLighting(face);
        setupActorLighting(lit);
        int vehicleCount=int(std::min<size_t>(s.vehicleContacts.size(),12));
        glUniform1i(lit.location("vehicleCount"),vehicleCount);
        if(vehicleCount) {
            float pose[12][4],shape[12][4],lampGain[12];
            for(int i=0;i<vehicleCount;i++) {
                auto car=s.vehicleContacts[i];
                lampGain[i]=car.lamps;
                pose[i][0]=car.x; pose[i][1]=car.z;
                pose[i][2]=std::cos(car.heading); pose[i][3]=std::sin(car.heading);
                shape[i][0]=car.halfWidth; shape[i][1]=car.halfLength;
                shape[i][2]=car.trackRadius; shape[i][3]=car.axleOffset;
            }
            glUniform1fv(lit.location("vehicleLamps[0]"),vehicleCount,lampGain);
            glUniform4fv(lit.location("vehiclePose[0]"),vehicleCount,pose[0]);
            glUniform4fv(lit.location("vehicleShape[0]"),vehicleCount,shape[0]);
        }
        glUniform1i(lit.location("mirror"),2);
        // A common prefix lets scenery ignore actor-only fill lights.
        leaves.use();
        int sceneryLights=0;
        for(auto& light:s.lights) if(!light.fillOnly) {
            auto suffix="["+std::to_string(sceneryLights++)+"]";
            vec(leaves,("positions"+suffix).c_str(),light.position);
            vec(leaves,("intensities"+suffix).c_str(),light.intensity);
        }
        glUniform1i(leaves.location("worldLights"),sceneryLights);
        lit.use();
        bind(5,white);
        if(s.skyAccess) s.skyAccess->bind();
        bind(1,shadow.texture);
        bool portrait=s.aperture>0 && s.contactShadows;
        bool needsFilm=s.wetness>0 || s.contactShadows ||
            std::any_of(s.objects.begin(),s.objects.end(),[](auto& obj){
                return obj.material.skin>0 && obj.material.diffusionScale>0;
            });
        if(!portrait) samples.release();
        bool multisampled=false;
        float scale=s.aperture>0 && s.contactShadows ? std::clamp(3456.f/w,1.f,2.f) : 1.f;
        auto setupProbe=[&](Shader& shader,bool reading) {
            bind(14,white);
            if(s.canopy) s.canopy->bind();
            glUniform1i(shader.location("canopyMap"),14);
            glUniform3f(shader.location("canopyParams"),s.canopy && s.skyAccessSpan>0?1.f/s.skyAccessSpan:0,
                        s.canopyBase,s.canopySpacing);
            vec(shader,"canopySun",sun);
            vec(shader,"canopyLight",s.sunlight);
            vec(shader,"canopySky",s.zenith);
            vec(shader,"canopyHorizon",s.horizon);
            environment.bind(reading);
            glUniform1i(shader.location("environmentMap"),10);
            glUniform1i(shader.location("previousMap"),11);
            glUniform1f(shader.location("probeDiffuse"),s.probe.diffuse);
            vec(shader,"probeCenter",environment.position());
            vec(shader,"previousCenter",environment.previous());
            vec(shader,"probeBox",s.probe.boxHalfSize);
            glUniform3f(shader.location("probeParams"),reading && s.probe.resolution?s.probe.strength:0,
                float(environment.lastMip()),environment.transition());
        };
        nextPoses.clear();
        float mirrorLevel=0;
        Matrix4 crop=Matrix4::identity();
        auto drawView=[&](const Matrix4& passVP,Vec3 eye,bool reflected,bool capture) {
            glClear(GL_DEPTH_BUFFER_BIT);
            bind(2,capture || reflected || !s.water ? white : reflection.texture);
            auto setView=[&](Shader& pass) {
                pass.use();
                vec(pass,"eye",eye);
                glUniform1f(pass.location("mirrorLevel"),mirrorLevel);
                glUniform1f(pass.location("fogStart"),!capture && !reflected && air.density>0 ? air.range : 5.f);
                pass.setMat4("vp",passVP);
            };
            if(terrain) setView(landscape);
            if(hasFaces) setView(face);
            if(hasFilaments) {
                setView(filaments);
                glUniform1i(filaments.location("orientFibers"),portrait && !capture && !reflected);
            }
            lit.use();
            vec(lit,"eye",eye);
            glUniform1i(lit.location("orientFibers"),portrait && !capture && !reflected);
            glUniform1f(lit.location("fogStart"),!capture && !reflected && air.density>0 ? air.range : 5.f);
            lit.setMat4("vp",passVP);
            glUniform1i(lit.location("mode"),0);
            bind(3,white);
            bind(4,white);
            bind(6,white);
            bind(7,white);
            bind(0,white);
            auto culling=reflected?crop*passVP:passVP;
            auto sheet=[](const Instance3D& obj) {
                return obj.material.finish==Finish3D::ShallowWater && obj.material.puddles;
            };
            // Use the colour pass vertex shader with invariant gl_Position.
            // Alpha-tested leaves and wind deformation must not seal gaps.
            if(!capture && !reflected && s.depthPrepass) {
                glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);
                prepass.use();
                prepass.setMat4("vp",passVP);
                glUniform1i(prepass.location("mode"),0);
                glUniform1f(prepass.location("foliage"),0);
                glUniform1f(prepass.location("cutoff"),0);
                glUniform1i(prepass.location("orientFibers"),portrait);
                vec(prepass,"eye",eye);
                bool ribbon=false;
                glUniform1i(prepass.location("fiberRibbon"),false);
                for(auto& obj:s.objects) {
                    if(sheet(obj) || obj.material.foliage>0 || outside(culling,obj)) continue;
                    bool cut=obj.material.alphaCutoff>0;
                    if(cut) {
                        if(obj.material.hair<=0 || !obj.material.albedo) continue;
                        obj.material.albedo->bind();
                        glUniform1f(prepass.location("cutoff"),obj.material.alphaCutoff);
                        glUniform1i(prepass.location("tapered"),!obj.material.fiberRibbon);
                    }
                    if(ribbon!=obj.material.fiberRibbon) {
                        ribbon=obj.material.fiberRibbon;
                        glUniform1i(prepass.location("fiberRibbon"),ribbon);
                    }
                    prepass.setMat4("model",obj.model);
                    obj.mesh.drawVisible(culling,obj.model,{});
                    if(cut) {
                        glUniform1f(prepass.location("cutoff"),0);
                        bind(0,white);
                    }
                }
                glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
                lit.use();
            }
            greenery.clear();
            Shader* current=&lit;
            for (auto& obj : s.objects) {
                if(sheet(obj) || (capture && !obj.visibleInProbe) || outside(culling,obj)) continue;
                // Wind moves static vegetation in the vertex shader. Keep
                // skinned plants and explicitly tracked models in the full pass.
                if(isPlant(obj)) {
                    greenery.push_back(&obj);
                    continue;
                }
                Shader& surface=obj.material.faceDetail?face:isFilament(obj)?filaments:
                                isLandscape(obj)?landscape:lit;
                if(current!=&surface) { current=&surface; current->use(); }
                int tracking=reuse && !capture && !reflected ? 0 : -1;
                if(accumulate && !capture && !reflected && obj.motionId) {
                    unsigned gen=obj.mesh.vertexGeneration();
                    auto [it,unique]=nextPoses.emplace(obj.motionId,Pose{&obj.mesh,gen,obj.model});
                    if(!unique) throw std::invalid_argument("Duplicate visible motionId");
                    tracking=-1;
                    auto old=priorPoses.find(obj.motionId);
                    if(reuse && old!=priorPoses.end() && old->second.mesh==&obj.mesh) {
                        unsigned updates=gen-old->second.generation;
                        if(updates<=1) {
                            tracking=updates?2:1;
                            surface.setMat4("oldModel",old->second.model);
                        }
                    }
                }
                glUniform1i(surface.location("tracking"),tracking);
                glUniform1i(surface.location("lightCount"),obj.receiveFill?totalLights:worldLights);
                auto& m=obj.material;
                glActiveTexture(GL_TEXTURE3);
                if (m.normalMap) m.normalMap->bind(); else bind(3,white);
                glActiveTexture(GL_TEXTURE4);
                if(m.orm) m.orm->bind();
                else if(m.glossMap) m.glossMap->bind();
                else bind(4,white);
                bool layered=m.cover && m.coverNormal && m.albedo && m.normalMap;
                glUniform1i(surface.location("layered"),layered);
                glUniform1i(surface.location("corolla"),m.corolla);
                glUniform1f(surface.location("translucency"),m.translucency);
                if(layered) {
                    glActiveTexture(GL_TEXTURE6); m.cover->bind();
                    glActiveTexture(GL_TEXTURE7); m.coverNormal->bind();
                }
                glUniform1i(surface.location("matteFiber"),m.matteFiber);
                glUniform1i(surface.location("fiberRibbon"),m.fiberRibbon);
                if(m.hair>0 && !m.fiberRibbon) vec(surface,"hairDye",m.hairDye);
                if(m.faceDetail) vec(surface,"expression",m.expression);
                if(m.cornea>0) surface.setMat4("headFrame",m.headFrame);
                glUniform1i(surface.location("puddles"),m.puddles);
                glUniform1f(surface.location("tileMetres"),m.tileMetres);
                glUniform1i(surface.location("finishType"),int(m.finish));
                glUniform1f(surface.location("foliage"),m.foliage);
                glUniform3f(surface.location("detailParams"),m.alphaCutoff,m.cornea,m.hair);
                glUniform4f(surface.location("bruise"),m.bruiseCenter.x,m.bruiseCenter.y,m.bruiseCenter.z,m.bruiseRadius);
                glUniform3f(surface.location("finish"),m.cloth,m.weathering,m.saturation);
                glUniform3f(surface.location("surface"),m.skin,m.normalMap?m.normalScale:0,m.orm?-1:m.glossMap?1:0);
                glActiveTexture(GL_TEXTURE0);
                if (obj.material.albedo) obj.material.albedo->bind();
                else bind(0,white);
                glUniform1f(surface.location("diffusionScale"),m.diffusionScale);
                glUniform1f(surface.location("grain"),obj.material.grain);
                surface.setMat4("model",obj.model);
                vec(surface,"base",obj.material.color);
                vec(surface,"emission",obj.material.emission);
                glUniform2f(surface.location("mr"),obj.material.metallic,obj.material.roughness);
                obj.mesh.drawVisible(culling,obj.model,windBounds(m.foliage),reflected?&mirrorLevel:nullptr);
            }
            if(!greenery.empty()) {
                // Opaque surfaces already have depth. Group alpha-tested
                // instances and reuse the shadow, weather and motion inputs.
                leaves.use();
                leaves.setMat4("vp",passVP);
                vec(leaves,"eye",eye);
                glUniform1f(leaves.location("mirrorLevel"),mirrorLevel);
                glUniform1i(leaves.location("tracking"),reuse && !capture && !reflected?0:-1);
                glUniform1f(leaves.location("fogStart"),!capture && !reflected && air.density>0?air.range:5.f);
                glActiveTexture(GL_TEXTURE0);
                for(auto* obj:greenery) {
                    auto& m=obj->material;
                    if(m.albedo) m.albedo->bind(); else glBindTexture(GL_TEXTURE_2D,white);
                    leaves.setMat4("model",obj->model);
                    glUniform1f(leaves.location("foliage"),m.foliage);
                    glUniform1i(leaves.location("corolla"),m.corolla);
                    glUniform1f(leaves.location("translucency"),m.translucency);
                    glUniform3f(leaves.location("detailParams"),m.alphaCutoff,0,0);
                    vec(leaves,"base",m.color);
                    obj->mesh.drawVisible(culling,obj->model,windBounds(m.foliage),reflected?&mirrorLevel:nullptr);
                }
            }
            lit.use();
            if (!capture && !reflected && s.water) {
                glUniform1i(lit.location("mode"),2);
                float span = s.camera.farClip*2;
                lit.setMat4("model",Matrix4::translation(eye.x,-.05f,eye.z)*Matrix4::scale(span,.1f,span));
                box.draw();
            }
            glUniform1i(lit.location("mode"),1);
            lit.setMat4("model",Matrix4::translation(eye.x,eye.y,eye.z));
            box.draw();
            // The bed, submerged props and their motion stay in the HDR
            // and velocity buffers. Only replace film where water wins depth.
            if(!capture && !reflected && s.wetness>0) {
                glUniform1i(lit.location("mode"),3);
                glUniform1i(lit.location("tracking"),-1);
                glUniform1f(lit.location("foliage"),0);
                glColorMaski(0,GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);
                glColorMaski(2,GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);
                for(auto& obj:s.objects) if(sheet(obj) && !outside(culling,obj)) {
                    lit.setMat4("model",obj.model);
                    obj.mesh.draw();
                }
                glColorMaski(0,GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
                glColorMaski(2,GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
            }
        };
        glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
        auto setProbes=[&](bool reading) {
            if(terrain) { landscape.use(); setupProbe(landscape,reading); }
            if(hasFaces) { face.use(); setupProbe(face,reading); }
            if(hasFilaments) { filaments.use(); setupProbe(filaments,reading); }
            lit.use();
            setupProbe(lit,reading);
        };
        setProbes(false);
        environment.update(s,s.probe.captureClock>=0?s.probe.captureClock:time,screen,[&](const Camera3D& camera){
            drawView(camera.viewProjection(1),camera.eye,false,true);
        });
        lit.use();
        setProbes(true);
        // Clip each reflected camera independently. The same guard band
        // is used for culling, rasterization and sampling in transport.
        constexpr float mirrorScale=.84f;
        auto renderMirror=[&](Target& target,WaterMirror& patch,bool ocean) {
            float level=patch.center.y;
            bool bounded=patch.extent.x>0 && patch.extent.z>0;
            if(!ocean && (s.wetness<=0 || patch.weight<=0 || s.camera.eye.y<=level)) {
                patch.weight=0;
                return detail::MirrorBounds{};
            }
            detail::MirrorBounds rect{0,0,1,1};
            crop=Matrix4::identity();
            Matrix4 projection=vp;
            if(bounded) {
                // Capture beyond the viewport so a surface near the edge
                // still has valid samples after ripple distortion.
                if(!detail::mirrorBounds(vp,patch.center,patch.extent).visible()) {
                    patch.weight=0;
                    return detail::MirrorBounds{};
                }
                projection=Matrix4::scale(mirrorScale,mirrorScale,1)*vp;
                rect=detail::mirrorBounds(projection,patch.center,patch.extent);
                if(!rect.visible()) { patch.weight=0; return rect; }
                crop=Matrix4::scale(1/(rect.right-rect.left),1/(rect.top-rect.bottom),1)*
                     Matrix4::translation(1-rect.right-rect.left,1-rect.top-rect.bottom,0);
            }
            mirrorLevel=level;
            glUniform1f(lit.location("mirrorLevel"),level);
            auto mirror=Matrix4::translation(0,2*level,0)*Matrix4::scale(1,-1,1);
            target.begin(std::max(1,int(w*scale)/2),std::max(1,int(h*scale)/2),Target::Scene);
            if(bounded) {
                glEnable(GL_SCISSOR_TEST);
                int x=int(rect.left*target.width),y=int(rect.bottom*target.height);
                glScissor(x,y,int(std::ceil(rect.right*target.width))-x,int(std::ceil(rect.top*target.height))-y);
            }
            Vec3 eye=s.camera.eye;
            eye.y=2*level-eye.y;
            glEnable(GL_CLIP_DISTANCE0);
            drawView(projection*mirror,eye,true,false);
            glDisable(GL_CLIP_DISTANCE0);
            if(bounded) glDisable(GL_SCISSOR_TEST);
            return rect;
        };
        WaterMirror primary{s.planarCenter,s.water?Vec3{}:s.planarExtent,s.planarPuddles?s.planarWeight:0.f};
        primary.center.y=s.water?0.f:s.puddleLevel;
        WaterMirror extra=s.secondaryMirror;
        auto firstRect=renderMirror(reflection,primary,s.water);
        auto secondRect=renderMirror(secondary,extra,false);
        if(portrait) {
            float factor=std::clamp(2304.f/w,1.f,1.5f);
            multisampled=samples.begin(int(w*factor),int(h*factor));
        }
        if(!multisampled) hdr.begin(std::max(1,int(w*scale)),std::max(1,int(h*scale)),
                                    needsFilm?Target::WetScene:Target::Scene,accumulate);
        drawView(vp,s.camera.eye,false,false);

        glBindSampler(9,0);
        glBindSampler(13,0);
        if(s.rainfall>0 || !s.splashes.empty()) {
            drops.use();
            drops.setMat4("vp",vp);
            drops.setMat4("lightVP",lightVP);
            glUniform1i(drops.location("shadowMap"),1);
            glUniform1i(drops.location("skyAccess"),5);
            glUniform1f(drops.location("accessScale"),s.skyAccess && s.skyAccessSpan>0?1.f/s.skyAccessSpan:0);
            vec(drops,"sunlight",s.sunlight);
            vec(drops,"zenith",s.zenith);
            vec(drops,"eye",s.camera.eye);
            glUniform1f(drops.location("time"),time);
            glBindVertexArray(screen);
            glDepthMask(GL_FALSE);
            glColorMaski(2,GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);
            glColorMaski(1,GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE,GL_ONE);
            glUniform1f(drops.location("splash"),0);
            if(s.rainfall>0) glDrawArraysInstanced(GL_TRIANGLE_STRIP,0,4,int(22000*s.rainfall));
            for(auto& hit:s.splashes) {
                float age=time-hit.start;
                if(age<0 || age>.55f || hit.strength<=0) continue;
                float strength=std::min(hit.strength,1.f);
                glUniform1f(drops.location("splash"),strength);
                glUniform1f(drops.location("age"),age);
                vec(drops,"origin",hit.origin);
                vec(drops,"travel",hit.velocity);
                glDrawArraysInstanced(GL_TRIANGLE_STRIP,0,4,int(180*strength));
            }
            glDisable(GL_BLEND);
            glColorMaski(2,GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
            glColorMaski(1,GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
            glDepthMask(GL_TRUE);
        }
        glDisable(GL_DEPTH_TEST);
        glBindVertexArray(screen);
        if(multisampled) samples.resolve(hdr,resolveShader,s.focusDistance);
        // Resolve indirect light and reflection hits before temporal
        // accumulation. Alpha stays linear view depth for disocclusion.
        auto setupTransport=[&](Shader& shader) {
            setupProbe(shader,true);
            bind(6,shadow.texture);
            glUniform1i(shader.location("shadowMap"),6);
            glUniform1f(shader.location("shafts"),s.shafts);
            shader.setMat4("lightVP",lightVP);
            vec(shader,"sun",sun);
            vec(shader,"sunlight",s.sunlight);
            glUniform1f(shader.location("shaftPhase"),float((phase*5)%8)/8.f);
            glUniform1f(shader.location("mirrorScale"),mirrorScale);
            auto setMirror=[&](const WaterMirror& patch,detail::MirrorBounds r,Target& target,
                               int slot,const char* sampler,const char* bounds,const char* plane,const char* region) {
                bind(slot,patch.weight>0?target.texture:white);
                glUniform1i(shader.location(sampler),slot);
                glUniform4f(shader.location(bounds),r.left,r.bottom,r.right,r.top);
                bool bounded=patch.extent.x>0 && patch.extent.z>0;
                glUniform3f(shader.location(plane),patch.center.y,std::clamp(patch.weight,0.f,1.f),bounded?1.f:0.f);
                glUniform4f(shader.location(region),patch.center.x,patch.center.z,patch.extent.x,patch.extent.z);
            };
            setMirror(primary,firstRect,reflection,12,"planarMap","mirrorRect","plane","region");
            setMirror(extra,secondRect,secondary,13,"secondMap","secondRect","secondPlane","secondRegion");
            bind(7,hdr.film?hdr.film:white);
            glUniform1i(shader.location("film"),7);
            glUniform1i(shader.location("wet"),hdr.film!=0);
            glUniform1i(shader.location("indirectLight"),s.indirectLight);
            glUniform1i(shader.location("occlusion"),s.contactShadows);
            shader.setMat4("vp",vp);
            vec(shader,"eye",s.camera.eye);
            glUniform3f(shader.location("lens"),s.focusDistance,s.aperture,s.filmGrain);
        };
        auto bindRays=[&](Shader& shader) {
            glActiveTexture(GL_TEXTURE15);
            glUniform1i(shader.location("rayGrid"),15);
            if(withRays) {
                s.rays->bind();
                vec(shader,"gridOrigin",s.rays->minimum());
                glUniform2f(shader.location("gridParams"),1/s.rays->cellSize(),std::min(s.rayStrength,1.f));
            } else {
                glBindTexture(GL_TEXTURE_3D,emptyGrid);
                glUniform2f(shader.location("gridParams"),0,0);
            }
        };
        if(withVolume) {
            // Integrate light at reduced resolution. Two HDR outputs hold
            // radiance + depth, and the surface multiplier + transmission.
            int d=air.downsample;
            atmosphere.begin((w+d-1)/d,(h+d-1)/d,Target::Pair);
            volume.use();
            bindRays(volume);
            bind(6,shadow.texture);
            glUniform1i(volume.location("shadowMap"),6);
            bind(0,hdr.texture);
            volume.setMat4("vp",vp);
            volume.setMat4("lightVP",lightVP);
            vec(volume,"eye",s.camera.eye);
            vec(volume,"sun",sun);
            vec(volume,"sunlight",s.sunlight);
            vec(volume,"skyLight",s.horizon);
            glUniform4f(volume.location("medium"),air.density,air.baseHeight,air.heightFalloff,air.anisotropy);
            glUniform3f(volume.location("march"),air.range,air.sunStrength,float((phase*5)%8)/8.f);
            glUniform1i(volume.location("steps"),air.steps);
            glUniform2f(volume.location("banks"),air.variation,time*.013f);
            bind(7,hdr.film?hdr.film:white);
            glUniform1i(volume.location("film"),7);
            int lights=0;
            for(auto& light:s.lights) if(!light.fillOnly) {
                auto suffix="["+std::to_string(lights++)+"]";
                vec(volume,("position"+suffix).c_str(),light.position);
                vec(volume,("energy"+suffix).c_str(),light.intensity);
            }
            glUniform1i(volume.location("count"),lights);
            glDrawArrays(GL_TRIANGLES,0,3);
        }
        // Keep the original transmittance and visibility buffer. Only
        // sunlight integrated from stochastic shadow samples needs filtering.
        if(air.density>0) {
            filteredAir.begin(atmosphere.width,atmosphere.height,Target::Color);
            airFilter.use();
            bind(0,atmosphere.texture);
            glUniform1i(airFilter.location("source"),0);
            glUniform1f(airFilter.location("rangeMetres"),air.range);
            glDrawArrays(GL_TRIANGLES,0,3);
        }
        bool tracing=s.indirectLight && s.paths && !s.paths->triangles.empty();
        if(tracing) {
            pathLight.begin((hdr.width+3)/4,(hdr.height+3)/4,Target::Color);
            pathShader.use();
            pathTree.upload(*s.paths);
            bind(0,hdr.texture);
            glUniform1i(pathShader.location("tree"),1);
            pathShader.setMat4("vp",vp);
            vec(pathShader,"eye",s.camera.eye);
            vec(pathShader,"sun",sun);
            vec(pathShader,"sunlight",s.sunlight);
            vec(pathShader,"horizon",s.horizon);
            vec(pathShader,"zenith",s.zenith);
            glUniform1ui(pathShader.location("sampleIndex"),accumulate?sampleIndex++:0u);
            int count=std::min(8,int(s.lights.size()));
            glUniform1i(pathShader.location("lampCount"),count);
            for(int i=0;i<count;i++) {
                auto index="["+std::to_string(i)+"]";
                vec(pathShader,("lampPos"+index).c_str(),s.lights[i].position);
                vec(pathShader,("lampPower"+index).c_str(),s.lights[i].intensity);
            }
            glDrawArrays(GL_TRIANGLES,0,3);
        }
        bool prepared=tracing || withVolume || (hdr.film && (s.aperture>0 || accumulate)) || (accumulate && s.shafts>0);
        if(prepared) {
            processed.begin(hdr.width,hdr.height,Target::Color);
            transport.use();
            setupTransport(transport);
            bind(14,tracing?pathLight.texture:white);
            glUniform1i(transport.location("pathLight"),14);
            glUniform1i(transport.location("tracing"),tracing);
            if(tracing) glUniform1i(transport.location("indirectLight"),0);
            bindRays(transport);
            bind(8,air.density>0?filteredAir.texture:withVolume?atmosphere.texture:white);
            bind(9,withVolume?atmosphere.film:white);
            glUniform1i(transport.location("airLight"),8);
            glUniform1i(transport.location("airFilter"),9);
            glUniform1i(transport.location("integrated"),withVolume);
            glUniform1f(transport.location("airDensity"),air.density);
            glUniform1f(transport.location("airRange"),air.range);
            if(air.density>0) glUniform1f(transport.location("shafts"),0);
            bind(0,hdr.texture);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            glDrawArrays(GL_TRIANGLES,0,3);
        }
        GLuint sceneColor=prepared?processed.texture:hdr.texture;
        if(accumulate) {
            auto& output=history[1-last];
            output.begin(w,h,Target::Color);
            temporal.use();
            bind(2,hdr.motion);
            glUniform1i(temporal.location("motionMap"),2);
            glUniform1i(temporal.location("reuse"),reuse);
            glUniform1i(temporal.location("past"),1);
            bind(1,reuse?history[last].texture:sceneColor);
            bind(0,sceneColor);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            glDrawArrays(GL_TRIANGLES,0,3);
            sceneColor=output.texture;
            last=1-last;
            owner=&s;
            revision=s.historyRevision;
            previousCamera=s.camera;
            previousVP=vp;
            lastTime=time;
            priorPoses.swap(nextPoses);
            wasBrushing=s.brush;
            for(int i=0;i<2;i++) { feet[i]=s.contacts[i]; steps[i]=s.footfalls[i]; }
        }
        // Filter distant light separately. Average colour and coverage
        // together so a thin foreground lock never tints the whole blur disc.
        if(s.aperture>0) {
            backdrop.begin((hdr.width+3)/4,(hdr.height+3)/4,Target::Pair);
            isolate.use();
            glUniform1f(isolate.location("focus"),s.focusDistance);
            glUniform1i(isolate.location("film"),1);
            glUniform1i(isolate.location("useFilm"),hdr.film!=0);
            bind(1,hdr.film?hdr.film:white);
            bind(0,sceneColor);
            glDrawArrays(GL_TRIANGLES,0,3);
            bind(0,backdrop.film);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            blurred.begin(backdrop.width,backdrop.height,Target::Color);
            disc.use();
            glUniform1f(disc.location("aperture"),s.aperture);
            bind(0,backdrop.texture);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
            glGenerateMipmap(GL_TEXTURE_2D);
            glDrawArrays(GL_TRIANGLES,0,3);
        }
        down.use();
        bind(0,sceneColor);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,s.aperture>0?GL_LINEAR_MIPMAP_LINEAR:GL_LINEAR);
        if(s.aperture>0) {
            glGenerateMipmap(GL_TEXTURE_2D);
        }
        GLuint source = sceneColor;
        for (int i=0;i<5;i++) {
            glow[i].begin(std::max(1,w>>(i+1)),std::max(1,h>>(i+1)),Target::Color);
            bind(0,source);
            glUniform1i(down.location("extractLight"),i==0);
            glDrawArrays(GL_TRIANGLES,0,3);
            source=glow[i].texture;
        }
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        glViewport(0,0,width,height);
        post.use();
        glUniform1f(post.location("sharpen"),accumulate?std::min(.2f,(1-s.renderScale)*.65f):0.f);
        setupTransport(post);
        bind(8,s.aperture>0?blurred.texture:white);
        bind(9,s.aperture>0?backdrop.film:white);
        glUniform1i(post.location("foreground"),9);
        glUniform1i(post.location("backdrop"),8);
        glUniform1i(post.location("prepared"),prepared);
        bind(0,sceneColor);
        for (int i=0;i<5;i++) bind(i+1,glow[i].texture);
        const GLint slots[]{1,2,3,4,5};
        glUniform1iv(post.location("glow[0]"),5,slots);
        glUniform2f(post.location("weather"),time,s.rain);
        glUniform1f(post.location("exposure"),s.exposure);
        glUniform1f(post.location("bloom"),s.bloom);
        glDrawArrays(GL_TRIANGLES,0,3);
        glActiveTexture(GL_TEXTURE0);
        glBindVertexArray(0);
        glDepthFunc(GL_LESS);
    }
};
Renderer3D::Renderer3D() : impl(std::make_unique<Impl>()) {}
Renderer3D::~Renderer3D() = default;
void Renderer3D::render(const Scene3D& scene,int width,int height,float seconds) {
    if (width>0 && height>0) impl->draw(scene,width,height,seconds);
}
}
