#include "../Source/RCRacingPractice/B74Settlement.h"
#include <cassert>
#include "../Source/RCRacingPractice/B74Landing.h"
#include <iostream>
using namespace B74;
int main()
{
    // A tilted tire can have over 3 mm under its center ring while a
    // shoulder remains much closer to the floor on either side.
    for (double tilt:{-10.,10.})
    {
        Upright wheel{};
        wheel.camber={{},X,tilt};
        wheel.center=Z*(4.+32.5*std::cos(tilt*Rad));
        assert(std::abs(Contact(wheel).z-4)<1e-9);
        for (int i=0;i<4;++i)
        {
            const double expected=4.-(i<2?12.5:18.)*std::sin(10*Rad);
            assert(std::abs(WheelBottomMM(i,wheel,Z,0)-expected)<1e-9);
            assert(WheelBottomMM(i,wheel,Z,0)<3);
        }
    }
    {
        // Equal ride heights can hide diagonal preload and a shifted neutral.
        Setup car;
        car.innerHole=true;
        car.leftEPA=92;
        car.power.gear.pinion=24;
        car.power.weights[0].grams=5;
        car.power.weights[0].x=-40;
        car.tires[0].glued=true;
        car.drivetrain.axle[0].oil=20;
        car.drivetrain.axle[1].oil=30;
        car.suspension.shocks[0].oil=35;
        car.suspension.shocks[0].stroke=30;
        car.suspension.front[0].washers=3;
        car.suspension.front[1].washers=2;
        car.suspension.corner[0]={1.226914,64.566565};
        car.suspension.corner[1]={.497251,64.233501};
        car.suspension.corner[2]={0,65.902085};
        car.suspension.corner[3]={1.032554,65.742071};
        Reading before,after;
        assert(Settle(car,before));
        assert(std::abs(before.height[0]-before.height[1])<.02);
        assert(before.load[0]-before.load[1]>.5);
        assert(before.pose.front[0].yaw+before.pose.front[1].yaw>.5);
        const auto aligned=FactoryAlignment(car);
        assert(Settle(aligned,after));
        assert(car.innerHole && car.suspension.front[0].washers==3);
        assert(!aligned.innerHole && aligned.leftEPA==92);
        assert(aligned.power.gear.pinion==24 && aligned.power.weights[0].grams==5);
        assert(aligned.tires[0].glued && aligned.drivetrain.axle[1].oil==30);
        assert(aligned.suspension.shocks[0].oil==35 && aligned.suspension.shocks[0].stroke==30);
        for (int i=0;i<2;++i)
        {
            assert(aligned.suspension.front[i].washers==0);
            assert(std::abs(after.pose.front[i].yaw)<.1);
            assert(std::abs(after.load[i*2]-after.load[i*2+1])<.05);
        }
    }
    {
        Setup car;
        Reading a,b;
        assert(Settle(car,a));
        auto unreachable=car;
        for (auto& adjuster:unreachable.suspension.corner) adjuster.collar=2;
        assert(!Settle(unreachable,b));
        auto& shock=car.suspension.shocks[0];
        shock.rate=4.8;
        assert(Settle(car,b) && car.suspension.corner[0].collar==0 && std::abs(a.height[0]-b.height[0])>.01);
        shock.oil=50;
        assert(shock.Damping(false)>1);
        assert(Constrain(0,shock,7,6.42).bottom);
        shock.internal=1;
        auto limited=Constrain(0,shock,-9,-8.318);
        assert(limited.extended && limited.travel==Limits(0,shock).low);
        assert(Limits(0,shock).low>-9);
        shock.external=12;
        shock.stroke=13;
        assert(!Settle(car,b));
        for (int fps:{30,60,120})
        {
            Landing result;
            double rest[4]={}, bump[4]={3,4,2,1};
            auto sample=[&](int n,double* travel,double z){
                result.Sample(1./fps,n,4,z,5,.9,travel,rest,travel==bump);
            };
            sample(4,rest,0);
            for (int i=0;i<fps/5;++i) sample(0,rest,-2);
            double first[4]={-5,-5,1,1};
            sample(2,first,-1);
            assert(result.rebound==0);
            sample(4,bump,0);
            for (int i=0;i<fps;++i) sample(4,rest,0);
            assert(result.landed && result.hits==1 && result.compression[0]==4 && result.compression[1]==2);
            assert(result.recovery>0 && result.settled>0 && result.peakG>0);
        }
    }
    assert(BarTransfer(.2,6,2)==.2);
    assert(BarTransfer(-.2,2,6)==-.2);
    assert(BarTransfer(.4,8,.1)==.1);
    assert(BarTransfer(-.4,.1,8)==-.1);
    assert(BarTransfer(.4,8,0)==0 && BarTransfer(-.4,0,8)==0);
    assert(BarTransfer(.4,0,8)==0 && BarTransfer(-.4,8,0)==0);
    {
        Setup extended;
        Reading settled;
        assert(Adjust(extended,settled,0,0,Field::Length,2.,true));
        Steering model;
        double trace[]={-5,-4,-4,-4}, travel[4];
        for (int step=0;step<5;++step)
            model.Step(1.f/240,-1.,extended,-5,-4,Source::Local,-4,-4);
        Pose pose;
        bool fitted=Fit(pose,extended,model.angle,model.cal,trace,travel);
        assert(!fitted);
        assert(SupportedLoad(-20,100,fitted)==0 && SupportedLoad(20,-100,fitted)==20);
        assert(SupportedLoad(20,-100,true)==0);
        assert(BarTransfer(.4,SupportedLoad(-20,100,fitted),8)==0);
    }
    for (int axle:{0,1})
    for (int side:{0,1,2})
    {
        Setup setup;
        Reading r;
        assert(Settle(setup,r));
        int i=2*axle+(side==2);
        double stock=r.height[i];
        std::cout<<i<<" stock "<<stock<<" mm "<<r.camber[i]<<" deg"<<std::endl;
        double load=0;
        for (double force:r.load) load+=force;
        assert(std::abs(load-Weight)<.001);
        assert(Adjust(setup,r,axle,side,Field::Collar,.2,true) && r.height[i]>stock);
        assert(Adjust(setup,r,axle,side,Field::Height,stock+.5));
        assert(std::abs(r.height[i]-stock-.5)<.003);
        if (!side) assert(std::abs(r.height[i+1]-stock-.5)<.003);
        assert(Adjust(setup,r,axle,side,Field::Camber,-2.));
        assert(std::abs(r.camber[i]+2)<.003);
        if (!side) assert(std::abs(r.camber[i+1]+2)<.003);
        assert(Adjust(setup,r,axle,side,Field::Length,.1,true) && r.camber[i]>-2);
        auto saved=setup.suspension.corner[i];
        assert(!Adjust(setup,r,axle,side,Field::Height,60));
        assert(!Adjust(setup,r,axle,side,Field::Length,NAN));
        assert(setup.suspension.corner[i].collar==saved.collar);
        if (side) assert(setup.suspension.corner[i^1].collar==0);
        for (int j=0;j<4;++j)
        {
            auto g=Suspension(j);
            auto& u=r.pose.Wheel(j);
            assert(std::abs((u.Carrier(g.upper)-setup.suspension.Mount(j)).Length()-setup.suspension.corner[j].length)<1e-6);
            auto normal=Point{r.pitch,r.roll,1}.Unit();
            assert(std::abs(Contact(u,normal).Dot(normal)+r.heave)<.01);
            const double bottom=WheelBottomMM(j,u,normal,r.heave);
            assert(bottom<=.01);
            assert(std::abs(WheelBottomMM(j,u,normal,r.heave+4)-bottom-4)<1e-9);
        }
    }
    for (int axle:{0,1})
    {
        Reading r;
        Setup s;
        assert(Adjust(s,r,axle,1,Field::Collar,.5));
        assert(Adjust(s,r,axle,0,Field::Height,13));
        for(int i=2*axle;i<2*axle+2;++i) assert(std::abs(r.height[i]-13)<.003);
    }
    Reading close;
    Setup s;
    assert(Adjust(s,close,0,1,Field::Camber,-5.79));
    {
        // Both adds to each installed stack. A limit on either side rejects
        // the whole adjustment and retains the last settled measurements.
        Setup car;
        Reading state;
        assert(Adjust(car,state,0,1,Field::Collar,.25));
        assert(Adjust(car,state,0,2,Field::Length,.1,true));
        assert(Adjust(car,state,0,1,Field::Washers,1));
        assert(Adjust(car,state,0,2,Field::Washers,2));
        const auto before=car.suspension;
        assert(Adjust(car,state,0,0,Field::Washers,1,true));
        const auto settled=state;
        assert(!Adjust(car,state,0,0,Field::Washers,1,true));
        for (int i=0;i<2;++i)
        {
            assert(car.suspension.front[i].washers==before.front[i].washers+1);
            assert(car.suspension.corner[i].collar==before.corner[i].collar);
            assert(car.suspension.corner[i].length==before.corner[i].length);
            assert(state.camber[i]==settled.camber[i] && state.height[i]==settled.height[i]);
        }
    }
    for (int hole=0;hole<3;++hole)
    for (int side=0;side<3;++side)
    {
        Setup test;
        Reading base,settled;
        assert(Settle(test,base));
        auto stock=test;
        assert(Adjust(test,settled,0,side,Field::Hole,hole));
        assert(Adjust(test,settled,0,side,Field::Washers,1,true));
        for (int i=0;i<2;++i)
        {
            bool changed=!side || side==i+1;
            assert(test.suspension.front[i].washers==int(changed));
            assert(test.suspension.front[i].hole==(changed?hole:0));
            assert(stock.suspension.corner[i].length==test.suspension.corner[i].length);
            assert(stock.suspension.corner[i].collar==test.suspension.corner[i].collar);
            auto path=Reaction(i,test.suspension,settled.pose.Wheel(i));
            assert(std::isfinite(path.slope));
            if (changed)
            {
                auto old=Reaction(i,stock.suspension,base.pose.Wheel(i));
                assert(std::abs(old.slope-path.slope)>1.e-5);
                assert(std::abs(settled.camber[i]-base.camber[i])>.001);
                if (!side && !i) std::cout<<"Hole "<<hole+1<<" +1mm camber "<<settled.camber[i]
                    <<" height "<<settled.height[i]<<" projected center "<<path.centerHeight<<" mm"<<std::endl;
            }
        }
        for (int t=-9;t<=7;++t)
        for (double lock:{-14.,0.,13.})
        {
            Pose p;
            assert(Solve(p,Calibration{},false,lock,t,-2-t,test.suspension));
            assert(p.error<.0001);
        }
        assert(!Adjust(test,settled,0,0,Field::Washers,3,true));
        assert(!Adjust(test,settled,0,0,Field::Hole,3));
        assert(!Adjust(test,settled,1,0,Field::Washers,1));
    }
    std::cout<<"B74 BOARD MECHANICS PASSED\n";
}
