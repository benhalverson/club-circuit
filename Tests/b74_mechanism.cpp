// Standalone regression and real-car validation. See Docs/B74/Steering.md.
#include "../Source/RCRacingPractice/B74Steering.h"
#ifdef NDEBUG
#error Build this test with assertions enabled
#endif
#include <cassert>
#include <fstream>
#include <iostream>
#include <sstream>
#include <set>

using namespace B74;

static void mechanics()
{
    Calibration c;
    for (bool inner : {false,true})
    for (int l=-10;l<=10;l+=2)
    for (int r=-10;r<=10;r+=2)
    {
        Pose p;
        double previous[2]={-90,-90};
        for (int n=-140;n<=130;++n)
        {
            assert(Solve(p,c,inner,n*.1,l,r));
            assert(p.error<1e-6);
            assert(std::abs((p.hornBall-p.inputBall).Length()-c.servoRod)<1e-6);
            for (int i=0;i<2;++i)
            {
                auto& u=p.front[i];
                const auto& s=Sides[i];
                assert(std::abs((u.Hub(s.outer)-u.inner).Length()-c.tie[i])<1e-6);
                assert((p.Rack(s.bushing)-p.crank[i].Move(s.bushing)).Length()<1e-6);
                assert(u.yaw>previous[i] && (n==-140 || u.yaw-previous[i]<1));
                previous[i]=u.yaw;
            }
        }
    }

    Pose neutral, bump, inner, outer;
    assert(Solve(neutral,c,false,0,0,0) && Solve(bump,c,false,0,8,0));
    assert(std::abs(bump.front[0].yaw-neutral.front[0].yaw)>.01);
    assert(std::abs(bump.front[1].yaw-neutral.front[1].yaw)<1e-6);
    assert(Solve(inner,c,true,c.rightTravel,0,0) && Solve(outer,c,false,c.rightTravel,0,0));
    assert(inner.front[1].yaw<outer.front[1].yaw && outer.front[1].yaw>outer.front[0].yaw);

    for (int hz : {30,60,120,240,480})
    {
        Steering m;
        Setup setup{50,80,false};
        auto settle=[&](double command,Source device=Source::Local) {
            for(int i=0;i<hz/5;++i) m.Step(1./hz,command,setup,0,0,device);
            assert(!m.failed && m.velocity==0);
            return m.angle;
        };
        assert(settle(-1)==-.5*c.leftTravel);
        assert(settle(1)==.8*c.rightTravel);
        assert(settle(-1,Source::Radio)==-c.leftTravel);
        assert(settle(1,Source::Radio)==c.rightTravel);
        setup.leftEPA=setup.rightEPA=150;
        assert(settle(-1)==-c.leftStop && m.stopped);
        assert(settle(1)==c.rightStop && m.stopped);
        assert(settle(0)==0 && !m.stopped);
        m.cal.servoRod=200;
        m.Step(1./hz,1,setup,0,0);
        assert(m.failed && m.angle==0 && std::abs(m.pose.front[0].yaw)<1e-6);
    }
    Steering reversal;
    reversal.Step(.004,1,{},0,0);
    double initial=reversal.angle;
    assert(initial>0 && initial<reversal.target && reversal.velocity>0);
    reversal.Step(.001,-1,{},0,0);
    assert(reversal.angle>initial);
    reversal.Step(.05,-1,{},0,0);
    assert(reversal.angle==-c.leftTravel);

    Steering m;
    m.cal.latency=.01;
    m.cal.deadband=.01;
    m.Step(.01,1,{},0,0);
    assert(m.angle==0);
    m.Step(.001,1,{},0,0);
    assert(m.angle>0 && m.velocity<m.cal.speed);
    m.Step(.05,.005,{},0,0);
    assert(m.angle==0);
    std::cout<<"Mechanical sweep and servo checks passed\n";
}

// Independent validation samples, never fitted automatically.
static void validate(const char* path)
{
    std::ifstream file(path);
    std::string line;
    std::set<int> sweep;
    std::set<std::pair<int,int>> transitions;
    bool bump=false,droop=false;
    assert(std::getline(file,line));
    if (!line.empty() && line.back()=='\r') line.pop_back();
    assert(line=="from,to,left_mm,right_mm,shaft_deg,fl_deg,fr_deg,ms,fps");
    while (std::getline(file,line))
    {
        std::replace(line.begin(),line.end(),',',' ');
        std::istringstream row(line);
        int from,to;
        double l,r,shaft,fl,fr,ms,fps;
        assert(row>>from>>to>>l>>r>>shaft>>fl>>fr>>ms>>fps);
        assert(from>=-100 && from<=100 && to>=-100 && to<=100 && ms>0 && fps>0);
        Steering m;
        m.Step(.25,from*.01,{},l,r);
        assert(!m.failed);
        double duration=0;
        do {
            m.Step(.00025,to*.01,{},l,r);
            assert(!m.failed);
            duration+=.25;
        } while (std::abs(m.angle-m.target)>.1 && duration<500);
        m.Step(.25,to*.01,{},l,r);
        std::cout<<from<<" -> "<<to<<"  shaft "<<m.angle<<"  wheels "<<m.pose.front[0].yaw
                 <<" / "<<m.pose.front[1].yaw<<"  ms "<<duration<<std::endl;
        assert(!m.failed && std::abs(shaft-m.angle)<=1);
        double limit=to==0?.25:1;
        assert(std::abs(fl-m.pose.front[0].yaw)<=limit && std::abs(fr-m.pose.front[1].yaw)<=limit);
        assert(std::abs(duration-ms)<=std::max(ms*.1,1000/fps));
        if (l==0 && r==0) { sweep.insert(to); transitions.emplace(from,to); }
        bump|=l>0 || r>0;
        droop|=l<0 || r<0;
    }
    for(int i=-100;i<=100;i+=25) assert(sweep.count(i));
    for(int sign : {-100,100})
        assert(transitions.count({0,sign}) && transitions.count({sign,0}) && transitions.count({sign,-sign}));
    assert(bump && droop);
    std::cout<<"Measured validation passed\n";
}

int main(int argc,char** argv)
{
    mechanics();
    if(argc==2) validate(argv[1]);
    else std::cout<<"No real-car measurements supplied. Calibration pending.\n";
}
