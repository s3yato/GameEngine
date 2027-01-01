#pragma once
#include <atlas/physics/PhysicsWorld.hpp>
#include <atlas/render/Rig.hpp>
#include <atlas/physics/BodyTrauma.hpp>
#include <unordered_map>
#include <atlas/Math/TwoBone.hpp>
#include <atlas/Math/DualQuaternion.hpp>

namespace atlas {
// Atlas humanoid skeleton. Save each animated bind-to-body offset once on release.
class Ragdoll {
    struct Bone { std::string name; BodyHandle id; Matrix4 offset; };
    struct Sample {Vec3 relative{},speed{};};
    std::unordered_map<std::string,Sample> samples;
    std::unordered_map<std::string,Matrix4> fallen;
    float rise=0;
    PhysicsWorld& world;
    std::vector<Bone> parts;
    static Vec3 point(const Matrix4& m,Vec3 p) {
        auto row=[&](int i){return m.at(i,0)*p.x+m.at(i,1)*p.y+m.at(i,2)*p.z+m.at(i,3);};
        return {row(0),row(1),row(2)};
    }
    static Matrix4 inverse(const Matrix4& m) {
        auto t=Matrix4::identity();
        for(int i=0;i<3;i++) for(int k=0;k<3;k++) t.at(i,k)=m.at(k,i);
        return t*Matrix4::translation(-m.at(0,3),-m.at(1,3),-m.at(2,3));
    }
public:
    enum class Posture { Back, Front, LeftSide, RightSide, Seated };
    static Posture classify(Vec3 worldUpLocal) {
        if(worldUpLocal.y>.67f) return Posture::Seated;
        if(std::abs(worldUpLocal.x)>std::abs(worldUpLocal.z))
            return worldUpLocal.x<0?Posture::LeftSide:Posture::RightSide;
        return worldUpLocal.z>0?Posture::Back:Posture::Front;
    }
    Posture posture() const {return down;}
    enum class Reflex { Passive, Balance, Brace, Caught };
private:
    Reflex state=Reflex::Passive;
    float age=0,plant=1,lead=1,recoveryRate=1;
    bool caught=false;
    Posture down=Posture::Front;
    Vec3 lateral{},direction{},lastCenter{};
    BodyHandle pelvis{},ribs{},hands[2]{},feet[2]{};
    float effort[2]{};
    struct Grip {
        BodyHandle body{};
        Vec3 local{},previous{};
        float nextSearch=0,held=0;
        bool locked=false;
    } grips[2];
    bool stumbled=false;
    float peakHold=0,previousFloor=0,guard=0;
    BodyHandle skull{};
    // Search for an exposed ledge, excluding our own entire skeleton.
    bool support(int i,float dt,float strength,float floor,Vec3 chest) {
        auto& g=grips[i];
        Vec3 hand=world.position(hands[i]);
        if(g.body.value && !world.contains(g.body)) g={};
        if(strength<.28f) {g={};return false;}
        if(!g.body.value && age>=g.nextSearch && age<.64f) {
            g.nextSearch=age+.045f;
            Vec3 out=lateral*(i?-1.f:1.f);
            for(int pass=0;pass<2 && !g.body.value;++pass)
            for(Vec3 axis:{direction,out,(direction+out*.8f)}) {
                if(axis.dot(axis)<.05f) continue;
                axis=axis.unit();
                Vec3 start=hand;
                start.y=std::max(floor+.51f,chest.y-.33f);
                if(pass) start.y=std::clamp(hand.y,floor+.26f,std::max(floor+.26f,chest.y+.12f));
                auto hit=world.ray(start,start+axis*.48f,pelvis);
                if(!hit) continue;
                if(world.motion(hit->body)==BodyMotion::Dynamic && world.massKg(hit->body)<.35f) continue;
                auto above=hit->point+axis*.026f+Vec3{0,.39f,0};
                auto top=world.ray(above,above-Vec3{0,.42f,0},pelvis);
                Vec3 target;
                if(top && top->body==hit->body && top->distance>=.005f)
                    target=top->point-axis*.053f+Vec3{0,.048f,0};
                else {
                    if(!pass) continue;
                    // Need clearance for fingers on both sides of a post. Reject walls.
                    Vec3 across{axis.z*.115f,0,-axis.x*.115f};
                    auto blocked=[&](Vec3 side) {
                        auto a=hit->point+side-axis*.08f;
                        return world.ray(a,a+axis*.22f,pelvis).has_value();
                    };
                    if(blocked(across) || blocked(across*(-1))) continue;
                    target=hit->point-axis*.055f;
                }
                auto d=target-chest;
                if(d.dot(d)>.73f*.73f) continue;
                g.body=hit->body;
                g.previous=target;
                g.local=point(inverse(world.transform(g.body)),target);
                break;
            }
        }
        if(!g.body.value) return false;
        Vec3 target=point(world.transform(g.body),g.local);
        Vec3 velocity=(target-g.previous)*(1/dt);
        g.previous=target;
        auto delta=target-hand;
        float gap=std::sqrt(delta.dot(delta));
        if(gap<.09f) g.locked=true;
        float limit=(g.locked?335.f:110.f)*strength;
        if(g.locked && world.motion(g.body)==BodyMotion::Dynamic)
            limit=std::min(limit,world.massKg(g.body)*32.f);
        auto force=delta*(g.locked?3850.f:640.f)+(velocity-world.velocity(hands[i]))*(g.locked?63.f:26.f);
        float load=std::sqrt(force.dot(force));
        if(gap>(g.locked?.165f:.53f) || velocity.dot(velocity)>36 ||
           (g.locked && load>limit*2.2f) || g.held>.58f*strength) {
            g={};g.nextSearch=age+.18f;
            return false;
        }
        auto impulse=force*(dt*std::min(1.f,limit/std::max(.01f,load)));
        world.impulse(hands[i],impulse);
        if(g.locked) {
            if(world.motion(g.body)==BodyMotion::Dynamic) world.impulse(g.body,impulse*(-1),target);
            g.held+=dt;
            peakHold=std::max(peakHold,g.held);
        } else world.impulse(ribs,impulse*(-1));
        effort[i]+=std::min(load,limit)*dt;
        return true;
    }
    static float smooth(float t) {
        t=std::clamp(t,0.f,1.f);
        return t*t*(3-2*t);
    }
public:
    float fingerCurl(bool left) const {
        return holding(left).value?smooth(grips[left?0:1].held/.07f):0.f;
    }
    float longestGrip() const {return peakHold;}
    BodyHandle holding(bool left) const {
        auto& g=grips[left?0:1];
        return g.locked && world.contains(g.body)?g.body:BodyHandle{};
    }
    bool tripped() const {return stumbled;}
    void trip(bool left,Vec3 velocity) {
        if(!active()) return;
        stumbled=true;
        lead=left?-1.f:1.f;
        world.impulse(feet[left?0:1],velocity*(-2.3f));
        world.impulse(ribs,velocity*3.2f);
    }
    Reflex reflex() const {return state;}
    float handEffort(bool left) const {return effort[left?0:1];}
    float recoveryWeight() const {return smooth(rise);}
    Vec3 recoveryCenter() const {return lastCenter;}
    float supportSide() const {return plant;}
    // Called before each fixed physics tick. Targets are relative to moving
    // body parts, never a world-space anchor that could suspend the character.
    void drive(float dt,const BodyTrauma& injury,float floor) {
        if(!active() || !(dt>0)) return;
        // A new drop during a tumble renews protection without restarting balance.
        if(age>0 && previousFloor-floor>.105f && world.velocity(pelvis).dot(world.velocity(pelvis))>1.f) {
            guard=.32f;
            state=Reflex::Brace;
        }
        previousFloor=floor;
        guard=std::max(0.f,guard-dt);
        if(state==Reflex::Passive) return;
        if(state==Reflex::Caught) {
            if(injury.canStand() && center().y>floor+.72f) return;
            state=Reflex::Brace;
        }
        age+=dt;
        Vec3 hip=world.position(pelvis),chest=world.position(ribs);
        Vec3 base=(world.position(feet[0])+world.position(feet[1]))*.5f;
        Vec3 speed=world.velocity(ribs);
        Vec3 drift=chest-base+speed*.16f;
        drift.y=0;
        float reach=std::sqrt(drift.dot(drift));
        if(!guard && (age>.88f || chest.y<floor+.24f)) {grips[0]=grips[1]={};state=Reflex::Passive;return;}
        if(reach>.025f) direction=drift*(1/reach);
        auto bearsWeight=[&](int i) {
            auto id=holding(i==0);
            return id.value && (world.motion(id)!=BodyMotion::Dynamic || world.massKg(id)>=18);
        };
        bool supported=bearsWeight(0) || bearsWeight(1);
        if(supported && injury.canStand() && reach<.53f && hip.y>floor+.64f)
            state=Reflex::Balance;
        else if(state==Reflex::Balance && (reach>.39f || hip.y<floor+.71f ||
            !injury.canStand() || age>.38f)) state=Reflex::Brace;
        bool planted=(bearsWeight(0) && grips[0].held>.09f) || (bearsWeight(1) && grips[1].held>.09f);
        // With a planted hand the line from feet to palm also supports the body.
        // Project the predicted centre of mass onto that segment.
        float error=reach;
        if(planted) {
            Vec3 com=hip*.64f+chest*.36f+world.velocity(pelvis)*.1f-base;
            com.y=0;
            for(int i=0;i<2;++i) if(bearsWeight(i) && grips[i].held>.09f) {
                Vec3 edge=grips[i].previous-base;
                edge.y=0;
                Vec3 residual=com-edge*std::clamp(com.dot(edge)/std::max(.001f,edge.dot(edge)),0.f,.85f);
                error=std::min(error,std::sqrt(residual.dot(residual)));
            }
        }
        if(state==Reflex::Balance && age>.19f && (!supported || planted) &&
           error<.22f && hip.y>floor+.8f && chest.y-hip.y>(planted?.21f:.29f) &&
           base.y<floor+(planted?.24f:.17f) && speed.dot(speed)<2.25f) {
            state=Reflex::Caught;
            return;
        }
        auto pull=[&](BodyHandle part,BodyHandle from,Vec3 offset,float gain,float damping,float limit) {
            auto error=world.position(from)+offset-world.position(part);
            auto relative=world.velocity(part)-world.velocity(from);
            auto force=error*gain-relative*damping;
            float strength=std::sqrt(force.dot(force));
            auto impulse=force*(dt*std::min(1.f,limit/std::max(.001f,strength)));
            world.impulse(part,impulse);
            world.impulse(from,impulse*(-1));
            return std::min(strength,limit);
        };
        bool balance=state==Reflex::Balance;
        if(balance) pull(ribs,pelvis,{0,.385f,0},1300,95,260);
        if(supported && balance) {
            // Transfer weight towards the planted palm through the shoulder.
            for(int i=0;i<2;++i) if(bearsWeight(i))
                pull(ribs,hands[i],lateral*(i?.33f:-.33f)+Vec3{0,.17f,0},580,49,135*smooth(grips[i].held/.15f));
        }
        for(int i=0;i<2;++i) {
            float side=i?-1.f:1.f;
            float grip=1-.86f*injury.severity(i?Region::RightArm:Region::LeftArm);
            if(balance) {
                float leg=1-.8f*injury.severity(i?Region::RightLeg:Region::LeftLeg);
                float step=side==lead?std::sin(3.141593f*std::min(1.f,age/.25f)):0;
                Vec3 target=lateral*(side*.13f)+direction*(step*.24f);
                target.y=-.91f+(stumbled?.215f:.1f)*step;
                if(stumbled && side!=lead) target=target-direction*(.17f*(1-smooth(age/.23f)));
                pull(feet[i],pelvis,target,4100,140,590*leg);
            }
            Vec3 offset=lateral*(side*(balance?.52f:.285f))+direction*(balance?-.12f:.42f);
            offset.y=balance?-.23f:std::clamp(floor+.065f-chest.y,-.47f,-.08f);
            float strength=grip*(1-.65f*injury.severity(Region::Head));
            if(guard>0) {
                Vec3 shield=world.position(skull)-chest+lateral*(side*.18f)+direction*.105f;
                float mix=smooth(guard/.14f);
                offset=offset*(1-mix)+shield*mix;
            }
            if(support(i,dt,strength,floor,chest)) continue;
            float force=pull(hands[i],ribs,offset,320*strength,23*strength,92*strength);
            effort[i]+=force*dt;
        }
    }
    // First gather the legs under the torso, then push off the stronger side.
    void poseRecovery(const Rig& rig,Pose& pose,Matrix4& model,const BodyTrauma& injury,
                      const std::function<float(float,float)>& terrain={}) const {
        if(!recovering() || caught) return;
        using M=Matrix4;
        float t=1-rise;
        float weight=1-smooth((t-.75f)/.25f);
        float tuck=1-smooth((t-.42f)/.51f);
        float gather=1-smooth((t-.23f)/.34f);
        bool back=down==Posture::Back || down==Posture::Seated;
        float roll=down==Posture::LeftSide?1.f:down==Posture::RightSide?-1.f:0.f;
        float drop=.62f*tuck+(back?.096f:.04f)*gather;
        model.at(1,3)-=drop;
        for(int r:{0,2}) model.at(r,3)+=model.at(r,0)*plant*.085f*tuck;
        auto conform=[&](Vec3& goal) {
            if(!terrain) return;
            auto p=point(model,goal);
            // Average over the contact patch as a limb crosses a tread edge.
            float y=0;
            for(float d:{-.06f,0.f,.06f})
                for(float e:{-.06f,0.f,.06f}) y+=terrain(p.x+d,p.z+e);
            goal.y+=std::clamp(y/9-(model.at(1,3)+drop),-.31f,.31f)*tuck;
        };
        auto& j=pose.joints;
        auto set=[&](std::string key,M goal){
            auto& current=j.at(key);
            DualQuaternion a,b,c;
            if(!a.setRigid(current) || !b.setRigid(goal)) return;
            c.add(a,1-weight,a);c.add(b,weight,a);c.normalize();
            for(int i=0;i<3;i++) {
                Vec3 v=c.rotate({float(i==0),float(i==1),float(i==2)});
                current.at(0,i)=v.x;current.at(1,i)=v.y;current.at(2,i)=v.z;
            }
        };
        set("Hips",M::identity());
        // Sit up from the back, roll over the lower elbow from the side,
        // or push away from the ground before bringing a knee forward.
        set("Spine",M::rotationX(44*tuck+(back?-56.f:13.f)*gather)*M::rotationZ(-plant*11*tuck-roll*34*gather));
        set("Spine1",M::rotationX(22*tuck));
        set("Spine2",M::rotationY(-plant*12*tuck+(roll*32-plant*(back?20:0))*gather));
        set("Neck",M::rotationX(-24*tuck));
        auto torso=M::identity();
        for(auto key:{"Spine","Spine1","Spine2"}) {
            auto p=rig.bindPosition(key);
            torso=torso*M::translation(p.x,p.y,p.z)*j.at(key)*M::translation(-p.x,-p.y,-p.z);
        }
        for(float sign:{-1.f,1.f}) {
            std::string side=sign>0?"Left":"Right";
            Vec3 hip=rig.bindPosition(side+"UpLeg"),knee=rig.bindPosition(side+"Leg"),ankle=rig.bindPosition(side+"Foot");
            Vec3 foot{sign*.147f-plant*.085f*tuck,.087f+drop,(sign==plant?.24f:-.31f)*tuck};
            if(back) foot.z+=(sign==plant?.12f:.77f)*gather;
            else if(sign!=plant) foot.z-=.18f*gather;
            conform(foot);
            auto legs=TwoBone::solve(hip,knee-hip,ankle-knee,foot,{sign*.31f,.1f,1},6,147);
            set(side+"UpLeg",legs.upper);
            set(side+"Leg",inverseRotation(legs.upper)*legs.lower);
            set(side+"Foot",inverseRotation(legs.lower));
            set(side+"Shoulder",M::identity());
            Vec3 shoulder=rig.bindPosition(side+"Arm"),elbow=rig.bindPosition(side+"ForeArm"),wrist=rig.bindPosition(side+"Hand");
            auto root=point(torso,shoulder);
            float effort=(1-injury.severity(sign>0?Region::LeftArm:Region::RightArm))*tuck;
            Vec3 palm{sign*.39f,.075f+drop,.61f};
            if(back) palm.z-=(sign==plant?.92f:.53f)*gather;
            palm.x+=roll*.15f*gather;
            conform(palm);
            Vec3 hand=palm*effort+(root+Vec3{sign*.12f,-.48f,.17f})*(1-effort);
            auto arms=TwoBone::solve(root,elbow-shoulder,wrist-elbow,hand,{sign*.73f,-.4f,-1},12,132);
            set(side+"Arm",inverseRotation(torso)*arms.upper);
            set(side+"ForeArm",inverseRotation(arms.upper)*arms.lower);
            set(side+"Hand",M::rotationX(-48*effort));
        }
    }
    explicit Ragdoll(PhysicsWorld& w):world(w) {}
    Ragdoll(const Ragdoll&)=delete;
    ~Ragdoll(){clear();}
    bool active() const {return !parts.empty();}
    float selfPenetration() const {return active()?world.selfPenetration(parts.front().id):0.f;}
    Vec3 center() const {return world.position(parts.front().id);}
    size_t size() const {return parts.size();}
    // Store animation velocities relative to the root, so running is counted once.
    void sample(const Rig& rig,const Matrix4& model,float dt) {
        if(active()) return;
        for(auto name:{"Hips","Spine","Spine2","Head","LeftUpLeg","LeftLeg","LeftFoot",
                       "RightUpLeg","RightLeg","RightFoot","LeftArm","LeftForeArm","LeftHand",
                       "RightArm","RightForeArm","RightHand"}) {
            auto pos=point(model*rig.attachment(name),rig.bindPosition(name))-point(model,{});
            auto [it,first]=samples.try_emplace(name);
            auto& prev=it->second;
            auto speed=!first && dt>.001f && dt<.12f?(pos-prev.relative)*(1/dt):Vec3{};
            prev={pos,speed*std::min(1.f,6.f/std::sqrt(std::max(.001f,speed.dot(speed))))};
        }
    }
    void impacts(BodyTrauma& trauma) const {
        std::array<float,7> peak{};
        auto bone=[&](BodyHandle h) -> const Bone* {
            for(auto& b:parts) if(b.id==h) return &b;
            return nullptr;
        };
        for(auto& hit:world.impacts()) {
            auto a=bone(hit.a),b=bone(hit.b);
            if(bool(a)==bool(b)) continue;
            auto& energy=peak[size_t(bodyRegion((a?a:b)->name))];
            energy=std::max(energy,hit.energy);
        }
        for(size_t i=0;i<peak.size();i++) if(peak[i]) trauma.hit(Region(i),peak[i]);
    }
    bool recovering() const {return rise>0;}
    void recover(const BodyTrauma& injury=BodyTrauma{}) {
        if(!active()) return;
        std::unordered_map<std::string,Matrix4> snapshot;
        for(auto& part:parts) snapshot[part.name]=world.transform(part.id)*part.offset;
        lastCenter=center();
        bool saved=state==Reflex::Caught;
        auto& chest=snapshot.at("Spine2");
        down=classify({chest.at(1,0),chest.at(1,1),chest.at(1,2)});
        auto cost=[&](bool left) {
            return injury.severity(left?Region::LeftLeg:Region::RightLeg)
                +.55f*injury.severity(left?Region::LeftArm:Region::RightArm);
        };
        plant=cost(true)<=cost(false)?1.f:-1.f;
        if(std::abs(cost(true)-cost(false))<.08f && down==Posture::RightSide) plant=-1;
        float pace=down==Posture::Back?.66f:down==Posture::Seated?.94f:.78f;
        recoveryRate=saved?4.5f:pace/(1+.24f*injury.severity(Region::Abdomen)+.38f*std::min(cost(true),cost(false))+.35f*injury.severity(Region::Chest));
        clear();
        caught=saved;
        fallen=std::move(snapshot);
        rise=1;
    }
    void advanceRecovery(float dt,float mobility) {
        rise=std::max(0.f,rise-dt*recoveryRate*(.55f+.45f*mobility));
        if(!rise) fallen.clear();
    }
    void clear() {
        state=Reflex::Passive;
        grips[0]=grips[1]={};
        stumbled=false;
        rise=0;
        fallen.clear();
        for(auto& p:parts) if(world.contains(p.id)) world.remove(p.id);
        parts.clear();
    }
    void release(const Rig& rig,const Matrix4& model,Vec3 velocity,Vec3 impulse,std::optional<Vec3> contact={}) {
        clear();
        auto at=[&](std::string bone){return point(model*rig.attachment(bone),rig.bindPosition(bone));};
        BodyHandle struck{};
        Vec3 surface{};
        float best=1e9f;
        auto add=[&](std::string name,Vec3 a,Vec3 b,float r,float mass) {
            // Overlap the end caps across the joint, covering the elbow and
            // knee when folded. Direct neighbours are filtered by the joint.
            auto cap=(b-a).unit()*(r*.54f);
            auto id=world.limb(a-cap,b+cap,r,mass,velocity+samples[name].speed,active()?parts.front().id:BodyHandle{});
            if(contact) {
                auto axis=b-a;
                auto q=a+axis*std::clamp((*contact-a).dot(axis)/axis.dot(axis),0.f,1.f);
                auto delta=*contact-q;
                float distance=std::sqrt(delta.dot(delta));
                if(distance-r<best) {
                    best=distance-r;
                    struck=id;
                    surface=q+delta*(r/std::max(.0001f,distance));
                }
            }
            parts.push_back({name,id,inverse(world.transform(id))*model*rig.attachment(name)});
            return id;
        };
        Vec3 up{0,1,0},right{model.at(0,0),model.at(1,0),model.at(2,0)};
        auto hips=add("Hips",at("Hips")-up*.085f,at("Spine"),.125f,13);
        auto lumbar=add("Spine",at("Spine"),at("Spine2"),.119f,9);
        auto trunk=add("Spine2",at("Spine2"),at("Neck"),.146f,14);
        world.joint(hips,lumbar,at("Spine"),up,21,15,16);
        world.joint(lumbar,trunk,at("Spine2"),up,18,19,15);
        auto head=add("Head",at("Neck"),at("Head")+up*.145f,.116f,5);
        world.joint(trunk,head,at("Neck"),up,40,48,30);
        for(std::string side:{"Left","Right"}) {
            auto hip=at(side+"UpLeg"),knee=at(side+"Leg"),ankle=at(side+"Foot");
            auto thigh=add(side+"UpLeg",hip,knee,.092f,7.5f);
            auto shin=add(side+"Leg",knee,ankle,.071f,4);
            world.joint(hips,thigh,hip,knee-hip,70,30,55);
            auto bend=[](Vec3 a,Vec3 b) {
                return 57.29578f*std::acos(std::clamp(a.unit().dot(b.unit()),-1.f,1.f));
            };
            float flex=std::min(112.f,bend(knee-hip,ankle-knee));
            world.hinge(thigh,shin,knee,right,-4-flex,120-flex);
            auto footPose=model*rig.attachment(side+"Foot");
            Vec3 toe{footPose.at(0,2),footPose.at(1,2),footPose.at(2,2)};
            auto foot=add(side+"Foot",ankle-toe*.058f,ankle+toe*.174f,.051f,1);
            world.joint(shin,foot,ankle,toe,26,15,20);
            auto shoulder=at(side+"Arm"),elbow=at(side+"ForeArm"),wrist=at(side+"Hand");
            auto arm=add(side+"Arm",shoulder,elbow,.065f,2.4f);
            auto fore=add(side+"ForeArm",elbow,wrist,.054f,1.35f);
            auto hand=add(side+"Hand",wrist,wrist+(wrist-elbow)*.54f,.049f,.45f);
            world.joint(fore,hand,wrist,wrist-elbow,35,28,30);
            world.joint(trunk,arm,shoulder,elbow-shoulder,95,52,80);
            float curl=std::min(120.f,bend(elbow-shoulder,wrist-elbow));
            world.hinge(arm,fore,elbow,right,-128+curl,6+curl);
        }
        pelvis=hips;ribs=trunk;skull=head;guard=0;
        lateral=right;
        direction=impulse+velocity*45;
        direction.y=0;
        direction=direction.dot(direction)>.001f?direction.unit():Vec3{0,0,1};
        lead=direction.dot(lateral)>0?1.f:-1.f;
        for(auto& part:parts) {
            int k=part.name.starts_with("Left")?0:1;
            if(part.name.ends_with("Hand")) hands[k]=part.id;
            if(part.name.ends_with("Foot")) feet[k]=part.id;
        }
        peakHold=0;
        age=effort[0]=effort[1]=0;
        state=Reflex::Balance;
        samples.clear();
        if(struck.value) {
            // Spread the remainder through the pelvis and spine to bound small limb speed.
            float fraction=struck==hips || struck==trunk?.55f:.11f;
            fraction=std::min(fraction,world.massKg(struck)*8.f/std::sqrt(std::max(.01f,impulse.dot(impulse))));
            world.impulse(struck,impulse*fraction,surface);
            world.impulse(hips,impulse*((1-fraction)*.57f));
            world.impulse(trunk,impulse*((1-fraction)*.43f));
        } else world.impulse(trunk,impulse,at("Neck"));
    }
    void apply(Pose& pose,const Matrix4& model) const {
        auto local=inverse(model);
        if(recovering()) {
            pose.physicsWeight=caught?smooth(rise):1-smooth((1-rise)/.46f);
            for(auto& [name,transform]:fallen) pose.physicsPose[name]=local*transform;
            return;
        }
        for(auto& part:parts) pose.physicsPose[part.name]=local*world.transform(part.id)*part.offset;
        for(auto name:{"Spine1","Neck","LeftShoulder","RightShoulder"})
            pose.joints[name]=Matrix4::identity();
    }
};
}
