#include <atlas/physics/StreetProps.hpp>
#include <atlas/physics/Ragdoll.hpp>
#include <atlas/animation/VehicleEntry.hpp>
#include <atlas/Application.hpp>
#include <atlas/render/Rig.hpp>
#include "Capture.hpp"
#include "City.hpp"
#include "HikingBoot.hpp"
#include "../Assets/Motion/Motion.hpp"
#include <atlas/animation/Stride.hpp>
#include <atlas/animation/FieldOutfit.hpp>
#include <atlas/animation/LimbClothing.hpp>
using namespace trail;
#include <iostream>
#include <cctype>
#include <random>
#include <string_view>

using namespace atlas;
using M=Matrix4;
constexpr float deg=180/std::numbers::pi_v<float>;
struct Actor {
    size_t bodyCount=0,suitCount=0,eyeCount=0;
    std::vector<std::string> underlayer;
    FieldOutfit vest;
    LimbClothing clothing;
    HikingBoot shoe[2];
    Stride gait;
    Rig rig{PLAYER_MODEL};
    Vec3 pos{},velocity{};
    float yaw=0,phase=.242f,clock=0,smile=0,anger=0;
    Actor(const Forest* f,const City* c):forest(f),city(c) {
        auto region=[](std::string joint,Vec3) {
            if(joint.find("Hand")!=std::string::npos && std::isdigit(joint.back())) joint.pop_back();
            if(joint.find("Orbicularis")!=std::string::npos || joint=="Jaw") return std::string("Head");
            return joint;
        };
        auto body=rig.partition("base",region);
        rig.bindFaceSurface("base/Head");
        rig.bindFaceSurface("base/Neck");
        auto suit=rig.partition("female_casualsuit01",region);
        auto eyes=rig.partition("high-poly",[](const std::string&,Vec3 p) {
            return p.x>0?"LeftEye":"RightEye";
        });
        // The fitted suit covers complete anatomical regions. Cull only
        // their draw calls, keeping the skinned mesh available for refits.
        underlayer=rig.partition("Underlayer",region);
        for(auto& name:underlayer) rig.setVisible(name,false);
        rig.material("Underlayer").skin=.56f;
        bodyCount=body.size();
        suitCount=suit.size();
        eyeCount=eyes.size();
        auto& skin=rig.material("base");
        skin.skin=.76f; skin.weathering=.012f; skin.roughness=.52f; skin.normalScale=.56f;
        auto& hair=rig.material("Waves");
        hair.normalScale=.38f; hair.color={.54f,.43f,.36f}; hair.alphaCutoff=.22f; hair.hair=1; hair.roughness=.81f;
        for(auto name:{"Silk0","Silk1","Silk2","Silk3","Silk4"}) {
            auto& fiber=rig.material(name);
            rig.configureFibers(name);
            fiber.hair=1; fiber.color={.132f,.052f,.023f}; fiber.roughness=.64f;
        }
        rig.configureLocks("Silk3",44,12);
        auto& eye=rig.material("high-poly");
        eye.alphaCutoff=.25f; eye.cornea=.76f; eye.roughness=.34f; eye.color={.72f,.68f,.62f};
        rig.material("mind_eyebrows_02").color={.032f,.018f,.012f};
        rig.material("mind_eyelashes_02").color={.083f,.047f,.035f};
        for(auto mesh:{"mind_eyebrows_02","mind_eyelashes_02"}) {
            auto& fiber=rig.material(mesh);
            fiber.matteFiber=true;
            fiber.roughness=.92f;
        }
        rig.material("teeth_base").color={.085f,.078f,.069f};
        rig.material("teeth_base").roughness=.91f;
        auto& clothes=rig.material("female_casualsuit01");
        rig.setVisible("Sleeves",false);
        rig.preserveVolume("female_casualsuit01",.78f);
        rig.preserveVolume("base",.72f);
        rig.preserveVolume("Underlayer",.72f);
        clothing.init(rig,"female_casualsuit01");
        clothes.roughness=.84f; clothes.cloth=.35f; clothes.saturation=.12f; clothes.color={1.04f,1.32f,1.09f};
    }

    struct Spring {
        float value=0,rate=0;
        float update(float target,float frequency,float damping,float h) {
            rate+=h*((target-value)*frequency*frequency-damping*rate);
            value+=rate*h;
            return value;
        }
    };
    Spring sway[3],trail[3],lean,bank,look;
    float effort=0,wetness=1,lastDraw=0;
    Spring attention,eyeTurn,nod,eyePitch,grade;
    float portraitAngle=0,portraitElevation=0,focus=0;
    float cheekRaise=0,leftSmile=0,rightSmile=0;
    Vec3 clothForce{};
    bool planted[2]{true,true};
    void secondary(float h,Vec3 acceleration,float turn,float speed,float time) {
        Vec3 front{sinf(yaw),0,cosf(yaw)},side{front.z,0,-front.x};
        float wind=1.8f*sinf(time*1.73f)+.72f*sinf(time*4.8f);
        float forward=acceleration.dot(front),lateral=acceleration.dot(side);
        effort+=(std::min(speed/3.8f,1.f)-effort)*(1-expf(-h*(speed>2?2.f:.6f)));
        lean.update(std::clamp(.46f*forward+compression*54,-6.f,10.f),14,19,h);
        look.update(std::clamp(turn*2.7f,-28.f,28.f),21,31,h);
        bank.update(std::clamp(-lateral*.72f,-13.f,13.f),11,15,h);
        Vec3 force=Vec3{wind-lateral*.52f,compression*45,-speed*1.4f-forward*.38f};
        clothForce=clothForce+(force-clothForce)*(1-expf(-h*12));
        float angle=std::clamp(-lateral*.93f+turn*1.9f+wind*2+sinf(phase*6.283f)*speed*2,-25.f,25.f);
        float lag=std::clamp(speed*3+forward*.47f+speed*2*sinf(phase*12.566f)+compression*100,-3.f,26.f);
        for(int i=0;i<3;i++) {
            float freq=18-2*i;
            angle=sway[i].update(angle,freq,11+wetness*6,h)*.69f;
            lag=trail[i].update(lag,freq,13+wetness*6,h)*.64f;
        }
    }
    const Forest* forest;
    const City* city;
    float ground(float x,float z) const {return city?City::ground(x,z):trail::ground(x,z);}

    float vertical=0,air=0,compression=0,compressionRate=0;
    bool jumpingLeft=true;
    bool grounded=true;
    void move(Vec3 desired,float dt,float happy,float stern,bool jump=false) {
        float blend=1-expf(-dt*12);
        if(jump && grounded) {
            jumpingLeft=phase<.24f || phase>.74f;
            vertical=4.36f;
            grounded=false;
        }
        for(float remaining=dt;remaining>0;) {
            float h=std::min(remaining,1.f/120);
            remaining-=h;
            Vec3 previous=velocity;
            float heading=yaw;
            Vec3 drive=desired;
            if(grounded && desired.dot(desired)>.01f) {
                // Brake before a reversal. Turn the torso toward the new
                // input before allowing a full stride in that direction.
                float turn=atan2f(desired.x,desired.z)-yaw;
                turn=atan2f(sinf(turn),cosf(turn));
                yaw+=std::clamp(turn*(1-expf(-h*17)),-h*9.f,h*9.f);
                drive=drive*(.08f+.92f*Stride::smooth((2.12f-fabsf(turn))/1.32f));
            }
            velocity=velocity+(drive-velocity)*(1-expf(-h*(grounded?11.f:1.75f)));
            Vec3 start=pos;
            pos=pos+velocity*h;
            for(int pass=0;pass<2;pass++) {
                if(forest) for(auto& obj:forest->solid) {
                    if(pos.y>obj.root.y+obj.height) continue;
                    auto d=pos-obj.root; d.y=0;
                    float r=obj.radius+.28f;
                    if(d.dot(d)>=r*r) continue;
                    auto normal=d.dot(d)<1e-10f?Vec3{1,0,0}:d.unit();
                    pos=pos+normal*(r-sqrtf(d.dot(d)));
                    velocity=velocity-normal*std::min(0.f,velocity.dot(normal));
                }
                if(city) city->collide(pos,velocity);
                else for(auto axis:{&Vec3::x,&Vec3::z}) {
                    if(fabsf(pos.*axis)>39) {
                        pos.*axis=copysignf(39,pos.*axis);
                        velocity.*axis=0;
                    }
                }
            }
            float floor=ground(pos.x,pos.z);
            vertical-=9.81f*h;
            pos.y+=vertical*h;
            if(grounded || pos.y<=floor) {
                if(!grounded) {
                    compressionRate=std::min(3.9f,-vertical*.78f);
                    phase=jumpingLeft?0.f:.5f;
                }
                grounded=true; vertical=0; pos.y=floor;
            }
            // The hips continue down briefly after impact while the
            // supporting leg absorbs the impulse. Critically damp the return.
            compressionRate-=h*(256*compression+32*compressionRate);
            compression+=h*compressionRate;
            float clearance=std::max(0.f,pos.y-floor);
            air=grounded?0.f:Stride::smooth(clearance/(vertical>0?.51f:.72f));
            float speed=sqrtf(velocity.dot(velocity));
            if(speed>.08f && !grounded) {
                float turn=atan2f(velocity.x,velocity.z)-yaw;
                yaw+=atan2f(sinf(turn),cosf(turn))*(1-expf(-h*16));
            }
            if(speed<.015f && grounded) phase=.242f;
            secondary(h,(velocity-previous)*(1/h),(yaw-heading)/h,speed,clock+dt-remaining);
            float stride=Stride::lengthAt(std::clamp((speed-1.48f)/2.32f,0.f,1.f));
            if(!grounded && vertical<0) {
                // Rejoin the correct half-cycle just before heel strike.
                float remaining=2*clearance/(sqrtf(vertical*vertical+19.62f*clearance)-vertical);
                phase=(jumpingLeft?1.f:.5f)-std::min(.24f,remaining*speed/stride);
                if(phase==1.f) phase=0;
            } else phase=fmodf(phase+hypotf(pos.x-start.x,pos.z-start.z)*(1-air)/stride,1.f);
        }
        clock+=dt;
        // Offset the two mouth corners and let the cheeks relax last.
        auto approach=[dt](float& channel,float target,float attack,float release) {
            channel+=(target-channel)*(1-expf(-dt*(target>channel?attack:release)));
        };
        approach(leftSmile,happy,10.f,7.2f);
        approach(rightSmile,happy,7.f,8.5f);
        smile=.5f*(leftSmile+rightSmile);
        approach(cheekRaise,smile,6.8f,4.3f);
        anger+=(stern-anger)*blend;
    }

    M lastModel=M::identity();
    void draw(Scene3D& s,const Ragdoll& rag,const VehicleEntry* seat) {
        float speed=sqrtf(velocity.dot(velocity));
        float walk=std::min(1.f,speed/1.48f), run=std::clamp((speed-1.48f)/2.32f,0.f,1.f);
        float cycle=6.283185f*phase;
        float step=cosf(cycle+.16f+run*.41f)*walk*(1-air);
        float breath=sinf(clock*2.35f)+effort*.75f*sinf(clock*4.7f);
        Vec3 front{sinf(yaw),0,cosf(yaw)},left{front.z,0,-front.x};
        float shift=.022f*walk*(1-air)*sinf(cycle)*(.95f-.48f*run)+.006f*(1-walk)*sinf(clock*1.1f);
        shift+=.031f*gait.turnStep*sinf(cycle);
        Vec3 center=pos+left*shift;
        M model=M::translation(center.x,0,center.z)*M::rotationY(yaw*deg);
        Pose pose;
        pose.dt=clock-lastDraw; lastDraw=clock;
        pose.clothForce=clothForce;
        pose.wetness=wetness;
        // Eye saccades precede the slower head turn toward the camera.
        for(float left=std::min(.15f,pose.dt);left>0;) {
            float h=std::min(left,1.f/120);
            float target=portraitAngle*(1-walk);
            attention.update(target*.43f,9,15,h);
            Vec3 ahead=pos+front*.48f,behind=pos-front*.48f;
            float slope=atan2f(ground(ahead.x,ahead.z)-ground(behind.x,behind.z),.96f);
            grade.update(std::clamp(slope*deg*.34f,-4.f,7.f)*walk*(1-air),10,18,h);
            float tilt=-portraitElevation*(1-walk);
            nod.update(.41f*tilt,8,14,h);
            eyePitch.update(std::clamp(tilt-nod.value,-9.f,9.f),37,56,h);
            eyeTurn.update(std::clamp(target-attention.value,-14.f,14.f),39,58,h);
            left-=h;
        }
        auto& j=pose.joints;
        auto clip=Motion::blend(phase,run);
        float weight=walk*(1-air);
        j["Hips"]=M::rotationY(clip[0]*weight)*M::rotationZ(clip[1]*weight*.64f);
        float twist=(clip[2]-clip[0])*weight;
        float bend=1+clip[3]*weight*.78f+.65f*breath+lean.value+grade.value;
        float roll=bank.value+weight*(clip[14]-clip[1]*.64f)*.76f;
        auto spine=[&](float t,float b,float r) {
            return M::rotationY(t*twist)*M::rotationX(b*bend)*M::rotationZ(r*roll);
        };
        j["Spine"]=spine(.23f,.46f,.48f);
        j["Spine1"]=spine(.36f,.34f,.32f)*M::rotationX(.38f*breath);
        j["Spine2"]=spine(.41f,.20f,.2f)*M::rotationX(-1.18f*breath)*M::rotationY(look.value*.22f+3*weight*sinf(cycle+.52f));
        j["Neck"]=M::rotationX(-run*7-.72f*lean.value-.69f*grade.value)*M::rotationZ(-.64f*bank.value);
        j["Head"]=M::rotationY(attention.value+look.value*.78f-6*step+4*sinf(clock*1.1f)-bank.value*.58f)*M::rotationX(nod.value+clip[15]*weight*.57f-1.5f*breath+wetness*2);
        for(int i=1;i<=3;i++)
            j["Ponytail"+std::to_string(i)]=M::rotationZ(sway[i-1].value*.63f)*M::rotationX(trail[i-1].value*.48f);
        auto& e=pose.expressions;
        // Eyelids close faster than they reopen. Offset the double blink
        // from the breathing cycle and brace before touchdown.
        auto lid=[](float t) {
            float a=std::clamp(1-std::abs(t)*(t<0?14.f:7.f),0.f,1.f);
            return a*a*(3-2*a);
        };
        float beat=fmodf(clock,10.7f);
        float blink=std::max({lid(beat-2.15f),lid(beat-5.64f),.61f*lid(beat-5.93f),lid(beat-9.16f)});
        float brace=std::min(1.f,air*std::clamp(-vertical*.28f,0.f,1.f)+compression*8);
        float gaze=.12f*tanhf(6*sinf(clock*1.73f))-.012f*bank.value;
        for(float side:{1.f,-1.f}) {
            std::string name=side>0?"Left":"Right";
            float jumpReach=air*Stride::smooth((vertical+4.25f)/6.f);
            float swing=side*step+jumpReach*(side*(jumpingLeft?.92f:-.92f)-.48f);
            int k=side>0?4:9;
            j[name+"Shoulder"]=M::rotationY(side*(4.2f*swing+brace*7))
                *M::rotationZ(side*(1.15f*breath+1.6f*run*(1-air)*cosf(2*cycle-.4f)));
            j[name+"Arm"]=M::rotationX(std::lerp((19+run*14)*swing+3+run*8,clip[k+3]*.96f+3+run*9,weight*.83f))
                *M::rotationZ(-side*(34-6*run-air*18+brace*6)+clip[side>0?16:17]*weight*.38f);
            // The elbow in bind space is flexed 43 degrees in an oblique
            // plane. Undo its roll before applying the measured flexion.
            float bend=std::lerp(13+6*walk+64*run-7*run*swing+brace*12+12*jumpReach,
                                 std::clamp(clip[k+4]*.86f,10.f,101.f),weight*.9f);
            j[name+"ForeArm"]=M::rotationZ(side*(39-5*run))*M::rotationY(-side*(2+3*run))
                *M::rotationX(43-bend)*M::rotationZ(-side*44);
            j[name+"Hand"]=M::rotationX(3+side*5*weight*sinf(cycle-.69f)+2*breath+brace*12)
                *M::rotationY(-side*(7+run*4+3*swing));
            // Curl toward the palm, gradually tightening the grip at speed.
            int digit=0;
            for(auto finger:{"Index","Middle","Ring","Pinky"}) {
                float grip=13+digit*2.7f+run*22+2*sinf(clock*1.8f+digit*.54f);
                // Adduct the outer fingers toward the middle ray at
                // the knuckles only. The other hinges flex in the palm plane.
                float adduction=(digit-1.32f)*(4.7f+1.6f*run);
                for(int i=1;i<=3;i++) {
                    float curl=grip*(i==2?1.46f:i==1?.92f:.72f);
                    j[name+"Hand"+finger+std::to_string(i)]=M::rotationX(.38f*curl-(i==1?adduction*.76f:0.f))
                        *M::rotationY(-side*(.41f*curl+(i==1?adduction*.65f:0.f)))*M::rotationZ(-side*.8f*curl);
                }
                digit++;
            }
            j[name+"HandThumb1"]=M::rotationX(12+run*17)*M::rotationY(side*9);
            j[name+"HandThumb2"]=M::rotationX(8+run*12);
            j[name+"HandThumb3"]=M::rotationX(5+run*9+2*breath);
            float x=.0322f*side;
            float scan=2.1f*tanhf(9*sinf(clock*.93f))+.38f*look.value+eyeTurn.value;
            // Each eye has a separate line of sight to the near camera.
            float convergence=std::lerp(.72f,3.06f,focus);
            float glance=std::tanh(7.f*(sinf(1.71f*clock)-.68f));
            pose.sectionTransforms["high-poly/"+name+"Eye"]=
                M::translation(x,1.651f,.13f-.0018f*blink*blink)*M::rotationY(gaze*15+scan-side*convergence)
                *M::rotationX(eyePitch.value+1.2f+.92f*sinf(clock*1.35f)+2.25f*glance+3*run)
                *M::translation(-x,-1.651f,-.13f);
            // Full MPFB blink overtravels the retargeted lower lid.
            float tired=.057f+.028f*wetness+.017f*side*sinf(clock*2.7f)+.06f*effort;
            e["eyeBlink"+name]=std::lerp(tired,.79f,blink);
            float corner=side>0?leftSmile:rightSmile;
            e["mouthSmile"+name]=corner*(.365f+.019f*side);
            e["cheekSquint"+name]=cheekRaise*.57f;
            e["browDown"+name]=anger*.88f+run*.26f;
            e["mouthFrown"+name]=anger*.37f;
            e["eyeSquint"+name]=(1-blink)*(.23f*cheekRaise+anger*.47f+.21f*wetness+.15f*effort+.04f*(1+side*sinf(clock*1.7f)));
            e["mouthPress"+name]=.18f*wetness*(1-smile);
            e["browOuterUp"+name]=smile*(.19f+.06f*side)+.05f*(1+side*sinf(clock*1.42f));
            e["noseSneer"+name]=.12f*effort+.15f*anger;
            e["mouthUpperUp"+name]=.09f*corner*(1+.19f*side);
            e["mouthDimple"+name]=.14f*corner*(1+.35f*side);
        }
        e["mouthClose"]=(.022f+.023f*smile)*(1-effort);
        e["browInnerUp"]=.27f*(1-anger)*(.5f+.5f*breath);
        e["jawOpen"]=.014f*(1+breath)*(1-smile)+effort*(.085f+.045f*breath);
        model.at(1,3)=gait.apply(rig,pose,center,pos,yaw,phase,walk,run,air,vertical,compression,
            [&](float x,float z){return ground(x,z);},jumpingLeft);
        if(seat) seat->apply(rig,pose,model);
        clothing.bend(rig,pose);
        lastModel=model;
        if(rag.active()) rag.apply(pose,model);
        rig.evaluate(pose);
        auto& skin=rig.material("base");
        skin.expression={cheekRaise,anger,blink};
        rig.material("high-poly").headFrame=model*rig.attachment("Head");
        rig.submit(s,model);
        if(!seat || seat->t<.42f) vest.draw(s,rig,model,clothForce,clock);
        clothing.draw(s,rig,model,pose);
        std::erase_if(s.splashes,[&](auto& hit){return clock<hit.start || clock-hit.start>.55f;});
        for(float side:{1.f,-1.f}) {
            auto foot=model*rig.attachment(side>0?"LeftFoot":"RightFoot");
            float x=side*.19f;
            // Ground effects start at the heel and transfer to the toe.
            float supportZ=std::lerp(-.055f,.137f,Stride::smooth(.55f-3.f*foot.at(1,2)));
            auto atSole=[&](int i){return foot.at(i,0)*x-foot.at(i,1)*.019f+foot.at(i,2)*supportZ+foot.at(i,3);};
            int index=side>0?0:1;
            Vec3 sole{atSole(0),atSole(1),atSole(2)};
            s.contacts[index]=sole;
            bool contact=grounded && gait.feet[index].supporting;
            if(contact && !planted[index]) {
                s.footfalls[index]={sole.x,sole.z,clock};
                if(forest && s.wetness>.02f) for(auto& basin:basins) {
                    if(basin.radius(sole.x,sole.z)>.94f) continue;
                    float level=basin.center.y-.042f*(1-s.wetness);
                    float depth=level-ground(sole.x,sole.z);
                    float speed=hypotf(velocity.x,velocity.z);
                    float strength=std::clamp(depth/.031f,0.f,1.f)*std::min(1.f,.26f+.21f*speed+compression*4);
                    if(strength>.06f) s.splashes.push_back({{sole.x,level,sole.z},velocity,clock,strength});
                }
            }
            planted[index]=contact;
            shoe[index].draw(s,foot*M::translation(x,0,0),gait.feet[index].flex);
        }
    }
};

struct World {
    std::shared_ptr<PhysicsWorld> physics=std::make_shared<PhysicsWorld>();
    PhysicsProps props{physics};
    BodyHandle actorBody{},car{};
    Ragdoll rag{*physics};
    StreetProps street{physics};
    bool driving=false;
    float steering=0;
    void stand(Vec3 p) {
        rag.clear();
        p.y=player.ground(p.x,p.z);
        player.pos=p; player.velocity={}; player.vertical=0; player.grounded=true;
        actorBody=physics->capsule(p+Vec3{0,.87f,0},.28f,1.74f,{BodyMotion::Kinematic});
    }
    void fall(Vec3 kick,std::optional<Vec3> contact={}) {
        physics->remove(actorBody);
        rag.release(player.rig,player.lastModel,player.velocity+Vec3{0,player.vertical,0},kick,contact);
        player.grounded=false;
    }
    void setupRoad() {
        street.clear();
        street.stack({-.38f,0,4.6f});
        street.stack({2.38f,0,-7.2f});
        street.stack({2.38f,0,-15.2f});
    }
    VehicleEntry seat;
    int boarding=0;
    void enterExit() {
        if(!car.value || rag.active() || boarding) return;
        if(!driving) {
            auto next=city->nearestCar(player.pos);
            if(!next.value) return;
            car=next;
            city->selectCar(car);
        }
        seat.car=physics->transform(car);
        if(seat.axis(1).y<.45f) return;
        Vec3 v=physics->velocity(car);
        if(v.dot(v)>4) return;
        float preferred=driving?seat.side:((player.pos-seat.axis(3)).dot(seat.axis(0))>0?1.f:-1.f);
        for(float side:{preferred,-preferred}) {
            seat.side=side;
            seat.groundY.reset();
            auto p=seat.outside();
            auto ground=physics->ray(p+Vec3{0,.28f,0},p-Vec3{0,.54f,0});
            if(ground && ground->body!=actorBody) seat.groundY=ground->point.y;
            else seat.groundY=player.ground(p.x,p.z);
            p=seat.outside();
            bool blocked=false;
            if(city->hasFrontDoor(car,side)) for(float angle:{24.f,46.f,68.f}) {
                auto hinge=seat.axis(3)+seat.axis(0)*(side*1.01f)-seat.axis(2)*.94f;
                auto end=hinge+seat.axis(0)*(side*1.03f*sinf(angle*.017453293f))+seat.axis(2)*(1.03f*cosf(angle*.017453293f));
                auto hit=physics->ray(hinge,end);
                if(hit && hit->body!=actorBody && hit->body!=car) blocked=true;
            }
            if(blocked) continue;
            auto obstruction=physics->ray(p+Vec3{0,1.8f,0},p+Vec3{0,.23f,0});
            if(obstruction && obstruction->body!=actorBody) continue;
            physics->drive(car,0,0,1,1);
            steering=0;
            seat.start=driving?p:player.pos;
            seat.startYaw=driving?atan2f(side*seat.axis(0).x,side*seat.axis(0).z):player.yaw;
            seat.exiting=driving;
            seat.hasDoor=city->hasFrontDoor(car,side);
            seat.t=driving?1:0;
            boarding=driving?-1:1;
            if(!driving) physics->remove(actorBody);
            driving=false;
            player.velocity={};
            return;
        }
    }
    void animateEntry(float dt) {
        seat.advance(dt);
        seat.car=physics->transform(car);
        city->openDoor(seat.side,seat.door());
        player.pos=seat.target();
        player.yaw=seat.yaw();
        if(seat.t>=1 && boarding>0) {driving=true;boarding=0;}
        else if(seat.t<=0 && boarding<0) {stand(seat.outside());boarding=0;}
    }
    void toss(Vec3 dir,bool ball) {
        Vec3 start=player.pos+Vec3{0,1.33f,0};
        Vec3 end=start+dir*.84f;
        if(physics->ray(start+dir*.31f,end+dir*.32f)) return;
        if(ball) props.sphere(end,.14f,{{.78f,.15f,.022f},0,.56f},
            {.mass=.45f,.friction=.88f,.bounce=.74f,.continuous=true,.velocity=dir*10+Vec3{0,2,0}});
        else props.breakableBox(end,{.44f,.38f,.37f},{{.42f,.22f,.072f},.05f,.7f},31,
            {.mass=3,.friction=.7f,.continuous=true,.velocity=dir*3+Vec3{0,1,0},.rotationDegrees={9,27,6}});
        props.limit(48);
    }
    std::unique_ptr<Forest> forest;
    std::unique_ptr<City> city;
    Renderer3D renderer;
    Actor player;
    Scene3D scene;
    bool raining=true;
    bool dusk=true;
    float cameraFraction=1,previousTime=0,portraitYaw=.314f,portraitPitch=.033f;
    explicit World(bool urban):forest(urban?nullptr:std::make_unique<Forest>(FOREST_DIR,physics)),
        city(urban?std::make_unique<City>("",physics):nullptr),player(forest.get(),city.get()) {
        if(city) {
            player.pos={.69f,0,8.2f};
            city->warm(player.pos);
            raining=false;
        }
        actorBody=physics->capsule(player.pos+Vec3{0,.87f,0},.28f,1.74f,{BodyMotion::Kinematic});
        auto& s=scene;
        s.sunDirection={-.46f,.49f,-.95f}; s.sunlight={6.8f,4.95f,2.77f};
        s.horizon={.175f,.257f,.294f}; s.zenith={.132f,.228f,.34f};
        s.fog=.023f; s.shafts=.0048f; s.contactShadows=true; s.indirectLight=true; s.shadowRadius=19; s.bloom=.21f;
        s.depthPrepass=bool(forest);
        s.footShadows=true;
        s.filmGrain=.004f; s.rainfall=s.wetness=1;
        if(city) {
            s.rainfall=0;
            if(dusk) City::twilight(s); else City::sunset(s);
        }
    }
    void frame(float angle,float height,float distance,bool close) {
        auto& s=scene;
        float elapsed=std::max(0.f,player.clock-previousTime);
        float target=raining?1.f:0.f;
        s.rainfall=std::lerp(s.rainfall,target,1-expf(-elapsed*3));
        s.wetness=std::lerp(s.wetness,target,1-expf(-elapsed*.32f));
        if(!raining && s.wetness<.001f) s.wetness=0;
        player.wetness=s.wetness;
        s.sunlight=Vec3{6.8f,4.95f,2.77f}*(1-s.rainfall)+Vec3{4.52f,3.96f,3.03f}*s.rainfall;
        s.fog=.018f+.009f*s.rainfall;
        s.shafts=.0068f-.0014f*s.rainfall;
        if(city) {
            float water=s.wetness;
            if(dusk) City::twilight(s); else City::sunset(s);
            s.sunlight=s.sunlight*(1-.79f*s.rainfall);
            s.wetness=std::max(s.wetness,water);
            s.fog+=.007f*s.rainfall;
            s.shafts=.0012f;
        }
        s.atmosphere.density=s.fog;
        if(!city) s.atmosphere.sunStrength=1.40f;
        s.atmosphere.variation=city?0.f:.84f;
        if(!city) s.exposure=1.105f;
        if(!city) s.atmosphere.range=26.f;
        s.objects.clear();
        player.portraitAngle=close?std::clamp(atan2f(sinf(portraitYaw),cosf(portraitYaw))*deg,-36.f,36.f):0.f;
        // Release the gaze when the camera moves behind the shoulders.
        float follow=std::clamp((cosf(portraitYaw)+.54f)*2.f,0.f,1.f);
        player.portraitAngle*=follow;
        player.focus=close?follow*std::max(0.f,cosf(portraitYaw)):0.f;
        player.portraitElevation=close?follow*std::clamp(portraitPitch*deg,-18.f,21.f):0.f;
        s.shadows.detailRadius=close?.4f:3.4f;
        s.brush=true;
        if(driving) seat.car=physics->transform(car);
        player.draw(s,rag,(boarding || driving)?&seat:nullptr);
        auto p=player.pos;
        auto& cam=s.camera;
        Vec3 front{sinf(player.yaw),0,cosf(player.yaw)};
        if(close) {
            cam.target=p+Vec3{0,1.65f,0}+front*.09f;
            float theta=player.yaw+portraitYaw;
            cam.eye=cam.target+Vec3{sinf(theta)*cosf(portraitPitch),sinf(portraitPitch),
                cosf(theta)*cosf(portraitPitch)}*.629f;
            cam.fov=31;
            s.focusDistance=.629f-.051f*cosf(portraitYaw); s.aperture=.019f;
        } else {
            cam.target=p+Vec3{0,1.12f,0};
            cam.eye=cam.target+Vec3{sinf(angle)*distance,height,cosf(angle)*distance};
            cam.fov=42;
            s.focusDistance=distance; s.aperture=0;
        }
        if(boarding) {
            cam.target=seat.axis(3)+seat.axis(0)*(seat.side*.84f)+Vec3{0,.23f,0};
            cam.eye=cam.target+seat.axis(0)*(seat.side*3.1f)+seat.axis(2)*2.5f+Vec3{0,1.25f,0};
            cam.fov=43;
        }
        if(rag.active()) {
            cam.target=rag.center()+Vec3{0,.22f,0};
            cam.eye=cam.target+Vec3{sinf(angle)*3,1.4f,cosf(angle)*3};
        }
        if(driving) {
            auto m=physics->transform(car);
            Vec3 back{m.at(0,2),0,m.at(2,2)};
            cam.target=p+Vec3{0,1.05f,0}-back*1.2f;
            cam.eye=p+back*6.4f+Vec3{0,3.05f,0};
            cam.fov=57;
            s.footShadows=false;
        } else s.footShadows=!rag.active();
        Vec3 boom=cam.eye-cam.target;
        float fraction=city?city->camera(cam.target,boom):1;
        if((driving || rag.active()) && fraction<.5f && city) {
            // Lift above low obstructions instead of pushing the camera into the subject.
            boom.y+=driving?3.f:1.75f;
            fraction=city->camera(cam.target,boom);
            if(fraction<.5f) {
                boom={0.05f,driving?7.f:3.f,.32f};
                fraction=1;
            }
        }
        if(forest) for(auto& obj:forest->solid) {
            Vec3 d=cam.target-obj.root; d.y=0;
            Vec3 ray{boom.x,0,boom.z};
            float a=ray.dot(ray),b=d.dot(ray),r=obj.radius+.18f;
            float disc=b*b-a*(d.dot(d)-r*r);
            if(b<0 && disc>=0) {
                float t=std::max(.04f,(-b-sqrtf(disc))/a);
                if(t<fraction && cam.target.y+boom.y*t<obj.root.y+obj.height+.2f) fraction=t;
            }
        }
        float dt=player.clock-previousTime;
        previousTime=player.clock;
        cameraFraction=(close || driving || rag.active()) ? fraction : std::min(fraction,cameraFraction+(1-expf(-dt*6))*(fraction-cameraFraction));
        cam.eye=cam.target+boom*cameraFraction;
        cam.eye.y=std::max(cam.eye.y,player.ground(cam.eye.x,cam.eye.z)+.28f);
        unsigned part=0;
        for(auto& obj:s.objects) {
            obj.receiveFill=true;
            obj.visibleInProbe=false;
            obj.motionId=++part;
        }
        s.probe.resolution=128;
        s.probe.position=p+Vec3{0,1.35f,0};
        s.probe.range=38;
        s.probe.diffuse=.33f;
        s.probe.boxHalfSize={9,11,9};
        s.probe.refreshDistance=3.5f;
        // Coalesce weather changes while the last full cube is blending.
        s.probe.lightingRevision=(city && dusk?128u:0u)+unsigned(std::round(s.rainfall*5))+8*unsigned(std::round(s.wetness*5));
        s.probe.transitionSeconds=.68f;
        s.probe.fillResponse=city?.56f:.86f;
        if(forest) forest->submit(s,p);
        s.lights={ {p+Vec3{1.4f,1.95f,.6f},{.51f,.68f,1.1f}}, {p+Vec3{1.7f,2.8f,-2},{2,3,5}},
                   {p+Vec3{-1,2.4f,1.5f},{3.6f,3.8f,4.1f}} };
        if(close) {
            s.lights[0].intensity={.17f,.26f,.39f};
            s.lights[1]={p+Vec3{.84f,2.24f,-.89f},{2.92f,3.36f,3.94f}};
            s.lights[2]={p+Vec3{-1.42f,2.51f,.82f},{4.24f,4.42f,4.72f}};
        }
        for(auto& light:s.lights) light.fillOnly=true;
        s.lights[2].shadowTarget=p+Vec3{0,close?1.58f:1.04f,0};
        s.lights[2].shadowFov=close?27.f:63.f;
        s.lights[2].sourceRadius=.23f;
        if(city) {
            if(dusk) for(auto& light:s.lights) light.intensity=light.intensity*.46f;
            city->submit(s,p,elapsed);
        }
        Vec3 center=p+Vec3{0,.87f,0};
        if(!boarding && !driving && !rag.active()) {
            auto delta=physics->position(actorBody)-center;
            if(delta.dot(delta)>1) physics->teleport(actorBody,center);
            else physics->move(actorBody,center);
        }
        physics->step(elapsed);
        if(city) city->processDamage(elapsed);
        if(city && !boarding && !driving && !rag.active()) for(auto hit:physics->impacts()) {
            if(hit.a!=actorBody && hit.b!=actorBody) continue;
            auto other=hit.a==actorBody?hit.b:hit.a;
            if(hit.speed>3.5f && (city->isTraffic(other) || other==car)) {
                auto direction=hit.normal*(hit.a==actorBody?-1.f:1.f);
                fall(direction*(std::min(hit.speed,22.f)*27.f)+Vec3{0,30,0},hit.point);
                break;
            }
        }
        street.submit(s);
        props.fracture();
        props.limit(96);
        props.submit(s);
    }
};

enum class Reel { None, Showcase, Gait, Gear, Walk, Pond, Weather, Probe, Avenue };

static Camera3D promenadeCamera(float t) {
    Camera3D cam;
    cam.eye={-1.35f+2.75f*Stride::smooth(t*.105f),1.68f+.16f*sinf(.6f*t),-4.77f-t*1.78f};
    cam.target=cam.eye+Vec3{-.425f-.65f*Stride::smooth(t*.1f),.135f+.187f*sinf(t*.34f),-1};
    cam.fov=54;
    return cam;
}
class Trail final : public IGame {
    std::unique_ptr<World> world;
    float angle=.09f,height=.34f,distance=3.84f;
    double started=0,previousFrame=0;
    int sampleCount=60;
    std::vector<double> frameTimes;
    Reel reel;
    bool urban,benchmark,capture,close=false,toggle=false,giHeld=false,scaleHeld=false;
    int frame=0;
    bool partHeld=false;
    bool restoreHeld=false,vehicleHeld=false,ragHeld=false,resetHeld=false;
    bool boxHeld=false,ballHeld=false;
    bool dragging=false,jumpHeld=false,rainHeld=false,duskHeld=false;
    double lastX=0,lastY=0;
public:
    Trail(bool test,bool bench,Reel movie,bool portraitBench,bool longRun,bool city):sampleCount(longRun?300:60),reel(movie),urban(city),benchmark(bench),capture(test),close(portraitBench) {}
    bool performance=false,physicsCheck=false;
    bool preview=false,motionTest=false,trafficTest=false,switchTest=false;
    bool native=false,fullscreenKey=false,startDXR=false,startGI=false,pathHeld=false;
    void sizeWindow(){
        auto* window=glfwGetCurrentContext();
        auto* monitor=glfwGetPrimaryMonitor();
        auto* mode=glfwGetVideoMode(monitor);
        int x=0,y=0;glfwGetMonitorPos(monitor,&x,&y);
        int w=native?mode->width:1152,h=native?mode->height:648;
        glfwSetWindowAttrib(window,GLFW_DECORATED,!native);
        glfwSetWindowSize(window,w,h);
        glfwSetWindowPos(window,x+(mode->width-w)/2,y+(mode->height-h)/2);
    }
    void title() {
        std::string label=urban?"Atlas | V Drive/exit · K Glass · L Door · O Wheel · U Reset · H Ragdoll · J Crates · N Sunset":"Atlas | Trail";
        label+="     WASD · Shift · Space     RMB · C     B Box · T Ball · X Clear     R Rain · I GI · P Scale";
#ifdef ATLAS_HAS_DXR
        if(urban && Renderer3D::supportsDxr()) label+=" · Y Path Tracing";
        if(urban && Renderer3D::supportsDxr() && (world?world->scene.indirectLight:(startDXR||startGI)))
            label+=(world?world->scene.probeLighting:startGI)?" DXR GI 100%":" DXR Path Tracing 100%";
        else
#endif
            label+=performance?" 75%":" 100%";
        glfwSetWindowTitle(glfwGetCurrentContext(),label.c_str());
    }
    void initialize() override {
        if(native)sizeWindow();
        title();
        glfwSwapInterval(1);
        if(urban) {
            angle=.403f;
            height=-.11f;
            distance=5.26f;
        }
        world=std::make_unique<World>(urban);
        if(urban && !capture && !benchmark && reel==Reel::None) {
            angle=-.36f;
            height=1.28f;
            world->car=world->physics->sedan({2.38f,0,8.2f},0);
            world->physics->drive(world->car,0,0,1,1);
            world->city->setPlayerCar(world->car);
            world->setupRoad();
        }
        if(capture) {
            auto& sim=*world->physics;
            auto p=world->player.pos+Vec3{.85f,0,0};
            p.y=world->player.ground(p.x,p.z);
            auto probe=sim.sphere(p+Vec3{0,1,0},.13f,{.continuous=true});
            for(int i=0;i<60;++i) sim.step(1.f/60);
            auto settled=sim.position(probe);
            if(std::abs(settled.y-world->player.ground(settled.x,settled.z)-.13f)>.12f)
                throw std::runtime_error("Physics probe missed scene ground");
            sim.remove(probe);
        }
        if(urban){
            world->scene.indirectLight=startDXR || startGI;
            world->scene.probeLighting=startGI;
            world->scene.filmGrain=0;
        }
    }
    void update(float dt,const Input& input) override {
        if(physicsCheck) {
            auto& w=*world;
            auto& actor=w.player;
            if(frame==0) actor.move({},.033f,0,0);
            if(frame==1) {
                w.fall({44,12,-86});
                float peak=0;
                for(int i=0;i<200;i++) {
                    w.physics->step(1.f/120);
                    peak=std::max(peak,w.rag.selfPenetration());
                }
                std::cout<<"Ragdoll overlap peak "<<peak<<" settled "<<w.rag.selfPenetration()<<std::endl;
                actor.clock+=.033f;
                if(peak>.005f || w.rag.selfPenetration()>.002f)
                    throw std::runtime_error("Ragdoll self-contact tolerance exceeded");
                auto p=w.rag.center();
                if(!(p.y>.04f && p.y<.64f)) throw std::runtime_error("Ragdoll did not settle");
            }
            if(frame==2) {
                auto original=w.car;
                w.stand({-3.17f,0,10.9f});
                w.enterExit();
                w.animateEntry(3.f);
                if(!w.driving || w.car==original) throw std::runtime_error("Cannot switch to parked car");
                w.enterExit();
                w.animateEntry(3.f);
                if(w.driving || w.boarding) throw std::runtime_error("Cannot leave parked car");
                w.physics->remove(w.actorBody);
                w.stand({.69f,0,8.2f});
                w.enterExit();
                auto totalMass=w.physics->massKg(w.car);
                for(int i=0;i<14;i++) {
                    auto binding=w.city->panel(w.car,City::Panel(i));
                    if(!binding.body.value || !w.physics->load(binding.joint).attached)
                        throw std::runtime_error("Missing panel before drive");
                    totalMass+=w.physics->massKg(binding.body);
                }
                std::cout<<"Assembled mass "<<totalMass<<std::endl;
                if(std::abs(totalMass-1460)>.02f) throw std::runtime_error("Panel mass counted twice");
                float duration=w.seat.approachTime()+.64f;
                for(int i=0;i<90;i++) {
                    w.animateEntry(duration/90);
                    w.physics->step(duration/90);
                    w.city->processDamage(duration/90);
                }
                auto front=w.city->panel(w.car,w.seat.side<0?City::Panel::FrontLeftDoor:City::Panel::FrontRightDoor);
                std::cout<<"Physical door angle "<<w.physics->hingeDegrees(front.joint)<<std::endl;
                if(w.physics->hingeDegrees(front.joint)<40) throw std::runtime_error("Door hinge did not move");
                actor.clock+=.033f;
                if(!w.boarding || w.seat.door()<50) throw std::runtime_error("Door failed to open");
            }
            if(frame==3) {
                for(int i=0;i<72;i++) {
                    w.animateEntry(1.f/60);
                    w.physics->step(1.f/60);
                    w.city->processDamage();
                }
                if(!w.driving) throw std::runtime_error("Cannot enter sedan");
                w.physics->drive(w.car,1,0,0);
                for(int i=0;i<190;i++) {
                    w.physics->step(1.f/60);
                    w.street.resolve();
                    w.city->processDamage();
                }
                actor.clock+=.033f;
                actor.pos=w.physics->position(w.car)-Vec3{0,.65f,0};
                std::cout<<"Drive x "<<actor.pos.x<<" z "<<actor.pos.z<<" broken "<<w.street.broken<<std::endl;
                if(!(actor.pos.z<-6 && w.street.broken>0)) throw std::runtime_error("Sedan missed crates");
            }
            if(frame==4) {
                w.physics->drive(w.car,0,0,1,1);
                for(int i=0;i<150;i++) w.physics->step(1.f/60);
                w.enterExit();
                w.animateEntry(3.f);
                if(w.driving || !w.physics->contains(w.actorBody)) throw std::runtime_error("Vehicle exit failed");
                actor.clock+=.033f;
                auto m=w.physics->transform(w.car);
                angle=atan2f(-m.at(0,0),-m.at(2,0));
            }
            if(frame==5) {
                w.city->breakPart(w.car,City::CarPart::Glass,4);
                w.city->breakPart(w.car,City::CarPart::Door,0);
                if(w.city->damage(w.car).lostWheels) throw std::runtime_error("Wheel lost after hitting crates");
                for(int i=0;i<23;i++) w.physics->step(1.f/60);
                actor.clock+=.033f;
            }
            if(frame==6) {
                w.car=w.physics->sedan({-2.2f,0,24},0,20);
                w.city->setPlayerCar(w.car);
                auto wall=w.physics->box({-2.2f,1,16},{3.6f,2,.4f},{BodyMotion::Static});
                std::array<bool,99> touched{};
                for(int i=0;i<60;i++) {
                    w.physics->step(1.f/60);
                    for(auto& hit:w.physics->impacts()) {
                        int n=hit.a==w.car?hit.nodeA:hit.b==w.car?hit.nodeB:-1;
                        if(n>=0 && hit.speed>5) touched.at(n)=true;
                    }
                    w.city->processDamage(1.f/60);
                }
                w.physics->remove(wall);
                auto damage=w.city->damage(w.car);
                for(int i=0;i<14;i++) {
                    auto panel=w.city->panel(w.car,City::Panel(i));
                    if(!panel.body.value) continue;
                    auto load=w.physics->load(panel.joint);
                    if((i==1 || i==3 || i>=8) && !load.attached)
                        throw std::runtime_error("Frontal impact broke remote fittings");
                    if(i==2 && load.attached) throw std::runtime_error("Front bumper stayed attached");
                    if(!load.attached) std::cout<<"Released "<<i<<" N "<<load.forceN<<" Nm "<<load.torqueNm<<" J "<<load.impactJ<<std::endl;
                }
                auto count=std::count(touched.begin(),touched.end(),true);
                std::cout<<"Contact nodes "<<count<<", broken beams "<<damage.brokenBeams<<", torn patches "<<damage.tornPatches<<std::endl;
                if(count<2) throw std::runtime_error("Missing per-node contacts");
                if(!damage.brokenBeams || !damage.tornPatches) throw std::runtime_error("Missing frame or sheet failure");
                std::cout<<"72 km/h: crush "<<damage.crushMetres<<" m, panels "<<damage.lostPanels
                         <<", glass "<<damage.brokenGlass<<", wheels lost "<<damage.lostWheels<<std::endl;
                if(damage.lostWheels || damage.crushMetres<.04f || !damage.lostPanels || !damage.brokenGlass)
                    throw std::runtime_error("Crash damage or wheel retention failed");
                actor.clock+=.033f;
            }
            BodyHandle poleForView{};
            if(frame==7) {
                auto pole=w.physics->ray({-6.46f,2,8},{-6.46f,2,10});
                if(!pole || !w.physics->mounted(pole->body)) throw std::runtime_error("Missing street lamp");
                w.car=w.physics->sedan({-7.03f,.14f,3},180,15);
                w.city->setPlayerCar(w.car);
                for(int i=0;i<120;i++) {
                    if(i==20) w.physics->drive(w.car,0,0,1,1);
                    w.physics->step(1.f/60);
                    w.city->processDamage(1.f/60);
                }
                auto pos=w.physics->position(w.car);
                std::cout<<"After pole impact car "<<pos.x<<", "<<pos.y<<", "<<pos.z<<std::endl;
                poleForView=pole->body;
                auto up=w.physics->transform(pole->body).at(1,1);
                std::cout<<"Lamp up Y "<<up<<", mounted "<<w.physics->mounted(pole->body)<<std::endl;
                if(w.physics->mounted(pole->body) || !(up<.65f)) throw std::runtime_error("Street lamp failed to fall");
                actor.clock+=.033f;
            }
            w.frame(angle,height,distance,false);
            if(frame==1) {
                w.scene.camera.eye=w.scene.camera.target+Vec3{-2.15f,2.1f,-.79f};
            }
            if(frame>=5) {
                auto m=w.physics->transform(w.car);
                auto& view=w.scene.camera;
                view.target=w.physics->position(w.car);
                view.eye=view.target-Vec3{m.at(0,0),0,m.at(2,0)}*(frame==6?-3.3f:5.5f)-Vec3{m.at(0,2),0,m.at(2,2)}*3.2f+Vec3{0,1.9f,0};
            }
            if(frame==7) {
                auto m=w.physics->transform(poleForView);
                w.scene.camera.target=w.physics->position(poleForView)+Vec3{m.at(0,1),m.at(1,1),m.at(2,1)}*2.7f;
                w.scene.camera.eye=w.scene.camera.target+Vec3{5.7f,2.35f,2.9f};
            }
            auto& cam=w.scene.camera;
            auto boom=cam.eye-cam.target;
            if(boom.dot(boom)<2.f) throw std::runtime_error("Physics camera too close");
            return;
        }
        dt=std::min(dt,.05f);
        auto key=[&](int k){ return input.isKeyPressed(k); };
        if(key(GLFW_KEY_ESCAPE)) glfwSetWindowShouldClose(glfwGetCurrentContext(),1);
        if(urban && key(GLFW_KEY_F11) && !fullscreenKey){native=!native;sizeWindow();}
        fullscreenKey=key(GLFW_KEY_F11);
        if(key(GLFW_KEY_C) && !toggle) {
            close=!close;
            world->portraitYaw=.314f; world->portraitPitch=.033f;
        }
        toggle=key(GLFW_KEY_C);
        if(urban && key(GLFW_KEY_N) && !duskHeld) {
            world->dusk=!world->dusk;
            world->scene.wetness=world->raining?1.f:0.f;
            ++world->scene.historyRevision;
        }
        duskHeld=key(GLFW_KEY_N);
        if(key(GLFW_KEY_R) && !rainHeld) world->raining=!world->raining;
        if((key(GLFW_KEY_I) && !giHeld) || (switchTest && (frame==5 || frame==14))) {
            auto& scene=world->scene;
            scene.indirectLight=urban?!(scene.indirectLight && scene.probeLighting):!scene.indirectLight;
            scene.probeLighting=urban && scene.indirectLight;
            ++world->scene.historyRevision;
            title();
        }
        if(key(GLFW_KEY_P) && !scaleHeld && !(urban && world->scene.indirectLight)) {
            performance=!performance;
            title();
        }
        scaleHeld=key(GLFW_KEY_P);
#ifdef ATLAS_HAS_DXR
        if(urban && Renderer3D::supportsDxr() && ((key(GLFW_KEY_Y) && !pathHeld) || (switchTest && (frame==20 || frame==29)))){
            auto& scene=world->scene;
            scene.indirectLight=!scene.indirectLight || scene.probeLighting;
            scene.probeLighting=false;
            ++scene.historyRevision;
            title();
        }
        pathHeld=key(GLFW_KEY_Y);
#endif
        giHeld=key(GLFW_KEY_I);
        rainHeld=key(GLFW_KEY_R);
        auto* window=glfwGetCurrentContext();
        double x,y;
        glfwGetCursorPos(window,&x,&y);
        bool pressed=glfwGetMouseButton(window,GLFW_MOUSE_BUTTON_RIGHT)==GLFW_PRESS;
        if(!capture && pressed && dragging) {
            if(close) {
                world->portraitYaw-=float(x-lastX)*.004f;
                world->portraitPitch+=float(y-lastY)*.004f;
            } else {
                angle-=float(x-lastX)*.006f;
                height+=float(y-lastY)*.008f;
            }
        }
        lastX=x; lastY=y; dragging=pressed;
        float turn=dt*(key(GLFW_KEY_RIGHT)-key(GLFW_KEY_LEFT));
        float rise=dt*(key(GLFW_KEY_UP)-key(GLFW_KEY_DOWN));
        if(close) {
            world->portraitYaw+=turn;
            world->portraitPitch=std::clamp(world->portraitPitch+rise,-.5f,.69f);
        } else {
            angle+=turn*1.9f;
            height=std::clamp(height+rise*2,-.8f,3.f);
        }
        distance=std::clamp(distance+dt*3*(key(GLFW_KEY_Q)-key(GLFW_KEY_E)),1.4f,6.f);
        auto& actor=world->player;
        Vec3 forward{-sinf(angle),0,-cosf(angle)},right{cosf(angle),0,-sinf(angle)};
        if(!capture && !benchmark && reel==Reel::None) {
            if(urban && key(GLFW_KEY_U) && !restoreHeld) {
                if(world->physics->contains(world->actorBody)) world->physics->remove(world->actorBody);
                world->city=std::make_unique<City>("",world->physics);
                world->player.city=world->city.get();
                world->boarding=0;
                world->city->warm({.69f,0,8.2f});
                world->driving=false;
                world->steering=0;
                world->stand({.69f,0,8.2f});
                world->car=world->physics->sedan({2.38f,0,8.2f},0);
                world->physics->drive(world->car,0,0,1,1);
                world->city->setPlayerCar(world->car);
                world->props.clear();
                world->setupRoad();
                close=false; angle=-.36f; height=1.28f;
            }
            restoreHeld=key(GLFW_KEY_U);
            if(urban && key(GLFW_KEY_J) && !resetHeld) world->setupRoad();
            resetHeld=key(GLFW_KEY_J);
            if(key(GLFW_KEY_V) && !vehicleHeld) world->enterExit();
            vehicleHeld=key(GLFW_KEY_V);
            bool part=key(GLFW_KEY_K)||key(GLFW_KEY_L)||key(GLFW_KEY_O);
            if(urban && part && !partHeld && !world->boarding) {
                auto h=world->driving?world->car:world->city->nearestCar(actor.pos);
                if(h.value) {
                    auto m=world->physics->transform(h);
                    auto d=actor.pos-world->physics->position(h);
                    int side=world->driving?0:d.dot({m.at(0,0),0,m.at(2,0)})>0;
                    int index=side+(key(GLFW_KEY_LEFT_SHIFT)?2:0);
                    if(key(GLFW_KEY_K) && key(GLFW_KEY_LEFT_CONTROL)) index=key(GLFW_KEY_LEFT_SHIFT)?5:4;
                    world->city->breakPart(h,key(GLFW_KEY_K)?City::CarPart::Glass:key(GLFW_KEY_L)?City::CarPart::Door:City::CarPart::Wheel,index);
                }
            }
            partHeld=part;
            if(world->boarding) {
                close=false;
                actor.clock+=dt;
                world->animateEntry(dt);
                world->frame(angle,height,distance,false);
                return;
            }
            if(!world->driving && key(GLFW_KEY_H) && !ragHeld && actor.clock>0) {
                if(world->rag.active()) world->stand(world->rag.center());
                else world->fall(forward*85.f+Vec3{0,14,0});
            }
            ragHeld=key(GLFW_KEY_H);
            if(world->driving || world->rag.active()) {
                close=false;
                actor.clock+=dt;
                if(world->driving) {
                    auto& sim=*world->physics;
                    auto car=world->car;
                    auto m=sim.transform(car);
                    float speed=sim.velocity(car).dot({-m.at(0,2),-m.at(1,2),-m.at(2,2)});
                    float gas=key(GLFW_KEY_W)-key(GLFW_KEY_S);
                    float steer=(key(GLFW_KEY_D)-key(GLFW_KEY_A))/(1+.055f*fabsf(speed));
                    world->steering+=std::clamp(steer-world->steering,-dt*3,dt*3);
                    bool braking=gas*speed<-.55f;
                    sim.drive(car,braking?0:gas,world->steering,braking?1:0,key(GLFW_KEY_SPACE));
                    actor.pos=sim.position(car)-Vec3{0,.65f,0};
                } else {
                    actor.pos=world->rag.center();
                    actor.pos.y=actor.ground(actor.pos.x,actor.pos.z);
                    actor.velocity={};
                }
                world->frame(angle,height,distance,false);
                return;
            }
            if(key(GLFW_KEY_B) && !boxHeld) world->toss(forward,false);
            if(key(GLFW_KEY_T) && !ballHeld) world->toss(forward,true);
            if(key(GLFW_KEY_X)) world->props.clear();
            boxHeld=key(GLFW_KEY_B);
            ballHeld=key(GLFW_KEY_T);
        }
        Vec3 direction=forward*(key(GLFW_KEY_W)-key(GLFW_KEY_S))+right*(key(GLFW_KEY_D)-key(GLFW_KEY_A));
        if(direction.dot(direction)>0) {
            direction=direction.unit()*(key(GLFW_KEY_LEFT_SHIFT)?3.8f:1.48f);
            close=false;
        }
        if(reel!=Reel::None) {
            float t=frame/30.f;
            if(reel==Reel::Gear) {
                if(!frame) actor.yaw=std::numbers::pi_v<float>;
                float speed=1.48f*Stride::smooth((t-.52f)*2)+2.32f*Stride::smooth((t-4.f)*2)
                         -2.32f*Stride::smooth((t-7.f)*2)-1.48f*Stride::smooth((t-8.8f)*2);
                float slope=urban?0:(path(actor.pos.z-.2f)-path(actor.pos.z))/.2f;
                actor.move(Vec3{slope,0,-1}.unit()*speed,1.f/30,0,0);
                float arc=-1.24f+.32f*t;
                float distance=1.31f+1.53f*Stride::smooth((t-2.6f)*.38f);
                world->frame(arc,.22f,distance,false);
                auto& camera=world->scene.camera;
                camera.target=actor.pos+Vec3{0,1.22f-.13f*(distance-1.31f),.1f};
                camera.eye=camera.target+Vec3{distance*sinf(arc),.14f+.16f*sinf(t*.48f),distance*cosf(arc)};
                camera.fov=36.f+7.f*Stride::smooth((t-3.1f)*.55f);
                return;
            }
            if(reel==Reel::Avenue) {
                if(!frame) {actor.pos={2.25f,0,-6.8f}; actor.yaw=std::numbers::pi_v<float>;}
                actor.move({0,0,-1.56f},1.f/30,0,0);
                world->frame(.1f,.1f,3.54f,false);
                world->scene.camera=promenadeCamera(t);
                return;
            }
            if(reel==Reel::Gait) {
                if(!frame) actor.yaw=1.36f;
                float speed=t<.45f || t>9.2f?0.f:t<4.2f || t>7.7f?1.48f:3.8f;
                float slope=urban?0:(path(actor.pos.z-.2f)-path(actor.pos.z))/.2f;
                actor.move(Vec3{slope,0,-1}.unit()*speed,1.f/30,0,0,frame==190);
                world->frame(1.54f+.58f*sinf(.82f*t),.05f,3.54f,false);
                auto& camera=world->scene.camera;
                camera.target=actor.pos+Vec3{0,.93f,0};
                camera.eye=camera.target+Vec3{2.53f,.36f+.61f*(1-Stride::smooth((t-.97f)/.9f)),.94f*sinf(t*1.28f)};
                camera.fov=49;
                return;
            }
            if(reel==Reel::Probe) {
                // Isolate lighting drift on stationary surfaces. Only the
                // capture origin travels down the trail, not the camera.
                auto& s=world->scene;
                s.rainfall=0;
                world->frame(.17f,.71f,3.54f,false);
                s.probe.captureClock=t;
                float z=actor.pos.z-t*1.48f;
                s.probe.position={path(z),ground(path(z),z)+1.35f,z};
                return;
            }
            if(reel==Reel::Pond) {
                // Quarter speed, including rain, animation and footfall waves.
                actor.move({0,0,t>3.7f?1.48f:0.f},1.f/120,0,0);
                float arc=.08f+.009f*t*t;
                float radius=2.85f-.145f*t;
                world->frame(arc,.12f,3.8f,false);
                auto& camera=world->scene.camera;
                float x=radius*sinf(arc),z=1.f+radius*cosf(arc);
                camera.eye={x,std::max(actor.ground(x,z)+.39f,1.08f-.035f*t),z};
                camera.target={0,.65f-.044f*t,.22f+.116f*t};
                camera.fov=44.f-.62f*t;
                return;
            }
            if(reel==Reel::Walk || reel==Reel::Weather) {
                if(reel==Reel::Weather) world->raining=t<1.f || t>=6.f;
                if(!frame) actor.yaw=std::numbers::pi_v<float>;
                float slope=urban?0:(path(actor.pos.z-.2f)-path(actor.pos.z))/.2f;
                actor.move(Vec3{slope,0,-1}.unit()*1.48f,1.f/30,0,0);
                world->frame(.1f+.26f*sinf(t*.82f),.81f,3.54f,false);
                return;
            }
            // Slow portrait arc, followed by a side tracking shot and chase.
            if(frame==135) actor.yaw=std::numbers::pi_v<float>;
            world->portraitYaw=1.09f*cosf(t*.712f);
            world->portraitPitch=.061f+.046f*sinf(t*1.6f);
            float speed=t<4.5f?0.f:(t<7.f?1.48f:3.8f);
            float slope=urban?0:(path(actor.pos.z-.2f)-path(actor.pos.z))/.2f;
            actor.move(Vec3{slope,0,-1}.unit()*speed,1.f/30,std::clamp(2.6f-4.f*std::abs(t-2.95f),0.f,1.f),0);
            world->frame(urban?.36f+.38f*cosf((t-4.5f)*.81f):t<7.f?1.38f:.16f,.31f,3.8f,t<4.5f);
            return;
        }
        if(motionTest){
            actor.move({0,0,trafficTest?0.f:-3.8f},1.f/24,0,0);
            world->frame(trafficTest?.403f:.40f+.16f*sinf(frame*.084f),height,distance,false);
            return;
        }
        if(benchmark) {
            if(close) world->portraitYaw=.9f*cosf(frame*.042f);
            actor.move(close?Vec3{}:urban?Vec3{0,0,-3.8f}:forward*3.8f,1.f/60,0,0);
        } else if(capture && urban) {
            if(frame==1) close=true;
            if(frame==2) {close=false; actor.pos={1.6f,0,-5}; angle=.035f;}
            if(frame==3) {actor.pos={8.15f,.136f,-49}; angle=-.23f;}
            if(frame<4) actor.move({},.033f,0,0);
            else {
                if(frame==4) {
                    actor.pos={8.3f,.136f,-32.f};
                    actor.velocity={};
                    actor.move({3.8f,0,0},1.f,0,0);
                    if(actor.pos.x>9.7f || actor.pos.x<9.5f ||
                       world->city->camera(actor.pos+Vec3{0,1.52f,0},{3,0,0})>.15f)
                        throw std::runtime_error("City wall collision failed");
                    actor.pos={.32f,0,-49};
                    actor.velocity={};
                    angle=.09f;
                }
                for(int k=0;k<30;k++) {
                    actor.move({0,0,-3.8f},1.f/60,0,0);
                }
            }
        } else if(capture) {
            close=frame==1 || frame==2 || frame==4;
            if(frame==4) {
                for(int i=0;i<30;i++) actor.move({},1.f/60,0,1);
                actor.clock=2.15f;
            }
            if(frame==9 || frame==10) {
                world->raining=frame==10;
                actor.move({},.7f,0,0);
                actor.clock+=frame==9?24.f:4.f;
                world->frame(angle,height,distance,false);
                return;
            }
            if(frame>=5) {
                actor.move(forward*(frame<7?1.48f:3.8f),frame==5?.62f:.21f,0,0);
                world->frame(1.47f,.24f,3.54f,false);
                return;
            }
            if(frame==2) actor.move({},.34f,1,0);
            if(frame==3) for(int i=0;i<50;i++) actor.move(forward*3.8f,1.f/60,0,0);
        } else {
            bool jump=key(GLFW_KEY_SPACE);
            if(jump) close=false;
            actor.move(direction,dt,key(GLFW_KEY_F),key(GLFW_KEY_G),jump && !jumpHeld);
            jumpHeld=jump;
        }
        world->frame(angle,height,distance,close);
    }
    void render() override {
        auto* window=glfwGetCurrentContext();
        int w,h;
        glfwGetFramebufferSize(window,&w,&h);
        world->scene.renderScale=performance?.75f:1.f;
        world->scene.temporalAA=!capture && reel!=Reel::Probe;
        world->renderer.render(world->scene,w,h,world->player.clock);
        if(physicsCheck) {
            const char* names[]={"StartPhysics.ppm","Ragdoll.ppm","Boarding.ppm","Crash.ppm","Exit.ppm","Damage.ppm","Crush.ppm","Pole.ppm"};
            saveFrame(names[frame],w,h);
            if(++frame==8) glfwSetWindowShouldClose(window,1);
            return;
        }
        if(motionTest){
            if(switchTest && (frame==4 || frame==13 || frame==19 || frame==28 || frame==35)){
                const bool expected=frame==13 || (frame==28 && Renderer3D::supportsDxr());
                if(world->scene.indirectLight!=expected || (expected && world->scene.probeLighting!=(frame==13)))
                    throw std::runtime_error("City lighting mode switch failed");
                if(expected && !Renderer3D::supportsDxr() && (!world->scene.paths || world->scene.paths->triangles.empty()))
                    throw std::runtime_error("Missing OpenGL city geometry for indirect lighting");
                std::cout<<frame<<" "<<(world->scene.indirectLight?(world->scene.probeLighting?"GI":"DXR"):"Smooth")<<std::endl;
                saveFrame(("Switch"+std::to_string(frame)+".ppm").c_str(),w,h);
            }
            int first=trafficTest?54:36;
            if(frame>=first && frame<first+6)saveFrame(("Motion"+std::to_string(frame-first+36)+".ppm").c_str(),w,h);
            if(++frame==first+6)glfwSetWindowShouldClose(window,1);
            return;
        }
        if(preview && ++frame==40){
            saveFrame("Preview.ppm",w,h);
            glfwSetWindowShouldClose(window,1);
            return;
        }
        if(reel!=Reel::None) {
            std::vector<unsigned char> data(3*size_t(w)*h);
            glPixelStorei(GL_PACK_ALIGNMENT,1);
            glReadPixels(0,0,w,h,GL_RGB,GL_UNSIGNED_BYTE,data.data());
            std::cout<<"P6\n"<<w<<" "<<h<<"\n255\n";
            for(int y=h-1;y>=0;y--) std::cout.write(reinterpret_cast<char*>(data.data()+3*y*w),3*w);
            if(++frame==300) glfwSetWindowShouldClose(window,1);
        } else if(benchmark) {
            ++frame;
            if(frame==10) glFinish();
            double now=glfwGetTime();
            if(frame==10) started=previousFrame=now;
            if(frame>10) {
                frameTimes.push_back((now-previousFrame)*1000.);
                previousFrame=now;
            }
            if(frame==10+sampleCount) {
                glFinish();
                double finished=glfwGetTime();
                auto worst=std::max_element(frameTimes.begin(),frameTimes.end())-frameTimes.begin();
                std::sort(frameTimes.begin(),frameTimes.end());
                std::cout<<sampleCount/(finished-started)<<" fps at "<<w<<" x "<<h
                    <<" ("<<sampleCount<<" frames, median "<<frameTimes[sampleCount/2]
                    <<" ms, p95 "<<frameTimes[sampleCount*95/100-1]
                    <<" ms, max "<<frameTimes.back()<<" ms at sample "<<worst+1
                    <<", GPU drain "<<(finished-now)*1000.<<" ms)"<<std::endl;
                glfwSetWindowShouldClose(window,1);
            }
        } else if(capture) {
            if(urban) {
                const char* names[]={"City.ppm","CityFace.ppm","Avenue.ppm","District.ppm"};
                if(frame<4) saveFrame(names[frame],w,h);
                if(frame==2) {
                    auto saved=world->scene.camera;
                    world->scene.camera=promenadeCamera(0);
                    world->renderer.render(world->scene,w,h,world->player.clock);
                    saveFrame("Lumen.ppm",w,h);
                    world->scene.camera={{-.58f,1.62f,-2.28f},{9.7f,6.17f,-13.21f},{0,1,0},59};
                    world->renderer.render(world->scene,w,h,world->player.clock);
                    saveFrame("Veranda.ppm",w,h);
                    world->scene.camera={{-2.67f,1.19f,-7.41f},{-4.9f,1.04f,-10.75f},{0,1,0},47};
                    world->renderer.render(world->scene,w,h,world->player.clock);
                    saveFrame("Roadster.ppm",w,h);
                    world->scene.camera=saved;
                }
                if(frame==67) saveFrame("Boulevard.ppm",w,h);
                if(++frame==68) {
                    auto stream=world->city->stats();
                    std::cout<<"City cells "<<stream.resident<<" loaded "<<stream.arrivals
                        <<" evicted "<<stream.evictions<<std::endl;
                    auto pos=world->player.pos;
                    std::cout<<"Player z "<<pos.z<<std::endl;
                    if(stream.evictions<14 || pos.z>-150 || stream.resident>81 ||
                        !world->city->loaded(pos))
                        throw std::runtime_error("Missing district");
                    glfwSetWindowShouldClose(window,1);
                }
                return;
            }
            const char* names[]={"Trail.ppm","Face.ppm","Smile.ppm","Run.ppm","Blink.ppm","Walk.ppm","Walk2.ppm","Sprint.ppm","Sprint2.ppm","Dry.ppm","Shower.ppm"};
            saveFrame(names[frame],w,h);
            if(frame==0) {
                auto& camera=world->scene.camera;
                auto original=camera;
                camera={{.42f,1.03f,3.81f},{0,.64f,0},{0,1,0},44};
                world->renderer.render(world->scene,w,h,world->player.clock);
                saveFrame("Pond.ppm",w,h);
                camera=original;
                world->scene.indirectLight=false;
                world->renderer.render(world->scene,w,h,world->player.clock);
                saveFrame("Direct.ppm",w,h);
                world->scene.indirectLight=true;
            }
            if(frame==2) {
                const auto& a=world->player;
                if(!(a.leftSmile>a.rightSmile && a.smile>.8f && a.cheekRaise>.5f && a.cheekRaise<a.smile))
                    throw std::runtime_error("Smile timing failed");
            }
            if(frame==4) {
                auto& a=world->player;
                if(a.smile>.01f || a.cheekRaise>.06f || a.cheekRaise<a.smile)
                    throw std::runtime_error("Smile release failed");
                if(a.rig.material("base").expression.z<.99f)
                    throw std::runtime_error("Missing peak blink");
            }
            if(frame==3) {
                auto& camera=world->scene.camera;
                auto original=camera;
                camera.target=world->player.pos+Vec3{0,1.22f,.13f};
                camera.eye=camera.target+Vec3{-.55f,.19f,1.12f};
                camera.fov=33;
                world->renderer.render(world->scene,w,h,world->player.clock);
                saveFrame("Gear.ppm",w,h);
                camera=original;
                for(float mix:{0.f,.5f,1.f}) {
                    auto first=Motion::blend(0,mix),last=Motion::blend(.99999f,mix);
                    auto mid=Motion::blend(.5f,mix);
                    for(size_t k=0;k<first.size();k++)
                        if(!std::isfinite(last[k]) || fabsf(first[k]-last[k])>.1f)
                            throw std::runtime_error("Mocap seam failed");
                    for(int i=0;i<120;i++) {
                        auto pose=Motion::blend(i/120.f,mix);
                        for(float angle:pose)
                            if(!std::isfinite(angle) || fabsf(angle)>175)
                                throw std::runtime_error("Invalid motion sample");
                        if(pose[5]<-5 || pose[10]<-5)
                            throw std::runtime_error("Reversed knee in motion");
                    }
                    if(fabsf(first[4]-mid[4])<12) throw std::runtime_error("Missing stride");
                }
                auto& actor=world->player;
                if(actor.underlayer.size()!=12) throw std::runtime_error("Incomplete Ranger anatomy");
                for(auto name:{"base","Underlayer","female_casualsuit01"})
                    if(!actor.rig.usingRigidBlend(name)) throw std::runtime_error(std::string("Nonrigid palette ")+name);
                Scene3D anatomy;
                for(auto& section:actor.underlayer) actor.rig.setVisible(section,true);
                actor.rig.submit(anatomy,M::identity());
                for(auto& section:actor.underlayer) actor.rig.setVisible(section,false);
                if(actor.bodyCount!=27 || actor.suitCount!=15 || actor.eyeCount!=2)
                    throw std::runtime_error("Unexpected MPFB body regions");
                Scene3D probe;
                actor.rig.setVisible("base/LeftHandThumb",false);
                actor.rig.submit(probe,M::identity());
                int surfaces=0;
                for(auto& obj:probe.objects) if(obj.material.faceDetail) ++surfaces;
                if(surfaces!=2) throw std::runtime_error("Missing face or neck bind surface");
                auto hidden=probe.objects.size();
                probe.objects.clear();
                actor.rig.setVisible("base/LeftHandThumb",true);
                actor.rig.submit(probe,M::identity());
                if(probe.objects.size()!=hidden+1 || anatomy.objects.size()!=hidden+13) throw std::runtime_error("Section visibility failed");
                if(actor.pos.z>-1.9f || actor.velocity.z>-3.f)
                    throw std::runtime_error("Run test failed");
            }
            if((frame==9 && world->scene.wetness!=0) ||
               (frame==10 && (world->scene.wetness<.7f || world->scene.rainfall<.95f)))
                throw std::runtime_error("Rain transition failed");
            if(++frame==11) {
                auto& actor=world->player;
                Pose gust;
                gust.dt=.2f;
                actor.rig.evaluate(gust);
                gust.dt=1.f/60;
                gust.clothForce={3,0,0};
                for(int i=0;i<10;i++) actor.rig.evaluate(gust);
                float excursion=actor.rig.maxLockOffset();
                if(excursion<.0001f || excursion>.0131f) throw std::runtime_error("Hair response failed");
                gust.clothForce={};
                for(int i=0;i<30;i++) actor.rig.evaluate(gust);
                if(actor.rig.maxLockOffset()>.1f*excursion) throw std::runtime_error("Hair damping failed");
                actor.move({3.8f,0,0},.17f,0,0);
                if(!std::isfinite(actor.sway[2].value) || fabsf(actor.sway[0].value)<.1f ||
                   !std::isfinite(actor.clothForce.z))
                    throw std::runtime_error("Secondary motion failed");
                actor.move({},.5f,0,0);
                actor.move({},.38f,0,1,true);
                if(actor.grounded || actor.pos.y-ground(actor.pos.x,actor.pos.z)<.7f)
                    throw std::runtime_error("Jump failed");
                actor.move({},.8f,0,1);
                if(!actor.grounded || actor.anger<.9f || actor.pos.y!=ground(actor.pos.x,actor.pos.z))
                    throw std::runtime_error("Landing failed");
                bool tested=false;
                for(auto& tree:world->forest->solid) {
                    if(tree.height<8 || fabsf(tree.root.x)>30 || fabsf(tree.root.z)>30) continue;
                    actor.pos=surface(tree.root.x,tree.root.z+tree.radius+.6f);
                    actor.move({0,0,-3.8f},.23f,0,0);
                    auto d=actor.pos-tree.root;
                    if(hypotf(d.x,d.z)<tree.radius+.275f) throw std::runtime_error("Trunk collision failed");
                    tested=true;
                    break;
                }
                if(!tested) throw std::runtime_error("Missing trunk test fixture");
                actor.pos=surface(1.47f,-1.52f);
                actor.yaw=std::numbers::pi_v<float>;
                actor.move({},.65f,0,0);
                world->frame(angle,height,distance,false);
                auto& scene=world->scene;
                scene.camera.eye=actor.pos+Vec3{-1.18f,.52f,.22f};
                scene.camera.target=actor.pos+Vec3{0,.23f,0};
                std::vector<unsigned char> still;
                for(bool bend:{false,true}) {
                    scene.brush=bend;
                    world->renderer.render(scene,w,h,actor.clock);
                    auto pixels=saveFrame(bend?"Brush.ppm":"Still.ppm",w,h);
                    if(!bend) still=std::move(pixels);
                    else {
                        size_t changed=0;
                        for(size_t i=0;i<still.size();i+=3)
                            if(std::abs(int(pixels[i+1])-still[i+1])>4) changed++;
                        if(changed<still.size()/75000) throw std::runtime_error("Grass did not bend");
                    }
                }
                glfwSetWindowShouldClose(window,1);
            }
        }
    }
    void shutdown() override { world.reset(); }
};
int main(int argc,char** argv) try {
    bool direct=argc==1 && std::string_view(argv[0]).ends_with("CityRTX.exe");
    bool city=direct || (argc>1 && std::string_view(argv[1])=="--city");
    if(city && !direct) { ++argv; --argc; }
    bool capture=argc>1 && std::string_view(argv[1])=="--capture";
    bool portraitBench=argc>1 && std::string_view(argv[1])=="--benchmark-portrait";
    bool longRun=argc>1 && std::string_view(argv[1])=="--benchmark-route";
    bool benchmark=longRun || portraitBench || (argc>1 && std::string_view(argv[1])=="--benchmark");
    std::string_view mode=argc>1?argv[1]:"";
    Reel reel=city && mode=="--avenue-reel"?Reel::Avenue:mode=="--gear-reel"?Reel::Gear:mode=="--gait-reel"?Reel::Gait:mode=="--weather-reel"?Reel::Weather:mode=="--walk-reel"?Reel::Walk:mode=="--reel"?Reel::Showcase:
              !city && mode=="--pond-reel"?Reel::Pond:!city && mode=="--probe-reel"?Reel::Probe:Reel::None;
    Trail game(capture,benchmark,reel,portraitBench,longRun,city);
    game.physicsCheck=city && mode=="--physics-check";
    game.preview=mode=="--preview";
    game.trafficTest=city && mode=="--traffic-test";
    game.switchTest=city && mode=="--switch-test";
    game.motionTest=city && (mode=="--motion-test" || game.trafficTest || game.switchTest);
    game.native=direct;
    game.startGI=city && !game.switchTest && !game.physicsCheck && !capture && !benchmark && reel==Reel::None;
    for(int i=1;i<argc;i++){
        std::string_view arg=argv[i];
        if(city && arg=="--native")game.native=true;
        if(city && arg=="--gi")game.startGI=true;
        if(city && arg=="--dxr"){
            if(!Renderer3D::supportsDxr()) throw std::runtime_error("DXR 1.1 unavailable. Use --gi or --smooth.");
            game.startDXR=true;game.startGI=false;
        }
        if(city && arg=="--smooth"){game.startDXR=false;game.startGI=false;}
        if(arg=="--performance")game.performance=true;
    }
    bool movie=reel!=Reel::None;
    Application app(game,movie?640:1152,movie?360:648,!capture && !benchmark && !movie && !game.motionTest && !game.physicsCheck);
    app.run();
} catch(const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
