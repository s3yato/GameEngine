#include <atlas/Window.hpp>
#include <atlas/physics/PhysicsProps.hpp>
#include <atlas/graphics/Texture.hpp>
#include <atlas/GLFWContext.hpp>
#include <atlas/render/Renderer3D.hpp>
#include <atlas/render/RayVolume.hpp>
#include <algorithm>
#include <iostream>
#include <stdexcept>

using namespace atlas;
int main() {
    GLFWContext context;
    Window window(384,384,false);
    if(!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress))) return 1;
    Renderer3D renderer;
    auto box=Mesh3D::cube();
    {
        Vertex3D vertices[]={{{1,1,1},{}},{{3,1,1},{}},{{1,3,3},{}}};
        unsigned indices[]={0,1,2};
        Mesh3D mesh(vertices,indices);
        auto world=std::make_shared<PhysicsWorld>();
        PhysicsProps props(world);
        auto id=props.fit(mesh,{0,4,0},{},{},2);
        Scene3D sample;
        props.submit(sample);
        auto& m=sample.objects.at(0).model;
        auto hit=world->ray({0,9,0},{0,0,0});
        if(m.at(0,0)!=2 || m.at(0,3)!=-4 || m.at(1,3)!=0 || !hit ||
           hit->body!=id || std::abs(hit->point.y-6)>.001f)
            throw std::runtime_error("Fitted mesh and collision bounds disagree");
        props.clear();
        if(world->contains(id)) throw std::runtime_error("Orphaned prop");
    }
    Scene3D scene;
    scene.camera={{0,0,2},{0,0,0},{0,1,0},42};
    scene.sunDirection={1,.4f,1};
    scene.shadowRadius=24;
    scene.objects.push_back({box,Matrix4::scale(2,2,.05f),{{.42f,.28f,.19f}}});
    scene.objects.push_back({box,Matrix4::translation(.18f,.05f,.4f)*Matrix4::scale(.13f,.61f,.07f),{}});
    float time=0;
    auto capture=[&]() {
        renderer.render(scene,384,384,time);
        std::vector<unsigned char> data(384*384*3);
        glReadPixels(0,0,384,384,GL_RGB,GL_UNSIGNED_BYTE,data.data());
        if(glGetError()!=GL_NO_ERROR) throw std::runtime_error("Renderer OpenGL error");
        return data;
    };
    auto changed=[](auto& a,auto& b) {
        size_t count=0;
        for(size_t i=0;i<a.size();i++) count+=std::abs(a[i]-b[i])>2;
        return count;
    };
    auto baseline=capture();
    scene.shadows={1,512};
    auto detailed=capture();
    if(changed(baseline,detailed)<100) throw std::runtime_error("Missing detail shadow");
    scene.shadows.detailResolution=1024;
    scene.aperture=.027f;
    scene.focusDistance=1.93f;
    auto& mat=scene.objects.front().material;
    mat.skin=1;
    mat.diffusionScale=0;
    auto hard=capture();
    mat.diffusionScale=16;
    auto soft=capture();
    if(changed(hard,soft)<100) throw std::runtime_error("Missing surface diffusion");
    scene.shadows={};
    scene.aperture=0;
    mat.skin=0;
    auto restored=capture();
    if(changed(baseline,restored)>0) throw std::runtime_error("Pass state leaked between frames");

    scene.atmosphere.density=.13f;
    scene.atmosphere.downsample=3;
    auto air=capture();
    if(changed(restored,air)<500) throw std::runtime_error("Atmospheric extinction missing");
    scene.lights={{{0,.5f,1},{2,2,2},true}};
    auto fill=capture();
    if(changed(air,fill)) throw std::runtime_error("Portrait fill scattered through fog");
    scene.lights.front().fillOnly=false;
    // Black surfaces isolate the in-scattered light from direct reflection.
    scene.objects.front().material.color={};
    scene.objects.back().material.color={};
    auto inFog=capture();
    scene.lights.clear();
    auto withoutLamp=capture();
    if(changed(inFog,withoutLamp)<500) throw std::runtime_error("Lamp ignored");
    scene.objects.front().material.color={.42f,.28f,.19f};
    scene.objects.back().material.color={.5f,.5f,.5f};
    scene.atmosphere={};
    scene.renderScale=.75f;
    scene.temporalAA=true;
    capture();
    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT,viewport);
    if(viewport[2]!=384 || viewport[3]!=384) throw std::runtime_error("Internal viewport leaked");
    scene.temporalAA=false;
    scene.renderScale=1;
    auto afterAir=capture();
    if(changed(restored,afterAir)) throw std::runtime_error("Atmosphere leaked");

    // A mirror sees a coloured emitter located entirely behind the camera.
    scene.objects.clear();
    scene.sunlight={};
    // Exclude drifting sky clouds from the full-frame emitter comparison.
    scene.zenith=scene.horizon={};
    scene.bloom=0;
    scene.fog=0;
    scene.objects.push_back({box,Matrix4::scale(2,2,.05f),{{.8f,.8f,.8f},1,.08f}});
    scene.objects.front().visibleInProbe=false;
    scene.objects.push_back({box,Matrix4::translation(0,0,4)*Matrix4::scale(3,3,.1f),
                             {{0,0,0},0,1,{4,0,0}},false});
    auto noProbe=capture();
    scene.probe.resolution=64;
    scene.probe.position={0,0,.2f};
    scene.probe.refreshDistance=.1f;
    auto red=capture();
    constexpr int pixel=3*(192*384+192);
    if(red[pixel]-red[pixel+2]<100 || red[pixel]-noProbe[pixel]<30)
        throw std::runtime_error("Off-screen reflection missing");
    scene.objects[1].material.emission={0,0,4};
    scene.probe.position.x=.2f;
    for(int i=1;i<=6;i++) {
        time=.02f*i;
        auto frame=capture();
        if(changed(red,frame)) throw std::runtime_error("Incomplete probe visible");
    }
    time+=.125f;
    auto half=capture();
    time+=.15f;
    auto blue=capture();
    if(blue[pixel+2]-blue[pixel]<100 || half[pixel]<100 || half[pixel+2]<100)
        throw std::runtime_error("Broken reflection transition");
    // A stationary camera should see weather blend in. A second request
    // mid-capture must survive until the next complete set of six faces.
    scene.probe.transitionSeconds=.6f;
    scene.objects[1].material.emission={4,0,0};
    ++scene.probe.lightingRevision;
    for(int i=0;i<6;i++) {
        if(i==3) ++scene.probe.lightingRevision;
        time+=.02f;
        auto frame=capture();
        if(changed(frame,blue)) throw std::runtime_error("Abrupt weather refresh");
    }
    time+=.3f;
    auto weather=capture();
    if(weather[pixel]<100 || weather[pixel+2]<100) throw std::runtime_error("Weather did not blend");
    scene.objects[1].material.emission={0,0,4};
    time+=.32f;
    for(int i=0;i<6;i++) { time+=.02f; capture(); }
    time+=.62f;
    auto latest=capture();
    if(changed(latest,blue)) throw std::runtime_error("Queued weather refresh lost");
    scene.objects[1].visibleInProbe=false;
    scene.probe.revision++;
    auto hidden=capture();
    if(changed(hidden,blue)<100) throw std::runtime_error("Probe exclusion failed");
    scene.probe.resolution=0;
    auto off=capture();
    if(changed(off,noProbe)) throw std::runtime_error("Probe leaked into disabled pass");

    scene.zenith=Scene3D{}.zenith; scene.horizon=Scene3D{}.horizon;
    // Thin bright strips on a nearly coplanar surface, with subpixel camera shake.
    scene.objects.clear();
    scene.objects.push_back({box,Matrix4::scale(3,3,.01f),{{0,0,0}}});
    for(int i=-42;i<=42;i++)
        scene.objects.push_back({box,Matrix4::translation(.016f*i,0,.012f)*Matrix4::scale(.003f,2,.002f),
                                 {{0,0,0},0,1,{.8f,.8f,.8f}},false});
    auto variation=[&](bool enabled) {
        scene.temporalAA=enabled;
        std::vector<unsigned char> last;
        long total=0;
        for(int i=0;i<32;i++) {
            scene.camera.eye.x=scene.camera.target.x=(i%2?.0008f:-.0008f);
            time+=.016f;
            auto current=capture();
            if(i>=16) for(size_t j=0;j<current.size();j+=3)
                total+=std::abs(current[j]-last[j]);
            last=std::move(current);
        }
        return total;
    };
    auto onePass=capture();
    scene.depthPrepass=true;
    auto twoPass=capture();
    if(changed(onePass,twoPass)) throw std::runtime_error("Depth prepass changed thin geometry");
    auto spatial=variation(false);
    auto temporal=variation(true);
    std::cout<<"Edge variation spatial "<<spatial<<" temporal "<<temporal<<std::endl;
    if(!spatial || temporal>=spatial*.85) throw std::runtime_error("Unstable temporal edges");
    scene.historyRevision++;
    auto cut=capture();
    scene.temporalAA=false;
    auto reference=capture();
    if(changed(cut,reference)) throw std::runtime_error("History survived explicit cut");

    // Equivalent screen trajectories via camera, model and streamed vertices.
    // The background is uniform and the moving surface is emissive.
    scene.objects.clear();
    std::vector<Vertex3D> vertices;
    std::vector<unsigned> indices;
    for(int i=-24;i<=24;i++) {
        unsigned start=vertices.size();
        for(float y:{-.48f,.48f}) for(float x:{-.004f,.004f})
            vertices.push_back({{i*.018f+x+y*.27f,y,0},{0,0,1}});
        for(unsigned j:{0,1,2,2,1,3}) indices.push_back(start+j);
    }
    Mesh3D stripes(vertices,indices);
    scene.objects.push_back({box,Matrix4::scale(3,3,.01f),{{0,0,0}}});
    scene.objects.push_back({stripes,Matrix4::identity(),{{0,0,0},0,1,{.8f,.8f,.8f}},false});
    scene.temporalAA=true;
    auto trajectory=[&](int path) {
        ++scene.historyRevision;
        auto& obj=scene.objects.back();
        obj.motionId=path==3?0:1;
        scene.objects.front().motionId=2;
        std::vector<unsigned char> image;
        for(int i=0;i<10;i++) {
            float shift=i*.0123f;
            scene.camera.eye.x=scene.camera.target.x=path==0?-shift:0;
            scene.objects.front().model=Matrix4::translation(path==0?0:shift,0,0)*Matrix4::scale(3,3,.01f);
            obj.model=Matrix4::translation(path==1?shift:0,0,.012f);
            if(path>=2) {
                auto pose=vertices;
                for(auto& v:pose) v.position.x+=shift;
                stripes.updateVertices(pose);
            }
            time+=.016f;
            image=capture();
        }
        return image;
    };
    auto camera=trajectory(0), rigid=trajectory(1), streamed=trajectory(2), untracked=trajectory(3);
    auto a=changed(camera,rigid), b=changed(camera,streamed), c=changed(camera,untracked);
    std::cout<<"Motion mismatches rigid "<<a<<" streamed "<<b<<" untracked "<<c<<std::endl;
    if(c<1000 || a>c/8 || b>c/8) throw std::runtime_error("Incorrect mesh reprojection");

    // The bright occluder must not persist on the newly exposed wall.
    scene.objects.clear();
    scene.camera.eye.x=scene.camera.target.x=0;
    scene.objects.push_back({box,Matrix4::scale(3,3,.01f),{{0,0,0}}});
    scene.objects.push_back({box,Matrix4::translation(0,0,.4f)*Matrix4::scale(.7f,.7f,.01f),
                             {{0,0,0},0,1,{2,2,2}},false});
    scene.objects.back().motionId=3;
    ++scene.historyRevision;
    auto covered=capture();
    scene.objects.back().model=Matrix4::translation(1,0,.4f);
    time+=.016f;
    auto revealed=capture();
    scene.temporalAA=false;
    auto wall=capture();
    if(covered[pixel]<150 || std::abs(revealed[pixel]-wall[pixel])>2)
        throw std::runtime_error("Occluder persisted on exposed wall");

    // This emitter is entirely above the camera frustum. Its mirror
    // image should stay visible on the wet road as we walk toward it.
    scene=Scene3D{};
    scene.sunlight={};
    scene.bloom=scene.fog=0;
    scene.wetness=1;
    scene.camera={{0,1.4f,3},{0,0,0},{0,1,0},42};
    Material3D road{{.04f,.04f,.04f}};
    road.finish=Finish3D::Asphalt;
    road.puddles=true;
    scene.objects.push_back({box,Matrix4::translation(0,-.05f,0)*Matrix4::scale(24,.1f,24),road});
    scene.objects.push_back({box,Matrix4::translation(0,2,-4)*Matrix4::scale(6,1.6f,.2f),
                             {{0,0,0},0,1,{6,0,0}},false});
    auto dull=capture();
    scene.strips.push_back({{-3,1,0},{3,1,0},{4,0,0}});
    auto glow=capture();
    if(glow[pixel]<dull[pixel]+10) throw std::runtime_error("Missing line light");
    std::swap(scene.strips.front().start,scene.strips.front().end);
    auto reversed=capture();
    if(changed(glow,reversed)) throw std::runtime_error("Line light depends on endpoint order");
    scene.strips.clear();
    scene.lights.push_back({{0,1,0},{60,60,60},true});
    auto isolated=capture();
    if(changed(dull,isolated)) throw std::runtime_error("Fill leaked onto road");
    scene.objects[0].receiveFill=true;
    auto lit=capture();
    if(changed(lit,dull)<100) throw std::runtime_error("Fill light missing");
    scene.lights.clear();
    scene.planarPuddles=scene.temporalAA=true;
    for(int i=0;i<18;i++) {
        time+=1.f/30;
        scene.camera.eye.z-=.04f;
        scene.camera.target.z-=.04f;
        auto wet=capture();
        int redPixels=0;
        for(size_t k=0;k<wet.size();k+=3)
            redPixels+=wet[k]>wet[k+2]+55;
        if(redPixels<500) throw std::runtime_error("Off-screen road reflection vanished");
    }

    // Move the scene uphill. Only water should receive the bounded mirror.
    scene.temporalAA=false;
    scene.puddleLevel=4;
    scene.planarCenter={0,4,0};
    scene.planarExtent={2,.01f,2};
    for(auto& obj:scene.objects) obj.model=Matrix4::translation(0,4,0)*obj.model;
    scene.camera.eye.y+=4;
    scene.camera.target.y+=4;
    auto soil=capture();
    scene.planarPuddles=false;
    auto dryMirror=capture();
    if(changed(soil,dryMirror)) throw std::runtime_error("Pond reflection leaked onto pavement");
    scene.planarPuddles=true;
    scene.objects[0].material.finish=Finish3D::ShallowWater;
    auto pond=capture();
    int reflected=0;
    for(size_t k=0;k<pond.size();k+=3) reflected+=pond[k]>pond[k+2]+55;
    if(reflected<500) throw std::runtime_error("Elevated pond lost off-screen emitter");

    // Reflected red wall spans the viewport. The image must still
    // contain the emitter at the extreme left/right during the pan.
    int borders[2]{};
    for(int y=0;y<384;y++) for(int edge=0;edge<2;edge++) {
        size_t k=(y*384+(edge?382:1))*3;
        borders[edge]+=pond[k]>pond[k+2]+55;
    }
    if(std::min(borders[0],borders[1])<3) throw std::runtime_error("Mirror faded at viewport edge");

    // A second pool on a different terrace must survive a slot swap,
    // and disabling it must leave the other reflection intact.
    scene.objects[0].model=Matrix4::translation(-1,3.95f,0)*Matrix4::scale(1.95f,.1f,4);
    scene.planarCenter={-1,4,0};
    scene.planarExtent={1,.01f,2};
    auto terrace=scene.objects[0];
    terrace.model=Matrix4::translation(1,4.13f,0)*Matrix4::scale(1.95f,.1f,4);
    scene.objects.push_back(terrace);
    for(int frame=0;frame<6;frame++) {
        scene.camera.eye.x+=.025f;
        scene.camera.target.x+=.025f;
        scene.secondaryMirror={{1,4.18f,0},scene.planarExtent,1};
        auto pair=capture();
        std::swap(scene.planarCenter,scene.secondaryMirror.center);
        scene.puddleLevel=scene.planarCenter.y;
        auto swapped=capture();
        if(changed(pair,swapped)) throw std::runtime_error("Mirror changed on slot swap");
        scene.secondaryMirror.weight=0;
        auto rightOnly=capture();
        std::swap(scene.planarCenter,scene.secondaryMirror.center);
        scene.puddleLevel=scene.planarCenter.y;
        auto leftOnly=capture();
        int left=0,right=0;
        for(size_t k=0;k<pair.size();k+=3) {
            left+=pair[k]>rightOnly[k]+30;
            right+=pair[k]>leftOnly[k]+30;
            if(std::abs(pair[k]-rightOnly[k])>2 && std::abs(pair[k]-leftOnly[k])>2)
                throw std::runtime_error("Mirror footprints overlap");
        }
        if(left<100 || right<100) throw std::runtime_error("Missing terrace reflection");
    }

    // Capture the same patch of water over two depths and two bed colours.
    scene=Scene3D{};
    scene.camera={{0,1.4f,3},{0,0,0},{0,1,0},42};
    scene.sunlight=scene.zenith=scene.horizon={};
    scene.bloom=scene.fog=0;
    scene.wetness=1;
    scene.depthPrepass=true;
    Material3D sheet{};
    sheet.finish=Finish3D::ShallowWater;
    sheet.puddles=true;
    scene.objects.push_back({box,Matrix4::translation(0,-.005f,0)*Matrix4::scale(10,.01f,10),sheet,false});
    scene.objects.push_back({box,Matrix4::translation(0,-.08f,0)*Matrix4::scale(12,.1f,12),
                             {{0,0,0},0,1,{.8f,0,0}},false});
    auto shallow=capture();
    scene.objects[1].model=Matrix4::translation(0,-.2f,0)*Matrix4::scale(12,.1f,12);
    auto deep=capture();
    if(shallow[pixel]-deep[pixel]<20) throw std::runtime_error("Missing absorption with depth");
    scene.objects[1].material.emission={0,0,.8f};
    auto bottom=capture();
    if(bottom[pixel+2]-bottom[pixel]<50) throw std::runtime_error("Water hides bed colour");
    scene.splashes.push_back({{0,0,0},{0,0,1},time,1});
    time+=.1f;
    auto spray=capture();
    if(changed(spray,bottom)<10) throw std::runtime_error("Missing spray without rainfall");
    time+=.55f;
    auto expired=capture();
    if(changed(expired,bottom)) throw std::runtime_error("Spray persisted after impact");

    // Only the ray volume contains the ceiling, never rasterized or captured
    // in a probe. No planar mirror or screen-space hit can reflect its colour.
    scene.splashes.clear();
    scene.objects[1].material.emission={};
    scene.horizon={.6f,.6f,.6f};
    scene.camera={{0,.65f,2.4f},{0,0,0},{0,1,0},24};
    auto ceiling=[&](Vec3 tint,float y) {
        auto grid=std::make_unique<RayVolume>(Vec3{-6,-2,-10},Vec3{6,4,6},.2f);
        Vertex3D vertices[]={{{-5,y,-9},{}},{{5,y,-9},{}},{{-5,y,5},{}},{{5,y,5},{}}};
        unsigned triangles[]={0,1,2,2,1,3};
        grid->addTriangles(vertices,triangles,tint);
        if(grid->occupiedCells()<3500) throw std::runtime_error("Ray volume has holes");
        grid->upload();
        return grid;
    };
    auto redGrid=ceiling({1,0,0},2.4f), greenGrid=ceiling({0,1,0},2.4f);
    scene.rays=redGrid.get();
    auto redHit=capture();
    scene.rays=greenGrid.get();
    auto greenHit=capture();
    std::cout<<"Offscreen reflection delta "<<int(redHit[pixel])-greenHit[pixel]
             <<" "<<int(greenHit[pixel+1])-redHit[pixel+1]<<std::endl;
    if(redHit[pixel]-greenHit[pixel]<20 || greenHit[pixel+1]-redHit[pixel+1]<20)
        throw std::runtime_error("World ray missed offscreen surface");
    scene.objects.front().material.puddles=false;
    scene.objects.front().material.finish=Finish3D::Standard;
    scene.wetness=0;
    auto overhang=ceiling({0,0,0},.52f);
    scene.rays=overhang.get();
    auto coveredFloor=capture();
    scene.rayStrength=0;
    auto bareFloor=capture();
    if(bareFloor[pixel]-coveredFloor[pixel]<5) throw std::runtime_error("No sky occlusion from grid");
    scene.rays=nullptr;
    auto noGrid=capture();
    if(changed(noGrid,bareFloor)) throw std::runtime_error("Disabled grid affected frame");

    // A gap in a fixed canopy should illuminate the damp surface directly
    // below it, regardless of where the actor's capture is refreshed.
    scene=Scene3D{};
    scene.camera={{0,2,0},{0,0,0},{0,0,-1},42};
    scene.sunlight={};
    scene.horizon=scene.zenith={.55f,.65f,.85f};
    scene.bloom=scene.fog=0;
    scene.skyAccessSpan=8;
    scene.probe.diffuse=1;
    scene.probe.resolution=32;
    scene.probe.position={0,1,0};
    Material3D soilMat{{.5f,.5f,.5f},0,.92f};
    soilMat.puddles=true;
    scene.objects.push_back({box,Matrix4::translation(0,-.05f,0)*Matrix4::scale(8,.1f,8),soilMat});
    std::vector<unsigned char> field(4*16*16,255);
    Texture clearSky(16,16,field);
    scene.canopy=&clearSky;
    auto openGround=capture();
    for(size_t i=2;i<field.size();i+=4) field[i]=0;
    Texture shade(16,16,field);
    scene.canopy=&shade;
    auto closedGround=capture();
    if(openGround[pixel]-closedGround[pixel]<30) throw std::runtime_error("Canopy layer ignored");
    scene.probe.position.x=5;
    ++scene.probe.revision;
    auto relocated=capture();
    if(changed(closedGround,relocated)) throw std::runtime_error("Static canopy follows actor");

    scene.objects.front().material.puddles=false;
    scene.contactShadows=true;
    auto noFeet=capture();
    scene.contacts[0]=scene.contacts[1]={3,0,3};
    auto movedContacts=capture();
    if(changed(noFeet,movedContacts)) throw std::runtime_error("Phantom foot contact");
    scene.contacts[0]=scene.contacts[1]={};
    scene.footShadows=true;
    auto withFeet=capture();
    if(noFeet[pixel]-withFeet[pixel]<10) throw std::runtime_error("Missing foot contact");
    scene.footShadows=scene.contactShadows=false;
    scene.objects.front().receiveFill=true;
    scene.probe.fillResponse=1;
    scene.lights={{{0,1,0},{1,1,1},true}};
    auto underLeaves=capture();
    scene.canopy=&clearSky;
    auto inGap=capture();
    if(inGap[pixel]-underLeaves[pixel]<10) throw std::runtime_error("Actor ignores canopy");

    scene=Scene3D{};
    scene.camera={{0,0,3},{0,0,0},{0,1,0},42};
    scene.sunlight=scene.zenith=scene.horizon={};
    scene.bloom=scene.fog=0;
    scene.objects.push_back({box,Matrix4::scale(3,3,.04f),{{.5f,.5f,.5f}}});
    scene.objects.back().receiveFill=true;
    scene.objects.push_back({box,Matrix4::translation(.5f,0,.8f)*Matrix4::scale(.27f,.5f,.1f),{}});
    scene.objects.back().receiveFill=true;
    scene.lights={{{1,0,1.6f},{10,10,10},true}};
    auto exposed=capture();
    scene.lights.front().shadowFov=64;
    auto shaded=capture();
    if(exposed[pixel]-shaded[pixel]<20) throw std::runtime_error("Missing actor shadow");
    scene.objects.back().receiveFill=false;
    auto excluded=capture();
    if(std::abs(exposed[pixel]-excluded[pixel])>3) throw std::runtime_error("Unrelated object casts fill shadow");
}
