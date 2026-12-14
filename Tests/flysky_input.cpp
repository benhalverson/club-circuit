#include "../Source/RCRacingPractice/FlyskyInput.h"
#include "../Source/RCRacingPractice/B74Steering.h"
#include <cassert>
#include <iostream>

int main()
{
    using namespace Flysky;
    ButtonMonitor monitor;
    Bindings buttons{12,98};
    Buttons marshal, retry;
    marshal.set(12);
    retry.set(98);
    assert(buttons.Match(monitor.Read(marshal))==Recovery::None);
    assert(buttons.Match(monitor.Read(marshal))==Recovery::None);
    monitor.Read({});
    assert(buttons.Match(monitor.Read(marshal))==Recovery::Marshal);
    assert(buttons.Match(monitor.Read(retry))==Recovery::Retry);
    assert(buttons.Match(monitor.Read(retry))==Recovery::None);
    monitor={};
    assert(buttons.Match(monitor.Read(retry))==Recovery::None);
    assert(buttons.Match(marshal|retry)==Recovery::None);
    assert((!Bindings{12,12}.Valid() && !Bindings{-2,3}.Valid() && !Bindings{0,128}.Valid()));
    Handoff gate;
    Command centered{}, held{0,.02f,0};
    for(int i=0;i<60;i++) assert(!gate.Override(centered,true,.02));
    gate.Toggle();
    for(int i=0;i<60;i++) assert(!gate.Override(held,true,.02));
    for(int i=0;i<60;i++) assert(!gate.Override(centered,false,.02));
    for(int i=0;i<3;i++) assert(!gate.Override(centered,true,.033));
    assert(!gate.Override(held,true,.02));
    for(int i=0;i<3;i++) assert(!gate.Override(centered,true,.04)); // 0, 40, 80 ms
    assert(!gate.Override(centered,true,.019));
    assert(gate.Override(centered,true,.011));
    assert(gate.Override(held,true,.01));
    gate.Reset();
    assert(!gate.Override(held,true,.02));
    gate.Toggle();
    gate.Toggle();
    for(int i=0;i<60;i++) assert(!gate.Override(centered,true,.02));
    // Replay the observed Pro+ endpoints and both idle trigger reports.
    Profile pro{{0,32767,5418},{0,32767,60074},{1,32509,60074},{1,32509,5418}};
    for (int y : {32509,32767})
    {
        auto idle=pro.Map({32767,y,5418,5418});
        assert(idle.Steering==0 && idle.Throttle==0 && idle.Brake==0);
    }
    for (int y : {33028,33288,31993})
    {
        const auto held=pro.Map({32767,y});
        assert(!held.Neutral() && held.Throttle+held.Brake>0);
    }
    assert(pro.Map({5418,32509}).Steering==-1);
    assert(pro.Map({60074,32509}).Steering==1);
    assert(pro.Map({32767,60074}).Throttle==1);
    assert(pro.Map({32767,5418}).Brake==1);
    // Full trigger travel with both transmitter endpoints reduced to 50%.
    auto gas=pro.Map({32767,46291}), brake=pro.Map({32767,19093});
    assert(std::abs(gas.Throttle-.5f)<.001f && gas.Brake==0);
    assert(std::abs(brake.Brake-.495f)<.001f && brake.Throttle==0);
    // Full wheel travel at 50% D/R on the same radio, without recalibration.
    for (bool left : {true,false})
    {
        auto lock=[&](int x)
        {
            B74::Steering model;
            float request=pro.Map({x,32509}).Steering;
            model.Step(.1,request,{20,20,false},0,0,B74::Source::Radio);
            assert(!model.failed);
            return std::abs(model.pose.front[left?0:1].yaw);
        };
        int reduced=left?19093:46291;
        float command=pro.Map({reduced,32509}).Steering;
        assert(std::abs(command-(left?-.5f:.5f)) < .006f);
        double fullLock=lock(left?5418:60074), partialLock=lock(reduced);
        assert(partialLock>0 && partialLock<fullLock);
        std::cout<<(left?"Left":"Right")<<" D/R replay: "<<command*100
                 <<"% command, inside wheel "<<fullLock<<" to "<<partialLock<<" degrees\n";
    }
    for (int sign : {-1,1})
    for (bool split : {false,true})
    {
        Axes zero{};
        zero[5]=30000;
        zero[1]=35000;
        Calibration c;
        assert(c.Record(zero));
        assert(!c.Record(zero));
        auto raw=zero;
        raw[5]+=sign*16000;
        assert(c.Record(raw));
        assert(!c.Record(raw));
        raw[5]=30000-sign*24000;
        assert(c.Record(raw));
        assert(!c.Record(raw));
        raw=zero;
        raw[1]+=sign*18000;
        assert(c.Record(raw));
        assert(!c.Record(raw));
        raw=zero;
        raw[split?7:1]+=split?20000:-sign*22000;
        assert(c.Record(raw));
        Profile p=c.Draft;
        assert(p.Valid() && p.Map(zero).Neutral() && p.Map(raw).Brake==1);
        raw=zero;
        raw[5]-=sign*12000;
        raw[1]+=sign*4500;
        Command result=p.Map(raw);
        assert(result.Steering==.5f && result.Throttle==.25f && result.Brake==0);
        B74::Steering model;
        model.Step(.1,result.Steering,{20,20,false},0,0,B74::Source::Radio);
        assert(model.angle==model.cal.rightTravel*.5);
        double partial=model.pose.front[1].yaw;
        model.Step(.1,1,{20,20,false},0,0,B74::Source::Radio);
        assert(model.pose.front[1].yaw>partial);
        raw=zero;
        raw[5]+=sign*20000;
        raw[split?7:1]+=split?10000:-sign*11000;
        result=p.Map(raw);
        assert(result.Steering==-1 && result.Throttle==0 && result.Brake==.5f);
        p.Left.Axis=8;
        assert(!p.Valid() && p.Map(raw).Neutral());
    }
    std::cout<<"Flysky calibration, direction, range and radio EPA checks passed\n";
}
