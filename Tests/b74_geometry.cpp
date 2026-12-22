// Build with g++ -std=c++17 -O2 Tests/b74_geometry.cpp
#include "../Source/RCRacingPractice/B74Settlement.h"
#include <cassert>
#include <iostream>

using namespace B74;

static Reading measure(const Setup& car)
{
    Reading result;
    assert(Settle(car,result));
    for (int i=0;i<4;++i)
    {
        const auto& s=car.suspension;
        const auto& u=result.pose.Wheel(i);
        assert(std::abs((u.Carrier(s.Resolve(i).upper)-s.Mount(i)).Length()-s.corner[i].length)<1e-6);
        assert(std::isfinite(Reaction(i,s,u).centerHeight));
        assert(result.load[i]>0);
        const auto axis=Axle(u);
        assert(std::abs(std::atan2(-axis.x,axis.y)/Rad-u.yaw)<1e-8);
        if (i>=2)
        {
            const auto g=s.Resolve(i);
            assert((u.Hub(g.upper)-u.Carrier(g.upper)).Length()<1e-7);
            assert((u.Hub(Suspension(i).lower)-u.arm.Move(g.lower+g.pin*s.geometry.wheel[i].hub)).Length()<1e-7);
        }
    }
    return result;
}

static void checkInstalledGeometry()
{
    Setup car;
    auto& s=car.suspension;
    auto& rear=s.geometry.wheel[2];
    rear.hub=-2;
    const auto spaced=measure(car).pose.rear[0];
    assert((spaced.Hub(Suspension(2).center)-spaced.center).Length()<1e-7);
    assert(std::abs((spaced.Hub(Suspension(2).lower)-spaced.arm.Move(s.Resolve(2).lower)).Length()-2)<1e-7);
    s.IslandGeometry();
    const auto island=measure(car);
    for (int i:{2,3})
    {
        const auto ref=Suspension(i),g=s.Resolve(i);
        const auto& wheel=island.pose.Wheel(i);
        for (double end:{-20.,20.})
        {
            auto point=g.Installed(ref.hinge+ref.pin*end);
            assert((wheel.arm.Move(point)-(g.hinge+g.pin*end)).Length()<1e-7);
        }
        assert(std::abs((g.lower-g.hinge).Dot(g.pin)-(ref.lower-ref.hinge).Dot(ref.pin))<1e-7);
        assert(std::abs((g.foot-g.lower).Length()-(ref.foot-ref.lower).Length())<1e-7);
        assert((g.Installed(ref.lower)-g.lower).Length()<1e-7);
    }
    rear.outerSpace=0;
    const auto bare=s.Resolve(2).upper;
    rear.outerSpace=2;
    const auto stack=s.Resolve(2).upper-bare;
    assert(std::abs(stack.Length()-2)<1e-6 && stack.z>1.99 && std::abs(stack.x)<.1);
    rear.linkSpace+=1;
    const auto mount=s.Resolve(2).upper-bare-stack;
    assert(mount.y>.99 && std::abs(mount.z)<.001);
    for (int i:{0,1})
    {
        auto& front=s.geometry.wheel[i];
        const auto plate=s.PlateBall(i);
        front.plateSpace=4;
        const auto spacer=s.PlateBall(i)-plate;
        assert(std::abs(spacer.Length()-4)<1e-7 && spacer.z>3.8 && spacer.x<-1.1);
        front.reversePlate=true;
        assert((s.PlateBall(i)-plate+spacer).Length()<1e-7);
    }
}

static void checkHardware()
{
    Setup car;
    auto& s=car.suspension;
    auto& h=s.geometry.hardware[0];
    const auto stock=measure(car);
    h.armDrop=.5;
    assert(std::abs(measure(car).height[0]-stock.height[0])>.1);
    assert(s.Resolve(0).foot.z==Suspension(0).foot.z-.5);
    h.armDrop=0;
    h.towerLift=.5;
    assert(std::abs(measure(car).height[0]-stock.height[0])>.1);
    assert(s.Resolve(0).top.z==Suspension(0).top.z+.5);
    h.towerLift=0;
    for (int i=0;i<4;++i)
    {
        auto& hardware=s.geometry.hardware[i/2];
        const auto& wheel=stock.pose.Wheel(i);
        hardware.diff=0;
        const auto kit=FittedShaft(i,s,wheel);
        hardware.diff=i<2?2:3;
        const auto raised=FittedShaft(i,s,wheel);
        assert(std::abs(raised.inner.z-kit.inner.z-hardware.diff)<1e-7);
        // At stock ride height the front outdrive starts above the
        // outer joint, the rear slightly below it.
        assert(i<2 ? raised.JointDegrees()>kit.JointDegrees() : raised.JointDegrees()<kit.JointDegrees());
        assert(std::abs(kit.ShaftRoll(.7)-.7)>1e-6);
        hardware.shaft="DCV";
        const auto dcv=FittedShaft(i,s,wheel);
        assert(dcv.JointDegrees()==raised.JointDegrees()*.5 && dcv.ShaftRoll(.7)==.7);
        hardware.shaft="CVA";
    }
}

static void checkSteeringStops()
{
    for (bool plate:{false,true})
    {
        Setup car;
        if (plate) car.suspension.geometry.plateOffset=-2;
        else
        {
            car.suspension.geometry.wheel[0].plateSpace=4;
            car.suspension.geometry.wheel[0].toe=-4;
        }
        const auto rest=measure(car);
        double lock=0;
        for (int hz:{30,60,120,240})
        {
            Steering servo;
            auto hold=[&](double request){
                for (int j=0;j<hz/4;++j)
                {
                    servo.Step(1./hz,request,car,rest.travel[0],rest.travel[1]);
                    assert(!servo.failed && servo.pose.error<.001);
                }
            };
            hold(-1);
            assert(servo.stopped && servo.target<servo.angle && servo.angle<-5);
            assert(servo.pose.front[0].yaw<-20);
            if (lock) assert(std::abs(servo.angle-lock)<.002);
            lock=servo.angle;
            hold(0);
            assert(!servo.stopped && servo.angle==0);
            hold(1);
            assert(servo.angle>5);
        }
    }
}

// Vary all four traces independently. Reuse the servo so that a stop at
// one suspension position also has to release at the next position.
static void checkTravelEnvelope(const Setup& car)
{
    const auto samples={-Droop,-8.,-4.,0.,4.,Bump};
    Steering servo;
    for (double fl:samples) for (double fr:samples)
    for (double rl:samples) for (double rr:samples)
    {
        const double trace[4]={fl,fr,rl,rr};
        double travel[4];
        ShockStop stops[4];
        for (double command:{0.,-1.,1.,0.})
        {
            servo.StepWithSolver(1./30,command,car,Source::Local,[&](double shaft,Pose& pose){
                return Fit(pose,car,shaft,servo.cal,trace,travel,Z,stops);
            });
            assert(!servo.failed && servo.pose.error<.001);
            for (int i=0;i<4;++i)
            {
                assert(travel[i]>=-Droop && travel[i]<=Bump);
                const auto gap=Contact(servo.pose.Wheel(i)).z-trace[i];
                if (stops[i].extended)
                    assert(gap>0 && SupportedLoad(100,500,true,stops[i].extended)==0);
                else assert(std::abs(gap+stops[i].overrun)<.0002);
            }
        }
    }
}

static void checkIslandAlignment()
{
    Setup car;
    auto& s=car.suspension;
    s.geometry.wheel[2].toe=1;
    s.IslandGeometry();
    Reading r;
    assert(Adjust(car,r,0,0,Field::Toe,0));
    for (int i:{0,1}) assert(std::abs(r.Toe(i))<.002 && s.corner[i].collar==0);
    assert(MatchIslandAlignment(car));
    r=measure(car);
    checkTravelEnvelope(car);
    for (int i=0;i<4;++i)
    {
        assert(std::abs(r.height[i]-11)<.005 && std::abs(r.camber[i]+2)<.005);
        if (i<2) assert(std::abs(r.Toe(i))<.005);
    }
    assert(s.geometry.wheel[2].toe==1);
    const double right=s.geometry.wheel[1].toe;
    assert(Adjust(car,r,0,1,Field::Toe,.6));
    assert(std::abs(r.Toe(0)-.6)<.002 && s.geometry.wheel[1].toe==right);
    assert(!Adjust(car,r,0,0,Field::Toe,90));
    assert(s.geometry.wheel[1].toe==right);
}

// Exercise the same contact and stop calculation used for every servo trial
// on the car, including a suspension change between commands.
static void checkTravelStops()
{
    Setup car;
    auto& s=car.suspension;
    auto& fl=s.geometry.wheel[0];
    double trace[4]={-4,-4,-4,-4},travel[4];
    ShockStop stops[4];
    Steering servo;
    auto step=[&](double request) {
        servo.StepWithSolver(1./60,request,car,Source::Local,[&](double shaft,Pose& candidate){
            return Fit(candidate,car,shaft,servo.cal,trace,travel,Z,stops);
        });
        assert(!servo.failed && servo.pose.error<.001);
    };
    fl.outer=3;
    s.corner[0].collar=1;
    measure(car);
    checkTravelEnvelope(car);
    trace[0]=-8;
    step(0);
    assert(Contact(servo.pose.front[0]).z>trace[0]+1);
    assert(stops[0].extended && travel[0]==-Droop);
    const double preload=Spring(0,travel[0],s.corner[0].collar,s.shocks[0],&s);
    assert(preload>0);
    const double load=SupportedLoad(80,100*preload-80,true,stops[0].extended);
    assert(load==0 && BarTransfer(40,load,300)==0);
    trace[0]=-4;
    step(0);
    assert(!stops[0].extended && SupportedLoad(80,20,true,stops[0].extended)==100);

    car={};
    s.geometry.plateOffset=-3;
    fl.rackHole=2;
    fl.plateSpace=4;
    double freeTravel[4];
    Pose direct;
    // Cover 4 mm on the board and 4 mm added to the reference stack.
    // With the inclined plate stud, the free fit fails at -6 trim.
    for (double rack:{4.,Alignment::RackStack+4})
    for (double trim:{0.,-6.})
    {
        fl.rackSpace=rack;
        fl.toe=trim;
        measure(car);
        if ((rack==4 && trim==0) || (rack>4 && trim==-6)) checkTravelEnvelope(car);
        trace[0]=-4;
        step(0);
        trace[0]=Bump;
        if (rack>4 && trim==-6) assert(!Fit(direct,car,0,servo.cal,trace,freeTravel));
        step(0);
        assert(servo.angle==0 && travel[0]==Bump && stops[0].overrun>0);
        assert(Solve(direct,servo.cal,false,0,Bump,travel[1],s,travel[2],travel[3]));
        assert(std::abs(servo.pose.front[0].yaw-direct.front[0].yaw)<.001);
    }

    fl.rackHole=1;
    fl.toe=-4;
    measure(car);
    step(0);
    assert(servo.angle==0 && travel[0]==Bump);
    // A larger trim pushes neutral outside the feasible interval at bump.
    fl.toe=-10;
    measure(car);
    assert(!Solve(direct,servo.cal,false,0,Bump,-4,s,-4,-4));
    trace[0]=-4;
    step(1);
    step(1);
    const double last=servo.angle;
    trace[0]=Bump;
    step(0);
    assert(servo.stopped && servo.angle>0 && servo.angle<last);
    assert(travel[0]==Bump && stops[0].bottom);
    const double limit=servo.angle;
    servo={};
    step(0);
    assert(servo.stopped && std::abs(servo.angle-limit)<.001);
    step(0);
    trace[0]=-4;
    step(0);
    assert(!servo.stopped && servo.angle==0);
}

int main()
{
    Setup car;
    checkInstalledGeometry();
    checkHardware();
    checkIslandAlignment();
    checkTravelStops();
    checkSteeringStops();
    auto& s=car.suspension;
    const auto stock=measure(car);
    checkTravelEnvelope(car);
    auto& rear=s.geometry.wheel[2];
    rear.outer=3;
    rear.forward.up=2;
    rear.aft.up=-2;
    rear.hex=9;
    rear.toe=1;
    auto ref=measure(car);
    assert(std::abs(ref.pose.rear[0].yaw-1)<1e-8);
    assert(std::abs((ref.pose.rear[0].Hub(Suspension(2).center)-ref.pose.rear[0].center).Length()-3)<1e-8);
    s.ResetGeometry();
    assert(std::abs(stock.height[0]-12.9921)<.001);
    for (int i=0;i<4;++i)
    {
        for (bool forward:{false,true})
        for (int x=-2;x<=2;++x)
        for (int z=-2;z<=2;++z)
        {
            auto& w=s.geometry.wheel[i];
            (forward?w.forward:w.aft)={double(x),double(z)};
            auto g=s.Resolve(i);
            assert(std::abs(g.pin.Length()-1)<1e-9);
            measure(car);
            s.ResetGeometry();
        }
        for (int hole=1;hole<=3;++hole)
        {
            auto& w=s.geometry.wheel[i];
            w.outer=hole;
            w.outerSpace=1;
            if (i>=2) w.inner=hole;
            else s.front[i]={hole-1,1};
            auto a=measure(car);
            w.reverseOuter=true;
            auto b=measure(car);
            assert(std::abs(a.camber[i]-b.camber[i])>.001);
            s.ResetGeometry();
        }
    }
    auto& g=s.geometry;
    for (auto& w:g.wheel) w.toe=1;
    auto toe=measure(car);
    assert(toe.pose.front[0].yaw>.8 && toe.pose.front[1].yaw<-.8);
    assert(toe.pose.rear[0].yaw==1 && toe.pose.rear[1].yaw==-1);
    s.ResetGeometry();
    for (int i:{0,1})
    {
        g.wheel[i].hex+=1;
        g.wheel[i].shim=1;
    }
    const auto wide=measure(car);
    assert(wide.pose.front[1].center.y-stock.pose.front[1].center.y>.9);
    // The hinge moves exactly 1 mm. The fixed tie rod also turns the hub.
    assert(s.Resolve(0).hinge.x-Suspension(0).hinge.x==1);
    assert(wide.pose.front[0].center.x-stock.pose.front[0].center.x>.8);
    s.ResetGeometry();
    for (int i:{0,1})
    {
        auto& w=g.wheel[i];
        for (int caster=8;caster<=10;++caster)
        for (int rack=1;rack<=2;++rack)
        {
            w.caster=caster;
            w.rackHole=rack;
            w.rackSpace=1;
            w.plateSpace=.5;
            w.inner=2;
            const auto result=measure(car);
            assert(std::abs(result.pose.front[i].yaw-stock.pose.front[i].yaw)>.01);
            assert(std::abs(result.pose.front[i].steer.axis.x-stock.pose.front[i].steer.axis.x)<.03);
        }
        s.ResetGeometry();
    }
    for (int i:{0,1})
    {
        g.wheel[i].forward={1,1};
        g.wheel[i].aft={-1,-1};
    }
    assert(s.PinYaw(0)==-s.PinYaw(1));
    assert(s.Resolve(0).pin.z>Suspension(0).pin.z);
    assert(s.Insert(0,true).y==-s.Insert(1,true).y);
    s.ResetGeometry();
    for (int axle=0;axle<=3;++axle)
    {
        g.wheel[2].axle=axle;
        g.wheel[3].axle=axle;
        assert(s.Resolve(2).center.z==Suspension(2).center.z+axle-3);
        measure(car);
    }
    s.ResetGeometry();
    assert(g.hardware[0].BarScale(false)==1);
    g.hardware[0].bar=0;
    assert(g.hardware[0].BarScale(false)==0);
    g.hardware[0].bar=2;
    assert(BarTransfer(5*g.hardware[0].BarScale(false),3,4)==4);
    auto fitted=s.corner[0];
    s.IslandGeometry();
    assert(s.corner[0].collar==fitted.collar && s.corner[0].length==fitted.length);
    assert(g.hardware[0].bar==1.7 && g.hardware[1].bar==1.9);
    assert(g.wheel[2].forward.up==2 && g.wheel[3].aft.up==-2);
    assert(g.hardware[1].forwardBlock=="#92260 LRC");
    auto island=measure(car);
    auto aligned=FactoryAlignment(car);
    measure(aligned);
    assert(aligned.suspension.geometry.hardware[0].bar==1.7);
    assert(aligned.suspension.geometry.hardware[1].arm==g.hardware[1].arm);
    assert(aligned.suspension.geometry.plateOffset==2);
    assert(aligned.suspension.geometry.wheel[2].forward.up==2);
    assert(aligned.suspension.geometry.wheel[3].outerSpace==2);
    for (double angle:{-14.,0.,13.})
    for (double travel:{-Droop,0.,Bump})
    {
        Pose p;
        assert(Solve(p,Calibration{},false,angle,travel,-travel*.7,s,travel,-travel*.7));
        assert(p.error<.001);
    }
    assert(island.camber[0]!=stock.camber[0]);
    s.ResetGeometry();
    assert(measure(car).height[0]==stock.height[0]);
    std::cout<<"B74 GEOMETRY BENCH PASSED\n";
}
