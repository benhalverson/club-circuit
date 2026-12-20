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
            assert((u.Hub(Suspension(i).lower)-u.arm.Move(g.lower)).Length()<1e-7);
        }
    }
    return result;
}

static void checkSteeringStops()
{
    for (bool plate:{false,true})
    {
        Setup car;
        if (plate) car.suspension.geometry.plateOffset=-2;
        else car.suspension.geometry.wheel[0].plateSpace=4;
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

int main()
{
    Setup car;
    checkSteeringStops();
    auto& s=car.suspension;
    const auto stock=measure(car);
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
