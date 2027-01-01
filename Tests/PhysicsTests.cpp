#include <atlas/physics/BodyTrauma.hpp>
#include <atlas/physics/CrushFrame.hpp>
#include <atlas/physics/PhysicsWorld.hpp>
#include <iostream>
using namespace atlas;
#define CHECK(x) do { if(!(x)) throw std::runtime_error(#x); } while(0)
int main() {
    {
        BodyTrauma body;
        CHECK(bodyRegion("LeftForeArm")==Region::LeftArm && bodyRegion("RightFoot")==Region::RightLeg);
        CHECK(!body.hit(Region::Head,5) && body.pain()==0);
        CHECK(!body.hit(Region::LeftArm,145) && body.mobility()==1);
        CHECK(!body.hit(Region::RightLeg,180) && body.mobility()<.65f);
        CHECK(body.severity(Region::LeftLeg)==0);
        CHECK(body.hit(Region::Chest,530) && !body.canStand());
        body.advance(4);
        CHECK(body.canStand() && body.mobility()<1);
        body.advance(70);
        CHECK(body.mobility()==1);
        body.reset();
        CHECK(body.pain()==0);
    }
    {
        PhysicsWorld sim;
        auto id=sim.sedan({},0);
        auto frame=std::make_shared<CrushFrame>();
        sim.fitCarNodes(id,frame,0,1460);
        CHECK(sim.wear(id).engineLoss==0);
        sim.puncture(id,2,2);
        sim.step(.1f);
        CHECK(std::abs(sim.wear(id).deflation[2]-.2f)<.001f && sim.wear(id).deflation[1]==0);
        frame->strike({.89f,0,-1.45f},{-.6f,0,1},110000);
        for(int i=0;i<70;i++) sim.step(1.f/120);
        auto damage=sim.wear(id);
        CHECK(damage.deflation[2]==1 && damage.deflation[3]==0);
        CHECK(damage.deflation[1]>0);
        std::cout<<"Strut "<<damage.suspensionLoss[1]<<" flat "<<damage.deflation[1]<<std::endl;
        for(auto toe:damage.toeRadians) std::cout<<"toe "<<toe<<std::endl;
        CHECK(damage.suspensionLoss[1]>0 && damage.suspensionLoss[1]<=1);
        CHECK(damage.suspensionLoss[3]==0);
        int ticks=0;
        sim.step(1.f/30,[&](float h){CHECK(std::abs(h-1.f/120)<1e-6f);++ticks;});
        CHECK(ticks==4 && sim.wear(id).suspensionLoss[1]>=damage.suspensionLoss[1]);
        CHECK(std::abs(damage.toeRadians[1])>.001f);
        CHECK(std::abs(damage.toeRadians[3])<.001f);
        CHECK(damage.mountOffset[1].dot(damage.mountOffset[1])<=.02251f);
    }
    {
        PhysicsWorld sim;
        auto id=sim.sedan({},0);
        auto frame=std::make_shared<CrushFrame>();
        sim.fitCarNodes(id,frame,0,1460);
        frame->strike({0,-.12f,2.05f},{0,0,-1},45000);
        for(int i=0;i<40;i++) sim.step(1.f/120);
        CHECK(sim.wear(id).coolant==1);
        frame->strike({0,-.12f,-2.05f},{0,0,1},9000);
        for(int i=0;i<60;i++) sim.step(1.f/120);
        auto dent=sim.wear(id);
        std::cout<<"Radiator "<<dent.radiatorDamage<<" power loss "<<dent.engineLoss<<std::endl;
        CHECK(dent.engineLoss<1 && dent.radiatorDamage>0 && dent.coolant<1 && dent.overheat==0);
        sim.drive(id,1,0,0,0);
        for(int i=0;i<240;i++) sim.step(.1f);
        auto hot=sim.wear(id);
        CHECK(hot.coolant==0 && hot.overheat==1 && hot.engineLoss==1);
    }
    {
        CHECK(!CrushFrame::paneFails({0,.3f,0},{.3f,0,0}));
        CHECK(CrushFrame::paneFails({0,.3f,0},{0,.32f,0}));
        CHECK(CrushFrame::paneFails({0,.3f,0},{0,.28f,0}));
        CrushFrame frame;
        Vec3 front{.88f,0,-2.19f};
        CHECK(!frame.advance(.016f));
        frame.strike(front,{0,0,1},95000);
        for(int i=0;i<50;i++) frame.advance(1.f/60);
        auto dent=frame.displacement(front);
        CHECK(dent.z>.045f && dent.dot(dent)<.70f);
        CHECK(std::abs(frame.displacement({0,-.45f,0}).z)<.001f);
        CHECK(!frame.advance(.1f));
    }
    const BodyOptions fixed{BodyMotion::Static};
    {
        PhysicsWorld sim;
        auto support=sim.box({0,2,0},{.1f,1,.1f},fixed);
        auto panel=sim.partBox({.55f,2,0},{1,.1f,.1f},{materials::wood});
        CHECK(std::abs(sim.massKg(panel)-6)<.001f);
        auto bolt=sim.fasten(support,panel,{.05f,2,0},{.strength={120,80}});
        for(int i=0;i<20;i++) sim.step(1.f/120);
        auto load=sim.load(bolt);
        // F=mg, moment at pivot = mg * half-length.
        std::cout<<"Cantilever N "<<load.forceN<<" Nm "<<load.torqueNm<<std::endl;
        CHECK(load.attached && std::abs(load.forceN-58.86f)<.5f && std::abs(load.torqueNm-29.43f)<.5f);
        sim.configurePart(panel,{materials::aluminium,3});
        sim.step(.05f);
        CHECK(std::abs(sim.load(bolt).forceN-29.43f)<.5f);
        CHECK(std::abs(sim.massKg(panel)-3)<.001f);
        sim.setStrength(bolt,{120,12});
        sim.step(1.f/60);
        CHECK(!sim.load(bolt).attached && sim.load(bolt).damage==1);
        sim.remove(support);
        CHECK(!sim.hasJoint(bolt) && sim.contains(panel));
        auto ball=sim.partSphere({0,4,0},.1f,{materials::rubber});
        CHECK(std::abs(sim.massKg(ball)-4.60767f)<.001f);
        bool rejected=false;
        try {sim.partBox({},{1,1,1},{materials::wood,-1});} catch(const std::invalid_argument&) {rejected=true;}
        CHECK(rejected);
    }
    {
        PhysicsWorld sim;
        auto support=sim.box({0,2,0},{.1f,1,.1f},fixed);
        auto part=sim.childBox(support,{0,-.8f,0},{.2f,.2f,.2f},{materials::steel,10});
        auto joint=sim.fasten(support,part,{0,1.5f,0},{.strength={125,0,.12f}});
        sim.step(.05f);
        CHECK(sim.load(joint).attached && sim.load(joint).damage>0);
        for(int i=0;i<70;i++) sim.step(1.f/120);
        CHECK(!sim.load(joint).attached && sim.position(part).y<1.17f);
    }
    {
        PhysicsWorld sim;
        auto frame=sim.box({0,1,0},{.1f,2,.1f},fixed);
        auto door=sim.childBox(frame,{.56f,0,0},{1,1.8f,.05f},{materials::wood,14});
        auto pin=sim.fasten(frame,door,{.05f,1,0},{Fastener::Type::Hinge,{}, {0,1,0},0,65,2});
        sim.driveHinge(pin,90,120);
        for(int i=0;i<180;i++) sim.step(1.f/120);
        CHECK(std::abs(sim.hingeDegrees(pin)-65)<1);
        sim.driveHinge(pin,0,120);
        for(int i=0;i<180;i++) sim.step(1.f/120);
        CHECK(std::abs(sim.hingeDegrees(pin))<1);
        sim.release(pin);
        CHECK(!sim.load(pin).attached && sim.load(pin).damage==0);
        sim.remove(door);
        CHECK(!sim.hasJoint(pin));
    }
    {
        PhysicsWorld sim;
        sim.box({0,-.5f,0},{80,1,80},fixed);
        auto car=sim.sedan({0,0,6},0,19);
        auto skin=std::make_shared<CrushFrame>();
        sim.fitCarNodes(car,skin,0,1460);
        sim.box({.69f,1,0},{.22f,2,.3f},fixed);
        bool right=false,left=false;
        for(int i=0;i<100;i++) {
            sim.step(1.f/120);
            for(auto& hit:sim.impacts()) {
                int n=hit.a==car?hit.nodeA:hit.b==car?hit.nodeB:-1;
                if(n<0 || hit.speed<10) continue;
                right|=n%3==2;
                left|=n%3==0;
            }
        }
        CHECK(right && !left && skin->revision>0);
        CHECK(skin->offset(2).z>skin->offset(0).z);
        sim.remove(car);
        sim.step(.05f);
    }
    for(float speed:{2.f,14.f}) {
        PhysicsWorld sim;
        sim.box({0,-.5f,0},{80,1,80},fixed);
        BoxPart post[]={{{0,3,0},{.1f,3,.1f}},{{1,6,0},{1,.1f,.1f}}};
        auto pole=sim.breakaway({},post,92,1750);
        sim.sedan({0,0,3},0,speed);
        for(int i=0;i<95;i++) sim.step(1.f/120);
        CHECK(sim.mounted(pole)==(speed<3));
        sim.remove(pole);
        CHECK(!sim.mounted(pole));
    }
    {
        PhysicsWorld sim;
        sim.box({0,-.5f,0},{200,1,200},fixed);
        auto car=sim.sedan({},0);
        for(int i=0;i<90;i++) sim.step(1.f/60);
        CHECK(std::abs(sim.position(car).y-.65f)<.08f);
        for(int i=0;i<4;i++) CHECK(std::abs(sim.wheel(car,i).at(1,3)-.327f)<.04f);
        sim.drive(car,1,0,0);
        for(int i=0;i<120;i++) sim.step(1.f/60);
        std::cout<<"car speed "<<sim.velocity(car).z<<std::endl;
        CHECK(sim.velocity(car).z<-3);
        sim.drive(car,0,.4f,0);
        for(int i=0;i<45;i++) sim.step(1.f/60);
        CHECK(sim.position(car).x>.1f);
        sim.drive(car,0,0,1);
        for(int i=0;i<180;i++) sim.step(1.f/60);
        CHECK(sim.velocity(car).dot(sim.velocity(car))<.5f);
        sim.remove(car);
        auto a=sim.limb({0,2,0},{0,1.6f,0},.1f,9,{});
        auto b=sim.limb({0,1.6f,0},{0,1.2f,0},.08f,5,{},a);
        sim.joint(a,b,{0,1.6f,0},{0,1,0},40,10,40);
        sim.impulse(a,{12,0,0});
        bool hitGround=false;
        for(int i=0;i<180;i++) {
            sim.step(1.f/60);
            for(auto hit:sim.impacts()) if(hit.energy>2) hitGround=true;
        }
        CHECK(hitGround);
        auto d=sim.position(a)-sim.position(b);
        CHECK(d.dot(d)<.18f && sim.position(b).y>.04f);
        sim.remove(a); sim.remove(b);
    }
    {
        PhysicsWorld sim({0,0,0});
        auto a=sim.limb({-.4f,1,0},{-.4f,1.3f,0},.09f,3,{27,0,0});
        auto b=sim.limb({.4f,1,0},{.4f,1.3f,0},.09f,3,{-27,0,0},a);
        for(int i=0;i<30;i++) {
            sim.step(1.f/120);
            CHECK(sim.position(b).x-sim.position(a).x>.176f);
        }
        CHECK(sim.position(b).x-sim.position(a).x>.15f);
        auto car=sim.sedan({10,0,0},0);
        auto tire=sim.detachWheel(car,0);
        sim.step(.05f);
        CHECK(sim.position(tire).x<9);
        Vec3 points[]={{-1,-.4f,-1},{1,-.4f,-1},{-1,-.4f,1},{1,-.4f,1},{0,.6f,0}};
        sim.reshapeCar(car,points,1439);
        CHECK(!sim.ray({10,2,-1.8f},{10,-2,-1.8f}));
        CHECK(sim.ray({10,2,0},{10,-2,0})->body==car);
    }
    PhysicsWorld world;
    Vec3 floor[]={{-10,0,-10},{-10,0,10},{10,0,-10},{10,0,10}};
    unsigned triangles[]={0,1,2,1,3,2};
    auto ground=world.terrain(floor,triangles);
    auto ball=world.sphere({0,5,0},.2f,{.mass=2,.continuous=true,.velocity={0,-120,0}});
    auto cube=world.box({2,1,0},{1,1,1});
    auto top=world.box({2,2.4f,0},{1,1,1});
    Vec3 points[]={{-.3f,0,-.3f},{-.3f,0,.3f},{.3f,0,.3f},{.3f,0,-.3f},{0,.6f,0}};
    auto hull=world.convex({4,2,0},points);
    for(int i=0;i<180;i++) world.step(1.f/60);
    CHECK(std::abs(world.position(ball).y-.2f)<.03f);
    CHECK(std::abs(world.position(top).y-1.5f)<.05f);
    CHECK(std::abs(world.position(hull).y)<.05f);
    CHECK(world.model(cube).at(0,3)>1.9f);
    auto hit=world.ray({0,3,0},{0,-1,0});
    CHECK(hit && hit->body==ball && std::abs(hit->distance-2.6f)<.03f);
    world.impulse(ball,{0,8,0});
    CHECK(std::abs(world.velocity(ball).y-4)<.02f);
    world.remove(ball);
    CHECK(!world.contains(ball));
    CHECK(world.ray({0,3,0},{0,-1,0})->body==ground);
    auto actor=world.capsule({-3,1,0},.3f,1.8f,{BodyMotion::Kinematic});
    auto prop=world.box({-2,.3f,0},{.5f,.5f,.5f});
    world.move(actor,{-2,1,0});
    world.step(.1f);
    CHECK(world.position(prop).x>-1.8f);
    world.step(.1f);
    CHECK(std::abs(world.position(actor).x+2)<.01f);
    world.teleport(actor,{0,2,0});
    CHECK(world.position(actor).y==2);
    bool rejected=false;
    try {world.position(ball);} catch(const std::out_of_range&) {rejected=true;}
    CHECK(rejected);
    PhysicsWorld other;
    CHECK(!other.contains(cube));
    auto spin=other.box({0,2,0},{1,1,1});
    other.impulse(spin,{1,0,0},Vec3{0,2.4f,0});
    other.step(.05f);
    CHECK(std::abs(other.model(spin).at(0,1))>.01f);
    for(int hz:{30,60,144}) {
        PhysicsWorld sim;
        auto free=sim.sphere({0,10,0},.1f);
        for(int i=0;i<hz;i++) sim.step(1.f/hz);
        CHECK(std::abs(sim.position(free).y-5.14f)<.04f);
    }
    std::cout<<"Physics checks passed\n";
}
