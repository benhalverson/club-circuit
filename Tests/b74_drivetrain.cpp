#include "../Source/RCRacingPractice/B74Drivetrain.h"
#include <cassert>
#include <iostream>

int main()
{
    B74::Drivetrain d;
    auto& front=d.axle[0];
    assert(d.Valid() && front.Transfer(25,.01,.26)==0);
    for (double invalid:{0.,.999,200.1,INFINITY*1.})
    {
        front.oil=invalid;
        assert(!d.Valid());
    }
    d.layout="Center diff";
    d.center.oil=35;
    for (int fps:{30,60,120})
    for (auto pair:std::array<std::array<double,2>,7>{{{1,1},{30,10},{100,10},{30,100},{200,10},{30,200},{200,200}}})
    {
        front.oil=pair[0];
        d.axle[1].oil=pair[1];
        assert(d.Valid() && !front.Transfer(0,.01,.26));
        for (double left:{-250.,0.,80.,1200.})
        {
            double omega[4]={left,20,-9,44};
            double dt=1./fps, inertia=.26;
            B74::DriveForces f;
            f.Resolve(d,omega,dt,inertia);
            double sum=0, delta=0;
            for(int i=0;i<4;++i)
            {
                sum+=f.drive[i];
                double after=omega[i]+f.drive[i]*dt/inertia;
                delta+=after*after-omega[i]*omega[i];
            }
            assert(std::abs(sum)<1e-9 && delta<=0);
            const double spread=left-20;
            assert((spread-2*f.transfer[0]*dt/inertia)*spread>=-1e-6);
        }
    }
    double omega[4]={1,2,3,4};
    d.layout="Slipper";
    d.turns=2;
    B74::DriveForces f;
    for (double& t:f.drive) t=4000;
    f.brake[3]=80;
    f.Resolve(d,omega,.01,.26);
    assert(f.slipping && f.brake[0]==20);
    assert(std::abs(f.drive[0]+f.drive[1]+f.drive[2]+f.drive[3]-d.Capacity())<1.e-8);
    std::cout<<"B74 DRIVETRAIN PASSED\n";
}
