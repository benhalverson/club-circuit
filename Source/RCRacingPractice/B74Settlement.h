#pragma once
#include "B74Steering.h"

namespace B74
{
// B74 wheel assets give 382.9 cN at 4.786 mm compression. Position
// the free seat at full droop and refer the wheel rate to each shock.
constexpr double Droop=9, Bump=7, WheelRate=.8, Weight=1.62*9.8;
inline double Ratio(const Geometry& g,const Rotation& arm)
{
    Point foot=arm.Move(g.foot);
    Point velocity=g.pin.Cross(foot-g.hinge);
    return velocity.Dot((g.top-foot).Unit())/g.pin.Cross(arm.Move(g.lower)-g.hinge).z;
}

inline double Spring(int i,double travel,double collar)
{
    auto g=Suspension(i);
    auto arm=[&](double mm) {
        Rotation a{g.hinge,g.pin};
        Point v=g.lower-g.hinge;
        Point r=v-g.pin*g.pin.Dot(v);
        Intersection(r.z,g.pin.Cross(r).z,r.z+mm,a);
        return a;
    };
    auto current=arm(travel);
    double compression=(g.top-arm(-Droop).Move(g.foot)).Length()-(g.top-current.Move(g.foot)).Length();
    double nominal=Ratio(g,arm(-4));
    return std::max(0.,compression+collar)*WheelRate*Ratio(g,current)/(nominal*nominal);
}

inline Point Axle(const Upright& u) { return u.steer.Vector(u.camber.Vector(Y)); }
inline Point Contact(const Upright& u,Point normal=Z)
{
    Point axis=Axle(u);
    return u.center-(normal-axis*normal.Dot(axis)).Unit()*32.5;
}

// A Chaos trace reports displacement at the reference tire. Invert the
// knuckle motion so the inclined tire actually meets the same plane.
inline bool Fit(Pose& p,const Setup& s,double angle,const Calibration& cal,
    const double trace[4],double travel[4],Point normal=Z)
{
    for (int i=0;i<4;++i) travel[i]=trace[i];
    for (int n=0;n<5;++n)
    {
        if (!Solve(p,cal,s.innerHole,angle,travel[0],travel[1],s.suspension,travel[2],travel[3])) return false;
        double worst=0;
        for (int i=0;i<4;++i)
        {
            auto patch=Contact(p.Wheel(i),normal);
            double error=trace[i]-(patch-Suspension(i).center+Z*32.5).Dot(normal);
            travel[i]+=error;
            worst=std::max(worst,std::abs(error));
        }
        if (worst<.0001) break;
    }
    return true;
}

struct Reading
{
    Pose pose;
    double height[4]{},camber[4]{},load[4]{},travel[4]{};
    double heave=4,pitch=0,roll=0;
};

inline bool Settle(const Setup& s,Reading& r)
{
    r=Reading{};
    const SuspensionSetup stock;
    for (int i=0;i<4;++i)
    {
        auto a=s.suspension.corner[i];
        if (!(std::abs(a.length-stock.corner[i].length)<=3 && a.collar>=-2 && a.collar<=3)) return false;
    }
    // Balance heave, pitch about the mass centre and roll simultaneously.
    // All distances are mm and forces N. The datum is the flat plate underside.
    for (int n=0;n<48;++n)
    {
        Point normal=Point{r.pitch,r.roll,1}.Unit();
        double trace[4];
        for (int i=0;i<4;++i)
        {
            auto c=Suspension(i).center;
            trace[i]=-r.heave-c.x*r.pitch-c.y*r.roll;
        }
        if (!Fit(r.pose,s,0,Calibration{},trace,r.travel,normal)) return false;
        double vertical=-Weight, pitch=0, roll=0;
        bool supported=true;
        for (int i=0;i<4;++i)
        {
            const auto& wheel=r.pose.Wheel(i);
            auto patch=Contact(wheel,normal);
            r.load[i]=Spring(i,r.travel[i],s.suspension.corner[i].collar);
            vertical+=r.load[i];
            pitch+=r.load[i]*(patch.x+5);
            roll+=r.load[i]*patch.y;
            auto c=Suspension(i).center;
            r.height[i]=8.5+r.heave+c.x*r.pitch+(i%2?32:-32)*r.roll;
            r.camber[i]=(i%2?-1:1)*std::asin(Axle(wheel).Dot(normal))/Rad;
            supported &= trace[i]>-Droop && trace[i]<Bump && r.load[i]>.01 && r.height[i]>0;
        }
        if (std::abs(vertical)<.0001 && std::abs(pitch)<.01 && std::abs(roll)<.01) return supported;
        r.heave+=vertical*.22;
        r.pitch+=pitch*.22/(141.5*141.5);
        r.roll+=roll*.22/(111*111);
    }
    return false;
}

enum class Field { Collar, Length, Height, Camber };

inline bool Adjust(Setup& s,Reading& out,int axle,int side,Field field,double value,bool relative=false)
{
    if (axle<0 || axle>1 || side<0 || side>2 || !std::isfinite(value)) return false;
    Setup draft=s;
    Reading r;
    if (!Settle(s,r)) return false;
    double goal[4]{};
    for (int pass=0;pass<24;++pass)
    {
        bool done=true;
        for (int i=axle*2;i<axle*2+2;++i)
        {
            if (side && side!=1+i%2) continue;
            auto& a=draft.suspension.corner[i];
            bool height=field==Field::Height;
            double measurement=height?r.height[i]:r.camber[i];
            if (!pass) goal[i]=value+(relative?measurement:0);
            double error=goal[i]-measurement;
            if (field==Field::Collar) a.collar=value+(relative?a.collar:0);
            else if (field==Field::Length) a.length=value+(relative?a.length:0);
            else if (std::abs(error)>.002)
            {
                if (height) a.collar+=error*Ratio(Suspension(i),r.pose.Wheel(i).arm)*(side?1.45:.8);
                else a.length+=error*.46;
                done=false;
            }
        }
        if (!Settle(draft,r)) return false;
        if (done) { s=draft; out=r; return true; }
    }
    return false;
}
}
