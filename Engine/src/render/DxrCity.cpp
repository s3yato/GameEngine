#define NOMINMAX
#include "DxrCity.hpp"
#include <glad/glad.h>
#include <atlas/graphics/Texture.hpp>
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <fstream>
#include <unordered_map>
#include <algorithm>
#include <iostream>
#include <chrono>

namespace atlas {
using Microsoft::WRL::ComPtr;
using Buf=ComPtr<ID3D12Resource>;
static void check(HRESULT h,int line){
    if(FAILED(h)) throw std::runtime_error("DXR line "+std::to_string(line)+" HRESULT "+std::to_string(h));
}
#define DX(x) check((x),__LINE__)
bool Renderer3D::supportsDxr() {
    static const bool available=[] {
        ComPtr<ID3D12Device5> device;
        if(FAILED(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_12_0,IID_PPV_ARGS(&device)))) return false;
        D3D12_FEATURE_DATA_D3D12_OPTIONS5 caps{};
        return SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5,&caps,sizeof(caps)))
            && caps.RaytracingTier>=D3D12_RAYTRACING_TIER_1_1;
    }();
    return available;
}
class DxrCity {
    ComPtr<ID3D12Device5> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator,spareAllocator;
    Buf spareRead,spareArena;
    std::vector<Buf> spareTemp;
    char* spareMap=nullptr;
    unsigned submitted=0;
    void waitFrame(unsigned serial){
        if(!serial || fence->GetCompletedValue()>=serial)return;
        DX(fence->SetEventOnCompletion(serial,event));
        WaitForSingleObject(event,INFINITE);
    }
    ComPtr<ID3D12GraphicsCommandList4> cmd;
    ComPtr<ID3D12DescriptorHeap> heap;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> trace,traceGI,filter,resolve,probeShader;
    Buf probes,stats;
    struct PendingBuild {D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc;D3D12_RAYTRACING_GEOMETRY_DESC geo;};
    std::vector<PendingBuild> pending;
    UINT64 scratchUsed=0;
    void flushBuilds(){
        for(auto& b:pending){
            b.desc.Inputs.pGeometryDescs=&b.geo;
            cmd->BuildRaytracingAccelerationStructure(&b.desc,0,nullptr);
        }
        if(!pending.empty())barrier();
        pending.clear();scratchUsed=0;
    }
    ComPtr<ID3D12QueryHeap> times;
    UINT64 frequency=0;
    void stamp(unsigned i){cmd->EndQuery(times.Get(),D3D12_QUERY_TYPE_TIMESTAMP,(frame%2)*8+i);}
    unsigned sceneRevision=0;
    ComPtr<ID3D12Fence> fence;
    HANDLE event=nullptr;
    unsigned frame=0,increment=0,slot=1;
    std::vector<unsigned> freeSlots;
    std::vector<Buf> temporary;
    Buf arena;
    char* mapped=nullptr;
    size_t cursor=0;
    static constexpr size_t capacity=64*1024*1024;
    size_t allocate(size_t bytes){
        size_t offset=cursor;
        cursor+=(bytes+255)&~size_t(255);
        return offset;
    }
    struct Geometry {bool refit=false;Buf data,blas,oldVertices; unsigned descriptor=0,generation=0,last=0,oldSlot=0,updated=0; D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO sizes{};};
    struct Map {Buf data;unsigned descriptor=0,last=0,w=0,h=0;};
    std::unordered_map<unsigned,Geometry> models;
    std::unordered_map<const Texture*,Map> textures;
    struct V {Vec3 v;float w;};
    struct Pose { Matrix4 transform; unsigned mesh; };
    std::unordered_map<unsigned,Pose> lastPosition;
    struct Mat {unsigned mesh,indexOffset,map,width,height,finish,normal,flags; V base,glow,params;
        unsigned oldSlot,key,player,reproject;
        float oldTransform[3][4],head[3][4]; V bruise;};
    struct Params {
        V eye,right,up,forward,sun,power,sky,horizon,oldEye,oldRight,oldUp,oldForward;
        unsigned width,height,tick,reset;
        unsigned lights,lines,pass,skyMap;
        V positions[8],powers[8],starts[12],ends[12],radiance[12];
    } previous{};
    Buf tlas,scratch,readback,output,history[2],raw,guide,motion;
    GLuint fbo=0,display=0;
    Buf buffer(UINT64 size,D3D12_HEAP_TYPE kind=D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATES state=D3D12_RESOURCE_STATE_COMMON,bool uav=false){
        D3D12_HEAP_PROPERTIES hp{};hp.Type=kind;
        D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width=std::max<UINT64>(256,size);d.Height=d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;
        d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if(uav)d.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        Buf b;DX(device->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,state,nullptr,IID_PPV_ARGS(&b)));
        return b;
    }
    void* map(Buf& b){
        void* p;D3D12_RANGE empty={};DX(b->Map(0,&empty,&p));return p;
    }
    UINT64 stage(const void* ptr,size_t bytes){
        if(cursor+bytes<=capacity){
            size_t offset=allocate(bytes);
            memcpy(mapped+offset,ptr,bytes);
            return arena->GetGPUVirtualAddress()+offset;
        }
        auto b=buffer(bytes,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
        memcpy(map(b),ptr,bytes);b->Unmap(0,nullptr);
        temporary.push_back(b);return b->GetGPUVirtualAddress();
    }
    void transition(Buf& b,D3D12_RESOURCE_STATES from,D3D12_RESOURCE_STATES to){
        D3D12_RESOURCE_BARRIER r{};r.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        r.Transition={b.Get(),0,from,to};cmd->ResourceBarrier(1,&r);
    }
    void barrier(){
        D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;cmd->ResourceBarrier(1,&b);
    }
    unsigned descriptor(Buf& b){
        unsigned index;
        if(!freeSlots.empty()){index=freeSlots.back();freeSlots.pop_back();}
        else index=slot++;
        if(index>=16384) throw std::runtime_error("DXR descriptor budget exceeded");
        auto handle=heap->GetCPUDescriptorHandleForHeapStart();handle.ptr+=index*increment;
        D3D12_SHADER_RESOURCE_VIEW_DESC d{};d.Format=DXGI_FORMAT_R32_TYPELESS;
        d.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        d.ViewDimension=D3D12_SRV_DIMENSION_BUFFER;d.Buffer.NumElements=UINT(b->GetDesc().Width/4);
        d.Buffer.Flags=D3D12_BUFFER_SRV_FLAG_RAW;
        device->CreateShaderResourceView(b.Get(),&d,handle);
        return index;
    }
    void build(Buf& dst,D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS in,bool update,D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO* cache=nullptr){
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};
        if(update && cache) info=*cache;
        else {
            device->GetRaytracingAccelerationStructurePrebuildInfo(&in,&info);
            if(cache)*cache=info;
        }
        if(!dst || dst->GetDesc().Width<info.ResultDataMaxSizeInBytes){
            if(dst)temporary.push_back(dst);
            dst=buffer(info.ResultDataMaxSizeInBytes,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE,true);
            update=false;
        }
        UINT64 bytes=std::max(info.ScratchDataSizeInBytes,info.UpdateScratchDataSizeInBytes);
        bytes=(bytes+255)&~UINT64(255);
        if(scratch && scratchUsed+bytes>scratch->GetDesc().Width)flushBuilds();
        if(!scratch || scratch->GetDesc().Width<bytes){
            if(scratch) temporary.push_back(scratch);
            scratch=buffer(std::max<UINT64>(64*1024*1024,bytes*2),D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,true);
        }
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC d{};
        d.Inputs=in;d.DestAccelerationStructureData=dst->GetGPUVirtualAddress();
        if(update){
            d.Inputs.Flags|=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE;
            d.SourceAccelerationStructureData=d.DestAccelerationStructureData;
        }
        d.ScratchAccelerationStructureData=scratch->GetGPUVirtualAddress()+scratchUsed;
        if(cache){
            pending.push_back({d,*in.pGeometryDescs});
            scratchUsed+=bytes;
        }else{
            cmd->BuildRaytracingAccelerationStructure(&d,0,nullptr);barrier();
        }
    }
    Geometry& geometry(const Mesh3D& m){
        auto& g=models[m.identity];g.last=frame;
        if(g.data && g.generation==m.generation)return g;
        bool first=!g.data;
        size_t vb=m.vertexCount*sizeof(Vertex3D),bytes=vb+m.count*4;
        size_t amount=first?bytes:vb;
        bool pooled=cursor+amount<=capacity;
        size_t offset=pooled?allocate(amount):0;
        auto staging=pooled?arena:buffer(amount,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
        char* ptr=pooled?mapped+offset:(char*)map(staging);
        if(m.animated.empty()){
            glBindBuffer(GL_COPY_READ_BUFFER,m.buffers[0]);
            glGetBufferSubData(GL_COPY_READ_BUFFER,0,vb,ptr);
        }else memcpy(ptr,m.animated.data(),vb);
        if(first){
            glBindBuffer(GL_COPY_READ_BUFFER,m.buffers[1]);
            glGetBufferSubData(GL_COPY_READ_BUFFER,0,m.count*4,ptr+vb);
            g.data=buffer(bytes,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST);
            g.descriptor=descriptor(g.data);
        }else{
            // Alternate buffers so the last pose remains readable without copying vertices.
            if(!g.oldVertices){
                g.oldVertices=buffer(bytes,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST);
                g.oldSlot=descriptor(g.oldVertices);
                transition(g.data,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_SOURCE);
                cmd->CopyBufferRegion(g.oldVertices.Get(),vb,g.data.Get(),vb,bytes-vb);
                transition(g.data,D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            }else transition(g.oldVertices,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_DEST);
            g.oldVertices.Swap(g.data);std::swap(g.oldSlot,g.descriptor);
            g.updated=frame;
        }
        if(!pooled){staging->Unmap(0,nullptr);temporary.push_back(staging);}
        cmd->CopyBufferRegion(g.data.Get(),0,staging.Get(),offset,amount);
        transition(g.data,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        g.generation=m.generation;
        D3D12_RAYTRACING_GEOMETRY_DESC geo{};geo.Type=D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
        geo.Flags=D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
        auto& t=geo.Triangles;t.VertexBuffer={g.data->GetGPUVirtualAddress(),sizeof(Vertex3D)};
        t.VertexCount=UINT(m.vertexCount);t.VertexFormat=DXGI_FORMAT_R32G32B32_FLOAT;
        t.IndexBuffer=t.VertexBuffer.StartAddress+vb;t.IndexFormat=DXGI_FORMAT_R32_UINT;t.IndexCount=m.count;
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS in{};
        in.Type=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
        in.Flags=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
        if(!m.animated.empty())in.Flags|=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE;
        in.NumDescs=1;in.pGeometryDescs=&geo;
        build(g.blas,in,!first && g.refit && !m.animated.empty(),&g.sizes);g.refit=!m.animated.empty();
        return g;
    }

    unsigned texture(const Texture* t,bool hdr=false){
        if(!t)return 0;
        auto& m=textures[t];m.last=frame;
        if(m.data)return m.descriptor;
        t->bind();
        m.w=t->width();m.h=t->height();
        size_t bytes=8+size_t(m.w)*m.h*(hdr?8:4);
        auto staging=buffer(bytes,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
        auto p=(unsigned*)map(staging);p[0]=m.w;p[1]=m.h;
        glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,hdr?GL_HALF_FLOAT:GL_UNSIGNED_BYTE,p+2);
        staging->Unmap(0,nullptr);temporary.push_back(staging);
        m.data=buffer(bytes,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST);
        cmd->CopyBufferRegion(m.data.Get(),0,staging.Get(),0,bytes);
        transition(m.data,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        return m.descriptor=descriptor(m.data);
    }
    void pipeline(ComPtr<ID3D12PipelineState>& p,const char* name){
        std::ifstream file(name,std::ios::binary);
        if(!file)throw std::runtime_error(name);
        std::vector<char> code((std::istreambuf_iterator<char>(file)),{});
        D3D12_COMPUTE_PIPELINE_STATE_DESC d{};d.pRootSignature=root.Get();d.CS={code.data(),code.size()};
        DX(device->CreateComputePipelineState(&d,IID_PPV_ARGS(&p)));
    }
public:
    DxrCity(){
        DX(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_12_0,IID_PPV_ARGS(&device)));
        D3D12_FEATURE_DATA_D3D12_OPTIONS5 caps{};
        DX(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5,&caps,sizeof(caps)));
        if(caps.RaytracingTier<D3D12_RAYTRACING_TIER_1_1)throw std::runtime_error("DXR 1.1 required");
        D3D12_COMMAND_QUEUE_DESC q{};DX(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
        DX(device->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&allocator)));
        DX(device->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&spareAllocator)));
        DX(device->CreateCommandList(0,q.Type,allocator.Get(),nullptr,IID_PPV_ARGS(&cmd)));
        DX(cmd->Close());DX(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
        D3D12_DESCRIPTOR_HEAP_DESC hd{};hd.NumDescriptors=16384;hd.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        DX(device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&heap)));
        increment=device->GetDescriptorHandleIncrementSize(hd.Type);
        D3D12_ROOT_PARAMETER r[11]{};
        for(int i=0;i<10;i++){
            r[i].ParameterType=i<3?D3D12_ROOT_PARAMETER_TYPE_SRV:D3D12_ROOT_PARAMETER_TYPE_UAV;
            r[i].Descriptor.ShaderRegister=i<3?i:i-3;
        }
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,16384,0,1,0};
        r[10].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;r[10].DescriptorTable={1,&range};
        D3D12_ROOT_SIGNATURE_DESC desc{11,r};ComPtr<ID3DBlob> blob,error;
        DX(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&blob,&error));
        DX(device->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&root)));
        pipeline(trace,ATLAS_DXIL_DIR "/trace.dxil");pipeline(filter,ATLAS_DXIL_DIR "/filter.dxil");
        pipeline(resolve,ATLAS_DXIL_DIR "/resolve.dxil");
        pipeline(probeShader,ATLAS_DXIL_DIR "/probes.dxil");
        pipeline(traceGI,ATLAS_DXIL_DIR "/traceGI.dxil");
        probes=buffer(24*6*24*16,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,true);
        D3D12_QUERY_HEAP_DESC query{D3D12_QUERY_HEAP_TYPE_TIMESTAMP,16,0};
        DX(device->CreateQueryHeap(&query,IID_PPV_ARGS(&times)));
        DX(queue->GetTimestampFrequency(&frequency));
        stats=buffer(256,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
        event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        arena=buffer(capacity,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
        mapped=(char*)map(arena);
        spareArena=buffer(capacity,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
        spareMap=(char*)map(spareArena);
        glGenTextures(1,&display);glGenFramebuffers(1,&fbo);
    }
    ~DxrCity(){
        if(submitted && fence->GetCompletedValue()<submitted && SUCCEEDED(fence->SetEventOnCompletion(submitted,event)))WaitForSingleObject(event,INFINITE);
        CloseHandle(event);glDeleteFramebuffers(1,&fbo);glDeleteTextures(1,&display);
    }
    void draw(const Scene3D& s,int w,int h,float time){
        using Clock=std::chrono::steady_clock;
        static auto last=Clock::now();
        auto t0=Clock::now();
        ++frame;
        if(previous.width!=w || previous.height!=h)waitFrame(submitted);
        if(frame>2)waitFrame(frame-2);
        allocator.Swap(spareAllocator);
        arena.Swap(spareArena);
        std::swap(mapped,spareMap);
        readback.Swap(spareRead);
        temporary.swap(spareTemp);
        temporary.clear();
        cursor=0;
        static_assert(sizeof(Mat)==208 && sizeof(Vertex3D)==32);
        DX(allocator->Reset());DX(cmd->Reset(allocator.Get(),trace.Get()));stamp(0);
        glActiveTexture(GL_TEXTURE0);
        std::vector<D3D12_RAYTRACING_INSTANCE_DESC> instances;
        std::vector<Mat> materials;
        instances.reserve(s.objects.size());materials.reserve(s.objects.size());
        size_t triangles=0,animated=0;
        std::unordered_map<unsigned,Pose> positions;
        for(auto& obj:s.objects){
            auto& m=obj.mesh;
            if(!m.count) continue;
            auto& g=geometry(m);
            // Retain the shared 36-pose walking cycle through its next use.
            if(obj.motionId>=20000 && obj.motionId<30000)g.last=frame+120;
            triangles+=m.count/3;animated+=!m.animated.empty();
            auto& a=obj.material;
            D3D12_RAYTRACING_INSTANCE_DESC d{};
            for(int i=0;i<3;i++)for(int j=0;j<4;j++)d.Transform[i][j]=obj.model.at(i,j);
            d.InstanceID=UINT(instances.size());d.InstanceMask=255;
            if(a.alphaCutoff>0)d.Flags=D3D12_RAYTRACING_INSTANCE_FLAG_FORCE_NON_OPAQUE;
            d.AccelerationStructure=g.blas->GetGPUVirtualAddress();
            instances.push_back(d);
            Matrix4 prior=obj.model;
            unsigned key=m.identity*2654435761u;
            if(obj.motionId){
                key^=obj.motionId*2246822519u;
                positions[obj.motionId]={obj.model,m.identity};
                auto it=lastPosition.find(obj.motionId);
                if(it!=lastPosition.end() && it->second.mesh==m.identity)prior=it->second.transform;
            }else{
                // Distinguish parked vehicles sharing an instanced mesh.
                for(int axis=0;axis<3;axis++)key=(key^unsigned(int(d.Transform[axis][3]*32)))*16777619u;
            }
            key=1+((key^(key>>16))%65534);
            materials.push_back({g.descriptor,UINT(m.vertexCount*sizeof(Vertex3D)),texture(a.albedo),texture(a.orm),texture(a.glossMap),UINT(a.finish),texture(a.normalMap),
                UINT(a.puddles)+2u*UINT(a.hair>0)+4u*UINT(a.skin>0)+8u*UINT(a.cornea>0)+16u*UINT(a.cloth>0)+32u*UINT(a.faceDetail),
                {a.color,a.metallic},{a.emission,a.roughness},{{a.tileMetres,a.alphaCutoff,a.normalScale},a.hair},
                g.updated==frame?g.oldSlot:0,key,unsigned(obj.receiveFill),unsigned(obj.motionId!=0 || g.updated==frame),{}});
            materials.back().bruise={a.bruiseCenter,a.bruiseRadius};
            for(int i=0;i<3;i++)for(int j=0;j<4;j++)materials.back().oldTransform[i][j]=prior.at(i,j);
            if(a.cornea>0)for(int i=0;i<3;i++){
                for(int j=0;j<3;j++)materials.back().head[i][j]=a.headFrame.at(j,i);
                materials.back().head[i][3]=a.headFrame.at(i,3);
            }
        }
        auto release=[&](auto& cache){
            for(auto i=cache.begin();i!=cache.end();){
                if(i->second.last+2<frame){
                    if constexpr(requires {i->second.oldSlot;})if(i->second.oldSlot)freeSlots.push_back(i->second.oldSlot);
                    freeSlots.push_back(i->second.descriptor);i=cache.erase(i);}
                else ++i;
            }
        };
        lastPosition.swap(positions);
        release(models);release(textures);
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS in{};
        in.Type=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
        in.NumDescs=UINT(instances.size());in.InstanceDescs=stage(instances.data(),instances.size()*sizeof(instances[0]));
        flushBuilds();build(tlas,in,false);
        Params p{};
        auto& c=s.camera;
        Vec3 f=(c.target-c.eye).unit(),r=f.cross(c.up).unit(),u=r.cross(f);
        float extent=tanf(c.fov*.00872664626f);
        p.eye={c.eye,s.exposure};p.right={r,extent*w/h};p.up={u,extent};p.forward={f,s.wetness};
        p.sun={s.sunDirection.unit(),s.fog};p.power={s.sunlight,s.skyRotation};p.sky={s.zenith,time};p.horizon={s.horizon,s.rainfall};
        p.skyMap=texture(s.skyPanorama,true);
        p.width=w;p.height=h;p.tick=frame;
        p.oldEye=previous.eye;p.oldRight=previous.right;p.oldUp=previous.up;p.oldForward=previous.forward;
        p.reset=(!s.temporalAA || previous.width!=w || previous.height!=h || fabsf(previous.power.v.x-p.power.v.x)>.55f || f.dot(previous.forward.v)<.9f);
        for(auto& l:s.lights)if(p.lights<8 && !l.fillOnly){
            p.positions[p.lights]={l.position,l.sourceRadius};p.powers[p.lights++]={l.intensity,0};}
        for(auto& l:s.strips)if(p.lines<12){
            p.starts[p.lines]={l.start,l.radius};p.ends[p.lines]={l.end,l.range};p.radiance[p.lines++]={l.intensity,0};}
        size_t bytes=size_t(w)*h*4;
        if(previous.width!=w || previous.height!=h){
            readback=buffer(bytes,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
            spareRead=buffer(bytes,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
            auto gpu=[&](size_t n){return buffer(n,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,true);};
            output=gpu(bytes);raw=gpu(bytes*4);guide=gpu(bytes*4);history[0]=gpu(bytes*4);history[1]=gpu(bytes*4);
            motion=gpu(bytes*4);
            glBindTexture(GL_TEXTURE_2D,display);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
            glBindFramebuffer(GL_READ_FRAMEBUFFER,fbo);glFramebufferTexture2D(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,display,0);
        }
        p.pass=s.probeLighting;
        if(p.pass!=previous.pass || s.historyRevision!=sceneRevision)p.reset=1;
        sceneRevision=s.historyRevision;
        previous=p;
        ID3D12DescriptorHeap* heaps[]={heap.Get()};cmd->SetDescriptorHeaps(1,heaps);
        cmd->SetComputeRootSignature(root.Get());
        cmd->SetComputeRootShaderResourceView(0,tlas->GetGPUVirtualAddress());
        cmd->SetComputeRootShaderResourceView(1,stage(materials.data(),materials.size()*sizeof(Mat)));
        cmd->SetComputeRootShaderResourceView(2,stage(&p,sizeof(p)));
        cmd->SetComputeRootUnorderedAccessView(3,raw->GetGPUVirtualAddress());
        cmd->SetComputeRootUnorderedAccessView(4,guide->GetGPUVirtualAddress());
        cmd->SetComputeRootUnorderedAccessView(5,history[frame%2]->GetGPUVirtualAddress());
        cmd->SetComputeRootUnorderedAccessView(6,history[1-frame%2]->GetGPUVirtualAddress());
        cmd->SetComputeRootUnorderedAccessView(7,output->GetGPUVirtualAddress());
        cmd->SetComputeRootUnorderedAccessView(8,motion->GetGPUVirtualAddress());
        cmd->SetComputeRootUnorderedAccessView(9,probes->GetGPUVirtualAddress());
        cmd->SetComputeRootDescriptorTable(10,heap->GetGPUDescriptorHandleForHeapStart());
        stamp(1);
        if(p.pass){
            cmd->SetPipelineState(probeShader.Get());cmd->Dispatch(24,6,24);barrier();
            cmd->SetPipelineState(traceGI.Get());
        }
        stamp(2);cmd->Dispatch((w+7)/8,(h+7)/8,1);barrier();stamp(3);
        cmd->SetPipelineState(filter.Get());cmd->Dispatch((w+7)/8,(h+7)/8,1);barrier();
        cmd->SetPipelineState(resolve.Get());cmd->Dispatch((w+7)/8,(h+7)/8,1);barrier();
        stamp(4);transition(output,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);
        cmd->CopyBufferRegion(readback.Get(),0,output.Get(),0,bytes);
        transition(output,D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        stamp(5);cmd->ResolveQueryData(times.Get(),D3D12_QUERY_TYPE_TIMESTAMP,(frame%2)*8,6,stats.Get(),(frame%2)*64);
        auto t1=Clock::now();
        DX(cmd->Close());ID3D12CommandList* list[]={cmd.Get()};queue->ExecuteCommandLists(1,list);
        DX(queue->Signal(fence.Get(),frame));submitted=frame;
        // Present the last completed frame while the GPU traces this one.
        bool overlap=s.temporalAA && !p.reset && frame>1;
        waitFrame(overlap?frame-1:frame);DX(device->GetDeviceRemovedReason());
        auto t2=Clock::now();
        auto& ready=overlap?spareRead:readback;
        void* image;DX(ready->Map(0,nullptr,&image));
        glBindTexture(GL_TEXTURE_2D,display);
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,image);
        ready->Unmap(0,nullptr);
        glBindFramebuffer(GL_READ_FRAMEBUFFER,fbo);glBindFramebuffer(GL_DRAW_FRAMEBUFFER,0);
        glBlitFramebuffer(0,0,w,h,0,0,w,h,GL_COLOR_BUFFER_BIT,GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        auto t3=Clock::now();
        if(frame%15==0 && std::getenv("ATLAS_TIMING")){
            void* ptr;DX(stats->Map(0,nullptr,&ptr));
            auto ticks=(UINT64*)ptr+((frame-overlap)%2)*8;
            for(int j=1;j<=5;j++)std::cerr<<(ticks[j]-ticks[j-1])*1000./frequency<<" ";
            stats->Unmap(0,nullptr);
            auto ms=[](auto d){return std::chrono::duration<double,std::milli>(d).count();};
            std::cerr<<"update "<<ms(t0-last)<<" encode "<<ms(t1-t0)<<" gpu "<<ms(t2-t1)<<" present "<<ms(t3-t2)<<std::endl;
        }
        last=t3;
        if(frame==1)std::cerr<<"DXR "<<w<<"x"<<h<<" instances "<<instances.size()<<" animated "<<animated<<" triangles "<<triangles<<std::endl;
    }
};
void drawDxr(std::shared_ptr<DxrCity>& dx,const Scene3D& s,int w,int h,float time){
    if(!dx)dx=std::make_shared<DxrCity>();
    dx->draw(s,w,h,time);
}
}
