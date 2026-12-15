#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace B74
{
enum class ControllerSource { Unknown, Keyboard, Xbox, Flysky };
enum TestMode { Acceleration, Braking, Coast };
enum PassState { Waiting, Running, Complete, Incomplete, Interrupted };
enum Metric { Five, Seven, Entry, Peak, BrakeDistance, StopTime, CoastDistance, Grip, MetricCount };

struct Pass
{
    TestMode mode=Acceleration;
    PassState state=Waiting;
    std::array<double,MetricCount> data{};
    double time=0, lastX=0, lastSpeed=0, previousDt=0;
    ControllerSource launch=ControllerSource::Unknown;
    bool sourceChanged=false;
    bool UseRadioEndpoints(bool liveRadio) const
    {
        return launch==ControllerSource::Unknown?liveRadio:launch==ControllerSource::Flysky;
    }
    Pass() { data.fill(-1); }

    // Position in metres from the authored start stripe, speed in m/s.
    void Sample(double nextDt,double x,double lateral,double speed,double rpm,double grip,double throttle,
                ControllerSource source)
    {
        if (state>=Complete) return;
        if (state==Waiting)
        {
            if (throttle<=.02) return;
            launch=source;
            if (std::abs(x)>.05 || speed>.1) { state=Incomplete; return; }
            state=Running;
            data[Grip]=grip;
        }
        sourceChanged |= source!=launch;
        // ApplyInput sees the position before nextDt is integrated.
        const double dt=previousDt;
        previousDt=nextDt;
        if (std::abs(lateral)>1.08 || x<-.1 || x>17.4 || time>30)
        {
            state=Incomplete;
            return;
        }
        data[Peak]=std::max(data[Peak],rpm);
        data[Grip]=std::min(data[Grip],grip);
        auto crossing=[&](double marker,Metric metric) {
            if (data[metric]>=0 || lastX>=marker || x<marker) return;
            double f=(marker-lastX)/(x-lastX);
            data[metric]=time+dt*f;
            if (metric==Seven) data[Entry]=lastSpeed+f*(speed-lastSpeed);
        };
        crossing(5,Five);
        crossing(7,Seven);
        if (mode==Acceleration && x>=10) state=Complete;
        else if (lastSpeed>.05 && speed<=.05)
        {
            if (mode==Acceleration || data[Seven]<0) state=Incomplete;
            else
            {
                double f=(lastSpeed-.05)/(lastSpeed-speed);
                data[mode==Braking?BrakeDistance:CoastDistance]=lastX+f*(x-lastX)-7;
                data[StopTime]=time+dt*f-data[Seven];
                state=Complete;
            }
        }
        time+=dt;
        lastX=x;
        lastSpeed=speed;
    }
};
}
