#include "../Source/RCRacingPractice/B74Settlement.h"
#include <cassert>
#include <iostream>
using namespace B74;
int main()
{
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
