#include "../Source/RCRacingPractice/B74Settlement.h"
#include <cassert>
#include <iostream>
using namespace B74;
int main()
{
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
    std::cout<<"B74 BOARD MECHANICS PASSED\n";
}
