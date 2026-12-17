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
    front.oil=200;
    front.type="Open";
    assert(front.Transfer(25,.01,.26)==0);
    front.type="Spool";
    assert(std::abs(25-2*front.Transfer(25,.01,.26)*.01/.26)<1.e-9);
    front.type="Gear";
    double last=0;
    for (double oil:{1.,12.5,30.,100.,200.})
    {
        front.oil=oil;
        const double torque=front.Transfer(25,.01,.26);
        assert(torque>last && torque<.5*25*.26/.01);
        last=torque;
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
    d.layout="Decoupled";
    front.oil=30;
    const double lifted[4]={100,80,80,80};
    B74::DriveForces coast;
    coast.Resolve(d,lifted,.01,.26);
    double after=B74::FreeSpin(lifted[0],coast.drive[0],0,.01,.26,30);
    assert(after<100 && std::abs(100-after-coast.drive[1]*.01/.26)<1.e-9);
    for (double direction:{-1.,1.})
    for (double torque:{90.,110.})
    {
        B74::DriveForces braked;
        braked.brake[0]=braked.brake[1]=100;
        braked.drive[0]=-direction*torque;
        braked.drive[1]=direction*torque;
        for (int i:{0,1}) braked.BlendBrake(i,direction*500);
        assert(braked.brake[0]==100+torque && braked.drive[0]==0);
        assert(braked.drive[1]*direction-braked.brake[1]==torque-100);
    }
    B74::DriveStats stats;
    stats.Corner(3,42);
    stats.Corner(4,10);
    stats.Corner(3,55);
    assert(stats.data[B74::DriveStats::EntryYaw]==42 && stats.data[B74::DriveStats::ExitSpeed]==14.4);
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
