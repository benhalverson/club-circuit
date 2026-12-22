#pragma once
#include "B74Mass.h"

namespace B74
{
// Return a draft for the board to settle before accepting it. Keep installed
// shocks, ballast and electronics, including the driver's endpoint settings.
inline Setup FactoryAlignment(Setup draft)
{
    const SuspensionSetup reference;
    for (int i=0;i<4;++i) draft.suspension.corner[i]=reference.corner[i];
    for (auto& mount:draft.suspension.front) mount={};
    for (auto& wheel:draft.suspension.geometry.wheel) wheel.toe=0;
    for (int i=0;i<2;++i)
    {
        auto& wheel=draft.suspension.geometry.wheel[i];
        wheel.inner=1;
        wheel.reverseInner=false;
    }
    draft.innerHole=false;
    return draft;
}

// B74 wheel assets give 382.9 cN at 4.786 mm compression. Position
// the free seat at full droop and refer the wheel rate to each shock.
constexpr double Droop=9, Bump=7, WheelRate=.8, Weight=1.62*9.8;
inline double Ratio(const Geometry& g,const Rotation& arm)
{
    Point foot=arm.Move(g.foot);
    Point velocity=g.pin.Cross(foot-g.hinge);
    return velocity.Dot((g.top-foot).Unit())/g.pin.Cross(arm.Move(g.lower)-g.hinge).z;
}

// Travel is bounded by the original wheel trace. Added limiters shorten
// that envelope, expressed at the wheel via the fitted motion ratio.
struct ShockRange { double low,high; };
inline Geometry ShockAnchors(int i,const Shock& shock,const SuspensionSetup* setup)
{
    return shock.Anchors(i,setup?setup->Resolve(i):Suspension(i));
}

// Changing a shock mount does not change the shock's free length. Measure
// the extra extension against the same arm at its original attachment height.
inline double MountExtension(int i,const Geometry& g,const SuspensionSetup* setup)
{
    if (!setup) return 0;
    const auto& hardware=setup->geometry.hardware[i/2];
    if (hardware.armDrop==0 && hardware.towerLift==0) return 0;
    Rotation droop;
    Swing(g,-Droop,droop);
    const auto span=g.top-droop.Move(g.foot);
    const auto offset=Z*hardware.towerLift+droop.Vector(g.installation.Vector(Z*hardware.armDrop));
    return span.Length()-(span-offset).Length();
}

inline ShockRange Limits(int i,const Shock& s,const SuspensionSetup* setup=nullptr)
{
    auto g=ShockAnchors(i,s,setup);
    Rotation reference;
    Swing(g,-4,reference);
    double ratio=std::abs(Ratio(g,reference));
    double extension=s.eyelet-(i<2?2:0)-MountExtension(i,g,setup);
    double stroke=s.stroke-(i<2?23.5:28);
    return {std::max(-Droop,-Droop+(s.internal-stroke-extension)/ratio),
            std::min(Bump,Bump-((s.external-(i<2?6:4))+extension)/ratio)};
}

struct ShockStop
{
    double travel,overrun;
    bool extended,bottom;
};
inline ShockStop Constrain(ShockRange limits,double trace,double fitted)
{
    return {std::clamp(fitted,limits.low,limits.high),std::max(0.,fitted-limits.high),
        fitted<limits.low-.0001,trace>=Bump-.05 || fitted>=limits.high-.05};
}
inline ShockStop Constrain(int i,const Shock& shock,double trace,double fitted,const SuspensionSetup* setup=nullptr)
{
    return Constrain(Limits(i,shock,setup),trace,fitted);
}

inline double AutoRate(int i)
{
    Rotation reference;
    auto g=Suspension(i);
    Swing(g,-4,reference);
    const double ratio=Ratio(g,reference);
    return WheelRate/(ratio*ratio);
}

inline double Spring(int i,double travel,double collar,const Shock& s,const SuspensionSetup* setup=nullptr)
{
    auto g=ShockAnchors(i,s,setup);
    Rotation current,freeSeat;
    if (!Swing(g,travel,current) || !Swing(g,-Droop,freeSeat)) return 0;
    double compression=(g.top-freeSeat.Move(g.foot)).Length()-(g.top-current.Move(g.foot)).Length();
    compression-=MountExtension(i,g,setup);
    double rate=s.rate>0?s.rate:AutoRate(i);
    compression+=s.freeLength-(i<2?20:35)+s.cup+s.eyelet-(i<2?2:0);
    return std::max(0.,compression+collar)*rate*Ratio(g,current);

}

constexpr double TireRadiusMM=32.5;
inline Point Axle(const Upright& u) { return u.steer.Vector(u.camber.Vector(Y)); }
// The finite cylinder encloses the tread and shoulders in Art/B74/wheels.py
// at every LOD. Its lowest point bounds visible clearance from below. Keep
// this diagnostic separate from the nominal contact used by the suspension.
inline double WheelBottomMM(int i,const Upright& u,Point worldUp,double chassisHeightMM)
{
    const Point axis=Axle(u);
    const double halfWidthMM=i<2?12.5:18.;
    return chassisHeightMM+u.center.Dot(worldUp)-TireRadiusMM*axis.Cross(worldUp).Length()
        -halfWidthMM*std::abs(axis.Dot(worldUp));
}

inline Point Contact(const Upright& u,Point normal=Z)
{
    Point axis=Axle(u);
    return u.center-(normal-axis*normal.Dot(axis)).Unit()*TireRadiusMM;
}

// A Chaos trace reports displacement at the reference tire. Invert the
// knuckle motion so the inclined tire actually meets the same plane. The
// board needs free travel to reject unsupported setups. On track every trial
// must stay inside the stops, even before the contact iteration converges.
inline bool Fit(Pose& p,const Setup& s,double angle,const Calibration& cal,
    const double trace[4],double travel[4],Point normal=Z,ShockStop* stops=nullptr)
{
    ShockRange limits[4]{};
    for (int i=0;i<4;++i)
    {
        travel[i]=trace[i];
        if (!stops) continue;
        limits[i]=Limits(i,s.suspension.shocks[i/2],&s.suspension);
        if (limits[i].low>limits[i].high) return false;
        travel[i]=std::clamp(travel[i],limits[i].low,limits[i].high);
    }
    for (int n=0;n<12;++n)
    {
        if (!Solve(p,cal,s.innerHole,angle,travel[0],travel[1],s.suspension,travel[2],travel[3])) return false;
        double worst=0;
        for (int i=0;i<4;++i)
        {
            auto patch=Contact(p.Wheel(i),normal);
            double error=trace[i]-(patch-Suspension(i).center+Z*TireRadiusMM).Dot(normal);
            double next=travel[i]+error;
            if (stops)
            {
                stops[i]=Constrain(limits[i],trace[i],next);
                next=stops[i].travel;
            }
            worst=std::max(worst,std::abs(next-travel[i]));
            if (std::abs(next-travel[i])>=.0001) travel[i]=next;
        }
        if (worst<.0001) return true;
    }
    return false;
}

struct Reading
{
    Pose pose;
    double height[4]{},camber[4]{},load[4]{},travel[4]{};
    double heave=4,pitch=0,roll=0;
    double Toe(int i) const { return (i%2?-1.:1.)*pose.Wheel(i).yaw; }
};

inline bool Settle(const Setup& s,Reading& r)
{
    if (!s.drivetrain.Valid() || !s.power.Fits() || !s.tires[0].Fits(true) || !s.tires[1].Fits(false)) return false;
    const auto mass=Weigh(s.power);
    for (const auto& m:s.suspension.front) if (!m.Valid()) return false;
    for (const auto& shock:s.suspension.shocks)
        if (!(shock.stroke>shock.internal+shock.external)) return false;
    r=Reading{};
    const SuspensionSetup stock;
    for (int i=0;i<4;++i)
    {
        auto a=s.suspension.corner[i];
        if (!(std::abs(s.suspension.geometry.wheel[i].toe)<=Alignment::TrimLimit(i))) return false;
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
        double vertical=-mass.grams*.0098, pitch=0, roll=0;
        bool supported=true;
        for (int i=0;i<4;++i)
        {
            const auto& wheel=r.pose.Wheel(i);
            auto patch=Contact(wheel,normal);
            const auto& shock=s.suspension.shocks[i/2];
            const auto range=Limits(i,shock,&s.suspension);
            r.load[i]=Spring(i,r.travel[i],s.suspension.corner[i].collar,shock,&s.suspension);
            vertical+=r.load[i];
            pitch+=r.load[i]*(patch.x-mass.center.x);
            roll+=r.load[i]*(patch.y-mass.center.y);
            auto c=Suspension(i).center;
            r.height[i]=8.5+r.heave+c.x*r.pitch+(i%2?32:-32)*r.roll;
            r.camber[i]=(i%2?-1:1)*std::asin(Axle(wheel).Dot(normal))/Rad;
            supported &= trace[i]>-Droop && trace[i]<Bump && r.travel[i]>range.low && r.travel[i]<range.high && r.load[i]>.01 && r.height[i]>0;
        }
        if (std::abs(vertical)<.0001 && std::abs(pitch)<.01 && std::abs(roll)<.01) return supported;
        r.heave+=vertical*.22;
        r.pitch+=pitch*.22/(141.5*141.5);
        r.roll+=roll*.22/(111*111);
    }
    return false;
}

// Project the upper and lower links into the front view. Homogeneous
// intersection keeps parallel arms (an instant centre at infinity) finite.
// The contact-to-instant-centre slope converts tire side force into the
// vertical reaction carried through the links, positive on the outside.
struct LoadPath
{
    double slope=0,centerHeight=0;
};
inline LoadPath Reaction(int i,const SuspensionSetup& setup,const Upright& wheel)
{
    auto g=setup.Resolve(i);
    auto line=[](Point a,Point b) {
        return Point{a.y,a.z,1}.Cross({b.y,b.z,1});
    };
    Point ic=line(g.hinge,wheel.Carrier(Suspension(i).lower)).Cross(line(setup.Mount(i),wheel.Carrier(g.upper)));
    Point patch=Contact(wheel);
    double span=ic.x-patch.y*ic.z;
    if (std::abs(span)<1.e-6) return {};
    double slope=(ic.y-patch.z*ic.z)/span;
    return {slope,-patch.y*slope};
}

// Keep the stock spring and damper if the linkage cannot close. In either
// case a traced tire cannot apply tension to the carpet. Forces are in cN.
inline double SupportedLoad(double springForce, double fittedCorrection, bool fitted, bool extended=false)
{
    // A blocking reference trace can still be below the tire at full
    // extension. Neither preload nor damping can support the car there.
    if (fitted && extended) return 0;
    return std::max(0., springForce + (fitted ? fittedCorrection : 0.));
}

// A positive bar reaction loads A and unloads B. With no unsprung
// body in this model the bar can only redistribute supported load.
inline double BarTransfer(double requested,double loadA,double loadB)
{
    if (loadA<=0 || loadB<=0) return 0;
    return std::clamp(requested,-loadA,loadB);
}

enum class Field { Collar, Length, Height, Camber, Hole, Washers, Toe };

inline bool Adjust(Setup& s,Reading& out,int axle,int side,Field field,double value,bool relative=false)
{
    if (axle<0 || axle>1 || side<0 || side>2 || !std::isfinite(value)) return false;
    Setup draft=s;
    Reading r;
    if (!Settle(s,r)) return false;
    if (field==Field::Hole || field==Field::Washers)
    {
        if (axle || value!=std::round(value) || std::abs(value)>3) return false;
        for (int i=0;i<2;++i)
        {
            if (side && side!=i+1) continue;
            auto& mount=draft.suspension.front[i];
            auto& parameter=field==Field::Hole?mount.hole:mount.washers;
            parameter=int(value)+(relative?parameter:0);
        }
        if (!Settle(draft,r)) return false;
        s=draft;
        out=r;
        return true;
    }
    const int first=axle*2+(side==2), count=side?1:2;
    bool height=field==Field::Height;
    auto adjuster=[&](Setup& model,int j)->double& {
        if (field==Field::Toe) return model.suspension.geometry.wheel[first+j].toe;
        auto& a=model.suspension.corner[first+j];
        return height || field==Field::Collar?a.collar:a.length;
    };
    if (field==Field::Collar || field==Field::Length)
    {
        for (int j=0;j<count;++j)
            adjuster(draft,j)=value+(relative?adjuster(s,j):0);
        if (!Settle(draft,r)) return false;
        s=draft;
        out=r;
        return true;
    }
    auto measured=[&](const Reading& state,int j){
        if (field==Field::Toe) return state.Toe(first+j);
        return height?state.height[first+j]:state.camber[first+j];
    };
    double goal[2]{};
    for (int j=0;j<count;++j) goal[j]=value+(relative?measured(r,j):0);
    // Solve both targets together. A one-sided preload changes the opposite
    // reading through chassis roll, even with its adjuster held still.
    for (int pass=0;pass<12;++pass)
    {
        double error[2]{},slope[2][2]={{1,0},{0,1}};
        for (int j=0;j<count;++j) error[j]=goal[j]-measured(r,j);
        if (std::max(std::abs(error[0]),std::abs(error[1]))<.002)
        {
            s=draft;
            out=r;
            return true;
        }
        for (int j=0;j<count;++j)
        {
            Reading sample;
            Setup probe=draft;
            double step=.005;
            adjuster(probe,j)+=step;
            if (!Settle(probe,sample))
            {
                step=-step;
                adjuster(probe,j)=adjuster(draft,j)+step;
                if (!Settle(probe,sample)) return false;
            }
            for (int k=0;k<count;++k) slope[k][j]=(measured(sample,k)-measured(r,k))/step;
        }
        double determinant=slope[0][0]*slope[1][1]-slope[1][0]*slope[0][1];
        if (std::abs(determinant)<1e-8) return false;
        bool moved=false;
        for (double fraction=1;fraction>=.03125;fraction*=.5)
        {
            Setup next=draft;
            adjuster(next,0)+=fraction*(error[0]*slope[1][1]-error[1]*slope[0][1])/determinant;
            if (count==2) adjuster(next,1)+=fraction*(error[1]*slope[0][0]-error[0]*slope[1][0])/determinant;
            if (Settle(next,r)) { draft=next; moved=true; break; }
        }
        if (!moved) return false;
    }
    return false;
}

// Adjust the actual collars, links and ties. Each adjustment can disturb
// the others, so only publish a draft after checking all targets together.
inline bool MatchIslandAlignment(Setup& car)
{
    Setup draft=car;
    Reading r;
    for (int pass=0;pass<12;++pass)
    {
        for (int axle:{0,1})
            if (!Adjust(draft,r,axle,0,Field::Height,11) ||
                !Adjust(draft,r,axle,0,Field::Camber,-2)) return false;
        if (!Adjust(draft,r,0,0,Field::Toe,0)) return false;
        bool matched=true;
        for (int i=0;i<4;++i)
            matched &= std::abs(r.height[i]-11)<.005 && std::abs(r.camber[i]+2)<.005;
        if (matched) { car=draft; return true; }
    }
    return false;
}
}
