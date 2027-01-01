// Part of CityDistrict::Impl. A unique mesh is allocated only for cars in use or damaged.
struct Coach {
    struct Panel {
        int surface,door,glass,part;
        std::vector<unsigned> indices;
        std::vector<Vertex3D> vertices,rest;
        std::unique_ptr<Mesh3D> mesh;
        struct Lip {unsigned src,opposite;};
        unsigned original=0;
        std::vector<Lip> lips;
        std::vector<bool> split;
    };
    struct Attachment {
        Vec3 center,size;
        float kg,impactJ;
        BodyHandle body{};
        JointHandle joint{};
        bool present=false;
    };
    // Centres are in mesh space. Each pair of fixtures shares a break load.
    std::array<Attachment,10> trim{{
        {{0,.78f,-1.69f},{1.51f,.065f,1.01f},16,1650},
        {{0,.9f,1.94f},{1.46f,.075f,.57f},14,1480},
        {{0,.36f,-2.16f},{1.64f,.29f,.19f},9,520},
        {{0,.36f,2.16f},{1.64f,.29f,.19f},9,570},
        {{-1.02f,1.f,-.72f},{.21f,.1f,.14f},1,48},
        {{1.02f,1.f,-.72f},{.21f,.1f,.14f},1,48},
        {{-.67f,.69f,-2.16f},{.39f,.17f,.11f},2,86},
        {{.67f,.69f,-2.16f},{.39f,.17f,.11f},2,86},
        {{-.67f,.73f,2.16f},{.39f,.17f,.11f},2,80},
        {{.67f,.73f,2.16f},{.39f,.17f,.11f},2,80}
    }};
    std::shared_ptr<CrushFrame> frame=std::make_shared<CrushFrame>();
    unsigned drawn=0,tears=0;
    BodyHandle id;
    int style;
    Material3D paint;
    std::vector<Panel> panels;
    Vec3 parking{};
    std::vector<Vec3> hull,restHull;
    std::array<BodyHandle,4> tires{},doors{};
    std::array<bool,6> broken{};
    std::array<JointHandle,4> hinges{};
    float mass=1460;
    Coach(BodyHandle body,int type,Material3D color):id(body),style(type),paint(color) {
        Data model;
        model.coachwork(style);
        // Engine bay exposed when the bonnet lifts away.
        float y=style==2?.76f:style==1?.558f:.63f;
        model.box(Tyre,{0,y-.22f,-1.62f},{1.37f,.19f,.89f});
        model.box(Steel,{0,y-.11f,-1.58f},{.79f,.21f,.54f});
        model.box(Tyre,{0,y,-1.58f},{.52f,.06f,.49f});
        for(int i=-3;i<=3;i++)
            model.box(Steel,{.055f*i,y+.035f,-1.58f},{.016f,.018f,.36f});
        for(float sign:{-1.f,1.f}) {
            model.box(Tyre,{.546f*sign,y-.095f,-1.53f},{.244f,.175f,.33f});
            model.tube(Chrome,{.335f*sign,y,-1.36f},{.47f*sign,y,-1.36f},.027f,.027f);
            model.tube(Tyre,{.47f*sign,y,-1.36f},{.56f*sign,y-.061f,-1.55f},.03f,.031f);
        }
        model.box(Steel,{0,y-.194f,-1.969f},{1.22f,.303f,.084f});
        for(int i=0;i<8;i++)
            model.box(Tyre,{0,y-.313f+.034f*i,-2.015f},{1.14f,.014f,.019f});
        for(int i=0;i<Wheels;i++) {
            auto& src=model.batches[i];
            if(src.indices.size()%6) throw std::logic_error("Expected quad vehicle patches");
            std::array<Batch,21> groups;
            std::array<std::unordered_map<unsigned,unsigned>,21> reuse;
            for(size_t k=0;k<src.indices.size();k+=6) {
                Vec3 p{};
                // Keep both triangles of each stamped quad on the same panel.
                for(int j:{0,1,2,4}) p=p+src.vertices[src.indices[k+j]].position*.25f;
                int side=p.x>0;
                int door=side+((p.z>.12f && style!=1)?2:0);
                int group=0;
                if(i==Glazing) {
                    // Windscreens run across the vehicle. Side windows face outwards.
                    auto n=src.vertices[src.indices[k]].normal;
                    group=std::abs(n.x)>.65f?5+door:(p.z<0?9:10);
                } else if(std::abs(p.x)>.975f && p.y>.78f && p.z>-.88f && p.z<-.56f)
                    group=15+side;
                else if(std::abs(p.z)>1.94f && (i==WhiteLED || i==Window || i==Gold || i==Red))
                    group=17+side+(p.z>0?2:0);
                else if(std::abs(p.z)>2.04f && p.y<.51f) group=13+(p.z>0);
                else if(i==Paint && std::abs(src.vertices[src.indices[k]].u-.5f)<.406f && p.z< -1.16f && p.y>.57f && src.vertices[src.indices[k]].normal.y>.55f) group=11;
                else if(i==Paint && std::abs(p.x)<.79f && p.z>1.63f && p.y>.78f && src.vertices[src.indices[k]].normal.y>.55f) group=12;
                else if(std::abs(p.x)>.69f && p.y>.256f && p.y<1.17f &&
                          p.z>-.95f && p.z<(style==1?.61f:.93f)) group=1+door;
                auto& b=groups[group];
                for(int j=0;j<6;j++) {
                    auto index=src.indices[k+j];
                    auto [it,added]=reuse[group].emplace(index,unsigned(b.vertices.size()));
                    if(added) b.vertices.push_back(src.vertices[index]);
                    b.indices.push_back(it->second);
                }
            }
            for(int g=0;g<21;g++) if(!groups[g].indices.empty()) {
                auto& b=groups[g];
                unsigned original=b.vertices.size();
                // Reserve seam vertices so a tear never replaces a mesh already submitted this frame.
                if(i==Paint) b.vertices.resize(original+2*(1+b.indices.size()/30),b.vertices.front());
                auto mesh=std::make_unique<Mesh3D>(b.vertices,b.indices);
                if(g>=11) trim[g-11].present=true;
                panels.push_back({i,g>0 && g<9?(g-1)%4:-1,g>=5 && g<11?g-5:-1,g>=11?g-11:-1,std::move(b.indices),b.vertices,b.vertices,std::move(mesh),original,{},{}});
                if(i==Paint) panels.back().split.resize(panels.back().indices.size()/6);
            }
        }
        for(float x:{-1.f,1.f}) {
            for(float z:{-2.19f,-1.7f,-.9f,0.f,.9f,1.7f,2.19f})
                for(float y:{-.45f,.23f}) hull.push_back({x*(fabsf(z)>2?.79f:.92f),y,z});
            if(style!=1) for(float z:{-.36f,style==2?1.32f:.72f})
                hull.push_back({x*.66f,style==2?.96f:.76f,z});
        }
        restHull=hull;
    }
    void removeParts(PhysicsWorld& w) {
        for(auto& a:trim) if(w.contains(a.body)) w.remove(a.body);
        for(auto h:tires) if(w.contains(h)) w.remove(h);
        for(auto h:doors) if(w.contains(h)) w.remove(h);
    }
    static Vec3 doorCenter(int k) {return {k%2?.94f:-.94f,.7f,k<2?-.4f:.53f};}
    void install(PhysicsWorld& w) {
        auto m=w.transform(id);
        auto axis=[&](int i){return Vec3{m.at(0,i),m.at(1,i),m.at(2,i)};};
        auto world=[&](Vec3 p){return axis(3)+axis(0)*p.x+axis(1)*p.y+axis(2)*p.z;};
        for(size_t k=0;k<trim.size();k++) {
            auto& a=trim[k];
            if(!a.present) continue;
            auto off=a.center-Vec3{0,.65f,0};
            auto mat=k<2?materials::aluminium:k<6?materials::plastic:materials::glass;
            a.body=w.childBox(id,off,a.size,{mat,a.kg});
            // Fix hood/trunk at their inboard edge for a physical lever arm.
            if(k<2) off.z+=k==0?.46f:-.25f;
            float force=a.kg*3900;
            a.joint=w.fasten(id,a.body,world(off),{.strength={force,force*(k<4?.27f:.09f),.18f,a.impactJ}});
            mass-=a.kg;
        }
        for(int k=0;k<(style==1?2:4);k++) {
            auto center=doorCenter(k)-Vec3{0,.65f,0};
            auto pivot=Vec3{k%2?.89f:-.89f,.05f,k<2?-.94f:.13f};
            doors[k]=w.childBox(id,center,{.105f,.81f,k<2?1.f:.755f},{materials::steel,27});
            hinges[k]=w.fasten(id,doors[k],world(pivot),{Fastener::Type::Hinge,
                {110000,16000,.25f,3300},axis(1)*(k%2?1.f:-1.f),0,74,6});
            w.driveHinge(hinges[k],0,1600,12);
            mass-=27;
        }
    }
    void breakGlass(PhysicsWorld& w,PhysicsProps& debris,int index) {
        if(broken[index]) return;
        bool found=false;
        for(auto& panel:panels) if(panel.glass==index) {
            found=true;
            auto& v=panel.vertices;
            for(size_t i=0;i<14;i++) {
                Vec3 p=v[i*v.size()/14].position;
                bool side=index<4 && doors[index].value;
                auto source=side?doors[index]:id;
                Vec3 offset=p-(side?doorCenter(index):Vec3{0,.65f,0});
                if(side) offset.x+=index%2?.16f:-.16f;
                float width=.022f+.007f*((i*5)%7),length=.038f+.009f*(i%6);
                float mass=width*length*6.6f;
                auto h=w.fragment(source,offset,{width,.009f,length},mass,1.4f+.19f*(i%7));
                w.configurePart(h,{materials::glass,mass});
                debris.attachBox(h,{{.23f,.47f,.54f},.68f,.09f});
            }
        }
        if(found) broken[index]=true;
        debris.limit(112);
    }
    void separate(PhysicsWorld& w,PhysicsProps& debris,int kind,int index) {
        if(kind==0) {breakGlass(w,debris,style==1?4:index);return;}
        if(kind==1) {
            if(doors[index].value && w.load(hinges[index]).attached) {
                breakGlass(w,debris,index);
                w.release(hinges[index]);
            }
            return;
        }
        if(kind==2 && !tires[index].value) {
            tires[index]=w.detachWheel(id,index);
            mass-=21;
        }
        w.fitCarNodes(id,frame,style,mass);
    }
    void dent(PhysicsWorld& w,PhysicsProps& debris,const Impact& hit) {
        auto m=w.transform(id);
        auto local=[&](Vec3 v){
            auto axis=[&](int i){return v.dot({m.at(0,i),m.at(1,i),m.at(2,i)});};
            return Vec3{axis(0),axis(1),axis(2)};
        };
        Vec3 point=local(hit.point-w.position(id));

        int door=(point.x>0)+((point.z>.12f && style!=1)?2:0);
        bool side=fabsf(point.z)<1.02f;
        if(hit.energy>4500 || (hit.energy>15 && point.y>.27f))
            breakGlass(w,debris,side?door:(point.z<0?4:5));
        // Fittings now fail from solver reaction forces, independently of this glass event.
    }
    void advance(PhysicsWorld& w,PhysicsProps& debris) {
        if(drawn==frame->revision) return;
        drawn=frame->revision;
        for(size_t i=0;i<hull.size();i++)
            hull[i]=restHull[i]+frame->displacement(restHull[i]);
        for(auto& panel:panels) {
            if(panel.door>=0 && hinges[panel.door].value && !w.load(hinges[panel.door]).attached) continue;
            if(panel.glass>=0 && broken[panel.glass]) continue;
            if(panel.part>=0 && !w.load(trim[panel.part].joint).attached) continue;
            auto& v=panel.vertices;
            for(size_t i=0;i<panel.original;i++) {
                auto p=panel.rest[i].position;
                auto local=p-Vec3{0,.65f,0};
                v[i].position=p+frame->displacement(local);
                if(panel.surface==Paint && frame->fractures)
                    v[i].position=v[i].position+panel.rest[i].normal*frame->buckle(local);
                v[i].normal={};
            }
            auto& ix=panel.indices;
            if(panel.glass>=0) {
                bool split=false;
                for(size_t k=0;k<ix.size() && !split;k+=3) for(int j=0;j<3;j++) {
                    unsigned a=ix[k+j],b=ix[k+(j+1)%3];
                    if(CrushFrame::paneFails(panel.rest[a].position-panel.rest[b].position,
                                             v[a].position-v[b].position)) {split=true;break;}
                }
                if(split) {
                    breakGlass(w,debris,panel.glass);
                    continue;
                }
            }
            if(panel.surface==Paint && frame->fractures) {
                // Split one edge of a stretched quad. Keep both triangles and curl
                // the released lip instead of punching a rectangular hole.
                auto before=panel.lips.size();
                for(size_t k=0;k<ix.size() && panel.original+panel.lips.size()+2<=v.size();k+=6) {
                    if(panel.split[k/6]) continue;
                    unsigned a=ix[k],b=ix[k+1],c=ix[k+2],d=ix[k+4];
                    auto strain=[&](unsigned u,unsigned w) {
                        auto r=panel.rest[u].position-panel.rest[w].position;
                        auto e=v[u].position-v[w].position;
                        return e.dot(e)/(r.dot(r)+.000004f);
                    };
                    float across=std::max(strain(a,b),strain(c,d));
                    float along=std::max(strain(a,c),strain(b,d));
                    if(std::max(across,along)<3.24f) continue;
                    auto duplicate=[&](unsigned src,unsigned opposite) {
                        unsigned dest=panel.original+panel.lips.size();
                        panel.lips.push_back({src,opposite});
                        panel.rest[dest]=panel.rest[src];
                        for(int j=0;j<6;j++) if(ix[k+j]==src) ix[k+j]=dest;
                    };
                    if(across>along) {duplicate(a,b);duplicate(c,d);}
                    else {duplicate(a,c);duplicate(b,d);}
                    panel.split[k/6]=true;
                    ++tears;
                }
                if(before!=panel.lips.size()) panel.mesh->updateIndices(ix);
                unsigned dest=panel.original;
                for(auto [src,opposite]:panel.lips) {
                    v[dest]=v[src];
                    auto edge=v[opposite].position-v[src].position;
                    v[dest].position=v[src].position+edge*.21f+panel.rest[src].normal*.012f;
                    ++dest;
                }
            }
            for(size_t k=0;k<ix.size();k+=3) {
                unsigned a=ix[k],b=ix[k+1],c=ix[k+2];
                auto n=(v[b].position-v[a].position).cross(v[c].position-v[a].position);
                if(n.dot(panel.rest[a].normal)<0) n=n*(-1.f);
                for(auto i:{a,b,c}) v[i].normal=v[i].normal+n;
            }
            for(size_t i=0;i<panel.original+panel.lips.size();i++) {
                auto n=v[i].normal;
                v[i].normal=n.dot(n)>1e-14f?n.unit():panel.rest[i].normal;
            }
            panel.mesh->updateVertices(v);
        }
    }
    void draw(Impl& city,Scene3D& s,Vec3 p) {
        auto& w=*city.moving.world;
        auto model=w.transform(id)*Matrix4::translation(0,-.65f,0);
        auto d=w.position(id)-p;
        if(d.dot(d)>96*96) return;
        unsigned motion=4000000+unsigned(id.value%1000000)*128;
        for(auto& panel:panels) {
            ++motion;
            if(panel.glass>=0 && broken[panel.glass]) continue;
            auto t=model;
            int k=panel.door;
            if(panel.part>=0 && trim[panel.part].body.value) {
                auto& a=trim[panel.part];
                auto c=a.center;
                t=w.transform(a.body)*Matrix4::translation(-c.x,-c.y,-c.z);
            } else if(k>=0 && doors[k].value) {
                auto c=doorCenter(k);
                t=w.transform(doors[k])*Matrix4::translation(-c.x,-c.y,-c.z);
            }
            s.objects.push_back({*panel.mesh,t,panel.surface==Paint?paint:city.mat[panel.surface],true});
            s.objects.back().motionId=motion;
        }
        auto& mesh=city.fleet[style]->mesh;
        auto wear=w.wear(id);
        for(int i=Wheels;i<Count;i++) if(mesh[i]) {
            int k=(i-Wheels)/4;
            auto t=tires[k].value?w.transform(tires[k])*Matrix4::rotationZ(90):w.wheel(id,k);
            if((i-Wheels)%4==0) {
                float flat=wear.deflation[k],radius=1-.088f/.327f*flat;
                t=t*Matrix4::scale(1+.085f*flat,radius,radius);
            }
            t=t*Matrix4::translation(k%2?-.858f:.858f,-.327f,k<2?1.41f:-1.41f);
            s.objects.push_back({*mesh[i],t,city.mat[i],true});
            s.objects.back().motionId=++motion;
        }
    }

};
