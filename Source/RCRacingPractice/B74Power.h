#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace B74
{
struct RadioSetup
{
    std::string transmitter="Flysky Noble NB4 Pro+", reference;
    double throttleEPA=100, brakeEPA=100;
};
struct ServoSetup
{
    std::string model="ProTek 160T";
    double volts=7.4, speed=1000, deadband=0;
};
struct ESC
{
    std::string model="Hobbywing (unknown)", reference;
    // Negative means unmeasured. A real zero remains distinguishable.
    double brake=-1, drag=-1, punch=-1, response=-1, boost=-1, turbo=-1;
    static double Effective(double x,double fallback=0) { return x<0?fallback:x; }
};
struct Motor
{
    std::string make="Team Powers", model="Unknown";
    double wind=17.5, timing=30, rpm=19000, torque=.18;
};
struct Gearing
{
    double pinion=25, spur=72, internal=2.5;
    double Ratio() const { return spur/pinion*internal; }
    double Rollout() const { return 65*3.141592653589793/Ratio(); }
};
struct Battery
{
    std::string model="Cayote LCG", chemistry="LiPo";
    double cells=2, capacity=-1, volts=7.4, discharge=-1, resistance=-1, grams=200, offset=0;
    // CAD 9 with CAD 13 washers. Rear washer clears the right guard
    // at Y=64.204 and front washer clears the post at Y=170.064.
    static constexpr double Rear=-4.1, Front=.88;
};
enum class Mount { Pack, Chassis };
struct Ballast
{
    // 12 x 10 mm adhesive tungsten tiles on the outer pack shoulder,
    // clear of the fixed strap and terminals. X is relative to pack centre.
    static constexpr int Rear=-40, Front=22, PadLimit=6;
    static constexpr double Length=12, ClearanceTolerance=1.e-9;
    double grams=0, x=0;
    Mount mount=Mount::Pack;
    double MinX() const { return mount==Mount::Chassis?-PadLimit:Rear; }
    double MaxX() const { return mount==Mount::Chassis?PadLimit:Front; }
    double Height() const { return grams/(.0193*Length*10); }
};
struct Power
{
    RadioSetup radio;
    ServoSetup servo;
    ESC esc;
    Motor motor;
    Gearing gear;
    Battery battery;
    std::array<Ballast,4> weights{};
    bool Fits() const
    {
        if (!(battery.cells>=1 && battery.volts>=battery.cells*2.5 && battery.volts<=battery.cells*4.4)) return false;
        if (!(battery.offset>=Battery::Rear && battery.offset<=Battery::Front)) return false;
        for (const auto& w:weights)
        {
            if (w.grams==0) continue;
            if (!(w.grams>=1 && w.grams<=10 && w.x>=w.MinX() && w.x<=w.MaxX())) return false;
            for (const auto& other:weights)
                if (&other!=&w && other.grams && other.mount==w.mount &&
                    std::abs(other.x-w.x)<Ballast::Length-Ballast::ClearanceTolerance) return false;
        }
        return true;
    }
};

struct Output
{
    double throttle=0, brake=0, volts=0, rpmLimit=0, peakTorque=0;
    double WheelRPM(const Power& p) const { return rpmLimit/p.gear.Ratio(); }
};
struct Powertrain
{
    double demand=0;
    static double Advance(const Power& p,double rpm,bool full)
    {
        return p.motor.timing-30+ESC::Effective(p.esc.boost)*std::clamp(rpm/p.motor.rpm,0.,1.)
            +(full?ESC::Effective(p.esc.turbo):0);
    }
    static double UnloadedWheelRPM(const Power& p)
    {
        // At zero current the pack has no sag. Solve the linear boost ramp
        // below base RPM, or use saturated boost above it.
        const double base=p.motor.rpm;
        const double nominal=base*(17.5/p.motor.wind)*(p.battery.volts/7.4);
        double rpm=nominal*(1+.006*Advance(p,base,true));
        if (rpm<base)
            rpm=nominal*(1+.006*Advance(p,0,true))/(1-.006*ESC::Effective(p.esc.boost)*nominal/base);
        return std::clamp(rpm,1.,65535.)/p.gear.Ratio();
    }
    Output Step(const Power& p,double dt,double throttle,double brake,bool transmitter,double rpm)
    {
        const auto& e=p.esc;
        const auto& m=p.motor;
        const auto& b=p.battery;
        const bool braking=brake>0;
        if (!transmitter)
        {
            throttle*=p.radio.throttleEPA*.01;
            brake*=p.radio.brakeEPA*.01;
        }
        // Response is a time constant (ms), punch limits the positive slew.
        // Brake and release always cut power immediately.
        double goal=braking?0:throttle;
        double tau=ESC::Effective(e.response)*.001;
        double ramp=(goal-demand)*(tau>0?1-std::exp(-dt/tau):1);
        double punch=ESC::Effective(e.punch,100);
        demand=goal<=demand?goal:demand+std::min(ramp,punch==100?1.:dt*punch*.1);
        Output out;
        out.throttle=demand;
        out.brake=(braking?brake*ESC::Effective(e.brake,100):goal==0?ESC::Effective(e.drag):0.)*.01;
        // Provisional 40 A stall draw at 17.5 turns. Resistance is pack mΩ.
        double wind=17.5/m.wind;
        double amps=40*wind*demand*std::clamp(1-rpm/(m.rpm*wind*b.volts/7.4),0.,1.);
        if (b.capacity>0 && b.discharge>0) amps=std::min(amps,b.capacity*.001*b.discharge);
        out.volts=std::max(.5*b.volts,b.volts-.001*amps*ESC::Effective(b.resistance));
        double advance=Advance(p,rpm,demand>=.99);
        // Scale both axes of the existing normalized Chaos torque curve.
        out.rpmLimit=std::clamp(m.rpm*wind*(out.volts/7.4)*(1+.006*advance),1.,65535.);
        out.peakTorque=m.torque*wind*(out.volts/7.4)*(1-.003*advance);
        return out;
    }
};
}
