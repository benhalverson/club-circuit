#include "../Source/RCRacingPractice/B74Settlement.h"
#include "../Source/RCRacingPractice/B74Pass.h"
#include <cassert>
#include <iostream>

using namespace B74;
bool near(double a,double b) { return std::abs(a-b)<1.e-6; }

int main()
{
    Setup s;
    auto& p=s.power;
    auto full=[&](double rpm=0) { return Powertrain{}.Step(p,.01,1,0,false,rpm); };
    const double ratios[]={7.5,7.2,72.*2.5/26,72.*2.5/27};
    double previousTorque=100, previousRPM=0;
    for (int i=0;i<4;++i)
    {
        p.gear.pinion=i+24;
        auto out=full();
        assert(near(p.gear.Ratio(),ratios[i]));
        double torque=out.peakTorque*.88*p.gear.Ratio();
        assert(torque<previousTorque && out.WheelRPM(p)>previousRPM);
        assert(near(p.gear.Rollout()*p.gear.Ratio(),65*3.141592653589793));
        previousTorque=torque;
        previousRPM=out.WheelRPM(p);
    }
    p.gear={};
    assert(full().rpmLimit==19000 && near(full().peakTorque,.18));
    p.motor.wind=21.5;
    assert(full().rpmLimit<19000);
    p.motor.wind=17.5;
    p.motor.timing=35;
    assert(full().rpmLimit>19000);
    p.motor.timing=30;
    p.esc.boost=10;
    assert(full().rpmLimit==19000 && full(10000).rpmLimit>19000);
    p.esc.boost=-1;
    p.esc.turbo=10;
    assert(full().rpmLimit>19000 && p.motor.timing==30);
    p.esc={};
    p.battery.volts=8.4;
    assert(full().rpmLimit>19000);
    p.battery.volts=7.4;
    p.battery.resistance=10;
    assert(near(full().volts,7) && full().rpmLimit<19000 && full(19000).volts==7.4);
    p.battery={};
    p.esc.brake=50;
    p.esc.drag=5;
    p.radio.brakeEPA=50;
    p.radio.throttleEPA=40;
    assert(near(full().throttle,.4));
    Powertrain esc;
    assert(esc.Step(p,.01,1,0,true,0).throttle==1);
    assert(near(esc.Step(p,.01,0,1,false,0).brake,.25));
    assert(near(esc.Step(p,.01,0,1,true,0).brake,.5));
    assert(near(esc.Step(p,.01,0,0,false,0).brake,.05));
    p.radio={};
    p.esc.punch=20;
    assert(near(full().throttle,.02));
    p.esc.punch=-1;
    p.esc.response=100;
    assert(near(full().throttle,1-std::exp(-.1)));

    Reading a,b;
    assert(Settle(s,a));
    assert(near(PackCenter(p).x,-53.785013) && near(PackCenter(p).y,29.983125));
    assert(near(Weigh(p).grams,1620) && near(Weigh(p).inertiaDelta.Length(),0));
    p.battery.offset=-4.2;
    assert(!Settle(s,b));
    p.battery.offset=Battery::Rear;
    assert(Settle(s,b) && b.load[0]+b.load[1]<a.load[0]+a.load[1]);
    assert(near(Weigh(p).grams,1620) && Weigh(p).inertiaDelta.y>0);
    a=b;
    p.weights[0]={8,-30};
    assert(Settle(s,b) && near(Weigh(p).grams,1628));
    assert(b.load[3]>a.load[3] && b.height[3]<a.height[3] && Weigh(p).inertiaDelta.x>0);
    p.weights[1]={5,-19};
    assert(!Settle(s,b));
    p.weights[1].x=-18;
    assert(Settle(s,b));
    p.weights[1]={10,0,1};
    assert(Settle(s,b) && TileCenter(p,p.weights[1]).y<0);
    auto fixed=TileCenter(p,p.weights[1]);
    p.battery.offset=-2;
    assert(near((fixed-TileCenter(p,p.weights[1])).Length(),0));
    p.weights[1].x=7;
    assert(!Settle(s,b));
    p.weights[1]={};
    p.battery.offset=1;
    assert(!Settle(s,b));

    for (TestMode mode:{Acceleration,Braking,Coast})
    {
        Pass pass;
        pass.mode=mode;
        pass.Sample(.1,0,0,0,0,1,1);
        pass.Sample(1,4,0,6,8000,1,1);
        pass.Sample(1,8,0,10,12000,1,1);
        assert(near(pass.data[Five],1.25) && near(pass.data[Seven],1.75));
        assert(near(pass.data[Entry],9) && pass.data[Peak]==12000);
        pass.Sample(1,11,0,0,0,1,0);
        assert(pass.state==Complete);
        if (mode!=Acceleration)
        {
            assert(near(pass.data[mode==Braking?BrakeDistance:CoastDistance],3.985));
            assert(near(pass.data[StopTime],1.245));
        }
    }
    std::cout<<"B74 POWER BENCH PASSED\n";
}
