#pragma once

// Independent of the engine so the same mechanism can be exercised on the bench.
// Millimetres in chassis space (+X forward, +Y right, +Z up), angles in degrees.
#include <algorithm>
#include <cmath>
#include <array>
#include "B74Geometry.h"
#include "B74Power.h"
#include "B74Drivetrain.h"
#include "B74Tires.h"

namespace B74
{
constexpr double Rad = 0.017453292519943295;
struct Point
{
    double x=0, y=0, z=0;
    Point operator+(Point p) const { return {x+p.x,y+p.y,z+p.z}; }
    Point operator-(Point p) const { return {x-p.x,y-p.y,z-p.z}; }
    Point operator*(double s) const { return {x*s,y*s,z*s}; }
    double Dot(Point p) const { return x*p.x+y*p.y+z*p.z; }
    Point Cross(Point p) const { return {y*p.z-z*p.y,z*p.x-x*p.z,x*p.y-y*p.x}; }
    double Length() const { return std::sqrt(Dot(*this)); }
    Point Unit() const { return *this*(1/Length()); }
};

constexpr Point CAD(double right, double forward, double height)
{
    return {forward-172.565,right,height+8.5};
}
constexpr Point X{1,0,0}, Y{0,1,0}, Z{0,0,1};

struct Rotation
{
    Point origin, axis=Z;
    double degrees=0;
    Point Vector(Point v) const
    {
        double c=std::cos(degrees*Rad), s=std::sin(degrees*Rad);
        return v*c + axis.Cross(v)*s + axis*(axis.Dot(v)*(1-c));
    }
    Point Move(Point p) const { return origin+Vector(p-origin); }
};

// Reference ball cup and pivot origins from B74_cad.npz, straight assembly.
// Keep mesh references fixed even when tuning rod lengths or changing holes.
constexpr Point Shaft=CAD(38.07,247.37,9.40), Ball=CAD(38.05,240.72,29.40);
constexpr Point InputBall=CAD(-19.89,251.84,29.20);
struct Side
{
    Point post, bushing, inner, outer, hinge, lower, upperBase, upper, kingpin, center;
};
constexpr Side Sides[2]={
    {CAD(-20.06,265.99,15),CAD(-20.28,284.48,25.8),CAD(-28.25,286.49,21.75),
     CAD(-94.67,295.95,30.79),CAD(-22.56,318.08,8.41),CAD(-94.56,318.26,11),
     CAD(-23.75,300.83,31.09),CAD(-88.25,304.43,42.06),CAD(-100.96,318.26,11),{141.5,-117.15,32.5}},
    {CAD(20.15,266.47,15),CAD(19.92,284.97,25.8),CAD(27.84,287.17,21.75),
     CAD(94.36,295.95,30.79),CAD(22.25,318.08,8.41),CAD(94.25,318.26,11),
     CAD(23.68,300.83,31.09),CAD(87.94,304.43,42.06),CAD(100.65,318.26,11),{141.5,117.15,32.5}}
};

struct Geometry
{
    Point hinge,lower,base,upper,center,pin,top,foot;
    // First install the rigid arm between the two inserts. The suspension
    // swing is a separate rotation about the installed pin.
    Rotation installation{hinge};
    Point Installed(Point reference) const
    {
        return hinge+installation.Vector(reference-installation.origin);
    }
};

inline Geometry Suspension(int i)
{
    double side=i%2?1.:-1.;
    if (i<2)
    {
        const auto& f=Sides[i];
        return {f.hinge,f.lower,f.upperBase,f.upper,f.center,Point{1,0,.1405}.Unit(),
            CAD(side*26,316.65,60.83),CAD(side*60.9,333.65,9.66)};
    }
    // The 92187 pins and 92308 ball cups in the assembly are slightly
    // asymmetric. A mirrored average misses the right outer ball by 0.21 mm.
    const bool left=i==2;
    return {left?CAD(-22.247,26.518,7.613):CAD(22.213,26.518,7.613),
        left?CAD(-95.109,31.061,12.738):CAD(95.085,30.878,12.738),
        left?CAD(-22.523,33.335,22.801):CAD(22.503,33.335,22.801),
        left?CAD(-87.573,29.658,41.321):CAD(87.546,29.494,41.321),
        {-141.5,side*104.3,32.5},Point{1,left?.05369:-.05113,.03492}.Unit(),
        CAD(side*33.60,51.98,62.74),CAD(side*72.05,46.44,8.42)};
}

// Pin centers at either end of the 74 mm front and 66 mm rear CVAs.
inline Point Outdrive(int i)
{
    constexpr Point pins[]={CAD(-26.593,316.001,21.839),CAD(26.285,316.001,21.839),
        CAD(-26.730,25.935,19),CAD(26.693,25.935,19)};
    return pins[i];
}

inline Point AxleJoint(int i)
{
    constexpr Point pins[]={CAD(-100.509,314.052,24.772),CAD(100.201,314.052,24.772),
        CAD(-92.432,30.551,23.232),CAD(92.408,30.374,23.232)};
    return pins[i];
}

struct Adjusters
{
    // Collar travel from the Fusion position, positive towards the spring cup.
    double collar=0, length=0;
};

// 92314 tower, installed inner column. The three overlapping bores
// are measured in the tower plane. A washer follows the stud axis.
constexpr Point StudAxis{-.995228525,0,-.097571424};
constexpr Point DownTower{.097571424,0,-.995228525};
struct Mounting
{
    int hole=0, washers=0;
    Point Bore() const { return DownTower*(hole==0?0.:hole==1?2.6284:5.1426); }
    Point Offset() const { return Bore()+StudAxis*washers; }
    bool Valid() const { return hole>=0 && hole<3 && washers>=0 && washers<=3; }
};

// Dimensions in mm, spring rate N/mm, oil in the manufacturer's wt scale.
// Reference geometry uses the original CAD seat and the stock wheel rate.
struct Shock
{
    double holes=2, diameter=1.7, thickness=2.5, oil=37.5;
    double rate=0, freeLength=20, internal=0, external=6, stroke=23.5;
    double eyelet=2, cup=0, tower=2, arm=1;
    std::string maker="Unknown", spring="Stock", piston="Stock", cupName="Stock";
    static Shock Stock(bool rear)
    {
        Shock s;
        if (rear) { s.diameter=1.8; s.oil=32.5; s.freeLength=35; s.external=4; s.stroke=28; s.eyelet=0; s.arm=2; }
        return s;
    }
    Geometry Anchors(int i) const { return Anchors(i,Suspension(i)); }
    Geometry Anchors(int i,Geometry g) const
    {
        const double side=i%2?1.:-1.;
        g.top=g.top+Y*(side*(tower-2)*2.5);
        g.foot=g.foot+g.installation.Vector(Y*(side*(arm-(i<2?1:2))*3.));
        return g;
    }
    double Damping(bool rear) const
    {
        const double bore=(rear?1.8:1.7)/diameter;
        return std::clamp(oil/(rear?32.5:37.5)*thickness/2.5*(2/holes)*std::pow(bore,4),.25,4.);
    }
};

struct SuspensionSetup
{
    Shock shocks[2]={Shock::Stock(false),Shock::Stock(true)};
    Mounting front[2];
    Adjusters corner[4];
    GeometryPackage geometry;
    SuspensionSetup()
    {
        for (int i=0;i<4;++i)
        {
            auto g=Suspension(i);
            corner[i].length=(g.upper-g.base).Length();
        }
    }
    // Provisional 0.5 mm grid pitch and 40 mm block span. Preserve the
    // original hinge axis exactly when both inserts are centered.
    Point Insert(int i,bool forward) const
    {
        const auto& w=geometry.wheel[i];
        auto m=forward?w.forward:w.aft;
        return {0,(i%2?.5:-.5)*m.out,.5*m.up};
    }
    Point Shift(int i) const
    {
        return (Insert(i,true)+Insert(i,false))*.5+X*geometry.wheel[i].shim;
    }
    double PinYaw(int i) const
    {
        return std::atan2(Insert(i,true).y-Insert(i,false).y,40.)/Rad;
    }
    static Point OuterAxis(int i)
    {
        // The front plate and caster studs share the kingpin inclination.
        // The 92180 rear bracket follows the tilted rear hinge.
        return i<2 ? Point{-.30573,0,1}.Unit() : Point{-.035,i%2?.0019:-.0019,1}.Unit();
    }
    static Point LinkMountAxis(int i) { return Point{i==2?-.05369:-.05113,i==2?1.:-1.,0}.Unit(); }
    Point LinkMountShift(int i) const
    {
        if (i<2) return {};
        // The pair of 89202 screws runs across the hub. Its spacers
        // move the whole bracket inboard independently of stud height.
        return LinkMountAxis(i)*(geometry.wheel[i].linkSpace-Alignment::LinkStack);
    }
    Geometry Resolve(int i) const
    {
        auto g=Suspension(i);
        const auto& w=geometry.wheel[i];
        const auto& hardware=geometry.hardware[i/2];
        const double side=i%2?1.:-1.;
        g.hinge=g.hinge+Shift(i);
        const auto delta=Insert(i,true)-Insert(i,false);
        if (delta.Dot(delta)>0)
        {
            const Point fitted=(g.pin+delta*(1./40)).Unit();
            const Point axis=g.pin.Cross(fitted);
            g.installation.axis=axis.Unit();
            g.installation.degrees=std::atan2(axis.Length(),g.pin.Dot(fitted))/Rad;
            g.pin=fitted;
        }
        g.lower=g.Installed(g.lower);
        g.foot=g.Installed(g.foot-Z*hardware.armDrop);
        g.top=g.top+Z*hardware.towerLift;
        g.center=g.center+Y*(side*(w.hex-(i<2?5:6)))+Z*(w.axle-3);
        const double stack=(w.reverseOuter?-w.outerSpace:w.outerSpace)-Alignment::OuterStack;
        g.upper=g.upper+Y*(side*(w.outer-1)*2)+LinkMountShift(i)+OuterAxis(i)*stack;
        return g;
    }
    Point Mount(int i) const
    {
        auto base=Suspension(i).base;
        const auto& w=geometry.wheel[i];
        if (i<2)
            return base+front[i].Bore()+StudAxis*((w.reverseInner?-1.:1.)*front[i].washers)
                +Y*((i?1.:-1.)*(w.inner-1)*2.5);
        return base+Z*((w.inner-1)*2.5)+X*((w.reverseInner?1.:-1.)*w.innerSpace);
    }
    Point RackBall(int i) const
    {
        const auto& w=geometry.wheel[i];
        return Sides[i].inner+X*((w.rackHole-1)*-2.)+Z*(Alignment::RackStack+(w.reverseRack?w.rackSpace:-w.rackSpace));
    }
    Point PlateBall(int i) const
    {
        const auto& w=geometry.wheel[i];
        return Sides[i].outer-X*geometry.plateOffset+OuterAxis(i)*((w.reversePlate?-1.:1.)*w.plateSpace);
    }
    Point Differential(int i) const
    {
        const double height=geometry.hardware[i/2].diff;
        return Outdrive(i)+Z*std::max(0.,height);
    }
    void ResetGeometry()
    {
        geometry={};
        for (auto& m:front) m={};
    }
    // June 9, 2024 Island Speedway. Only suspension hardware is copied.
    // The sheet leaves rear toe unspecified. Preserve the current trim.
    void IslandGeometry()
    {
        auto& g=geometry;
        g.hardware[0]={"#92328 FT gullwing","Kit","CVA","#92121","#92122",1.7,2};
        g.hardware[1]={"#92298 FT carbon","Kit","CVA","#92260 LRC","#92261 LRC",1.9,3};
        g.rack="Kit";
        g.plate="#92376 FT +2";
        g.plateOffset=2;
        for (int i=0;i<2;++i)
        {
            front[i]={0,0};
            auto& f=g.wheel[i];
            f={};
            f.shim=.5;
            f.forward=f.aft={-2,0};
            f.rackSpace=1;
            f.outerSpace=0;
            auto& r=g.wheel[i+2];
            // Forward arms and rearward hub are modeled as opposing 1 mm shifts.
            const double toe=r.toe;
            r={};
            r.toe=toe;
            r.hex=6;
            r.shim=1;
            r.hub=-1;
            r.forward={2,2};
            r.aft={-2,-2};
            r.outerSpace=2;
            r.linkSpace=0;
        }
    }
};

struct Setup
{
    double leftEPA=100, rightEPA=100;
    bool innerHole=false;
    SuspensionSetup suspension{};
    Power power{};
    Drivetrain drivetrain{};
    TireAssembly tires[2]={{Tread::PinSwag},{Tread::Mezzo}};
};

// Provisional until measured at 7.4 V. No load feedback in this model.
struct Calibration
{
    double center=0, leftTravel=13, rightTravel=12.2, leftStop=14, rightStop=13;
    double speed=1000, acceleration=200000, latency=0, deadband=0;
    double outerRadius=20, innerRadius=16.5;
    double servoRod=(Ball-InputBall).Length();
    double tie[2]={(Sides[0].outer-Sides[0].inner).Length(),(Sides[1].outer-Sides[1].inner).Length()};
};

struct Upright
{
    Rotation arm, camber, steer;
    Point travel, inner, center;
    double yaw=0;
    Point Carrier(Point p) const { return camber.Move(p)+travel; }
    Point Hub(Point p) const { return steer.Move(Carrier(p)); }
};

// Articulation at the wheel joint, in the current suspension pose. The
// ideal double Cardan splits the bend equally and cancels the speed ripple.
struct Driveshaft
{
    Point inner,outer;
    double bend;
    bool doubleCardan;
    double JointDegrees() const { return bend/Rad/(doubleCardan?2.:1.); }
    double ShaftRoll(double axleRoll) const
    {
        if (doubleCardan) return axleRoll;
        return std::atan2(std::sin(axleRoll),std::cos(axleRoll)*std::cos(bend));
    }
};

inline Driveshaft FittedShaft(int i,const SuspensionSetup& setup,const Upright& wheel)
{
    const auto inner=setup.Differential(i);
    const auto outer=wheel.Hub(AxleJoint(i)+Z*(setup.geometry.wheel[i].axle-3));
    const auto axis=wheel.steer.Vector(wheel.camber.Vector(Y));
    const double cosine=std::abs((outer-inner).Unit().Dot(axis));
    return {inner,outer,std::acos(std::min(1.,cosine)),setup.geometry.hardware[i/2].shaft=="DCV"};
}

struct Pose
{
    Rotation horn, crank[2], rack;
    Point hornBall, inputBall, rackShift;
    Upright front[2], rear[2];
    const Upright& Wheel(int i) const { return i<2?front[i]:rear[i-2]; }
    double error=0;
    Point Rack(Point p) const { return rack.Move(p)+rackShift; }
};

// Intersection of a rotating ball's circle with a rod-length sphere.
// Solve a cos(t)+b sin(t)=c on the branch containing the assembly pose.
// Reject tangency and over-centre motion instead of jumping to the other root.
inline bool Intersection(double a,double b,double c,Rotation& rot)
{
    double d=a*a+b*b-c*c;
    if (!(d>1e-8) || std::abs(b)<1e-6) return false;
    double root=std::copysign(std::sqrt(d),b);
    rot.degrees=std::atan2(b*c-a*root,a*c+b*root)/Rad;
    return std::abs(rot.degrees)<75;
}

inline bool Close(Rotation& rot,Point ball,Point fixed,double length,double& error)
{
    Point v=ball-rot.origin;
    Point r=v-rot.axis*v.Dot(rot.axis);
    Point delta=ball-r-fixed;
    if (!(length>0) || !Intersection(delta.Dot(r),delta.Dot(rot.axis.Cross(r)),
        (length*length-r.Dot(r)-delta.Dot(delta))*.5,rot)) return false;
    error=std::max(error,std::abs((rot.Move(ball)-fixed).Length()-length));
    return error<.1;
}

inline bool Swing(const Geometry& g,double mm,Rotation& arm)
{
    arm={g.hinge,g.pin};
    Point v=g.lower-g.hinge;
    Point r=v-g.pin*g.pin.Dot(v);
    return Intersection(r.z,g.pin.Cross(r).z,r.z+mm,arm);
}

inline bool Carrier(Upright& u,const SuspensionSetup& setup,int i,double mm,double& error)
{
    auto g=setup.Resolve(i);
    if (!Swing(g,mm,u.arm)) return false;
    // Rear hub spacers slide both pickups and the axle along the outer
    // hinge pin. Hex width alone offsets the wheel from the axle.
    const auto lower=Suspension(i).lower;
    const auto hub=i<2?g.lower:g.lower+g.pin*setup.geometry.wheel[i].hub;
    u.travel=u.arm.Move(hub)-lower;
    u.camber={lower,g.pin};
    if (!Close(u.camber,g.upper,setup.Mount(i)-u.travel,setup.corner[i].length,error)) return false;
    u.center=u.Carrier(g.center);
    if (i>=2)
    {
        u.yaw=setup.PinYaw(i)+(i%2?-1.:1.)*setup.geometry.wheel[i].toe;
        // Rotate about both hub pickups so toe cannot detach either link.
        // The inclined hinge already adds yaw. Solve for the remaining
        // rotation that puts the final axle perpendicular to the heading.
        u.steer={u.Carrier(lower),u.camber.Vector((g.upper-lower).Unit())};
        const Point heading{std::cos(u.yaw*Rad),std::sin(u.yaw*Rad),0};
        const Point axle=u.camber.Vector(Y);
        const Point parallel=u.steer.axis*u.steer.axis.Dot(axle);
        if (!Intersection(heading.Dot(axle-parallel),heading.Dot(u.steer.axis.Cross(axle)),
                          -heading.Dot(parallel),u.steer)) return false;
        u.center=u.Hub(g.center);
    }
    return true;
}

inline bool Solve(Pose& p,const Calibration& cal,bool inner,double angle,double leftMM,double rightMM,
    const SuspensionSetup& setup={},double rearLeft=0,double rearRight=0)
{
    p.error=0;
    p.horn={Shaft,X,-angle};
    p.hornBall=p.horn.Move(Ball+Z*((inner?cal.innerRadius:cal.outerRadius)-20));
    p.crank[0]={Sides[0].post,Z};
    p.crank[1]={Sides[1].post,Z};
    if (!Close(p.crank[0],InputBall,p.hornBall,cal.servoRod,p.error)) return false;
    p.inputBall=p.crank[0].Move(InputBall);
    Point left=p.crank[0].Move(Sides[0].bushing);
    Point span=Sides[1].bushing-Sides[0].bushing;
    if (!Close(p.crank[1],Sides[1].bushing,left,span.Length(),p.error)) return false;
    Point moved=p.crank[1].Move(Sides[1].bushing)-left;
    p.rack={Sides[0].bushing,Z,std::atan2(span.Cross(moved).z,span.Dot(moved))/Rad};
    p.rackShift=left-Sides[0].bushing;

    for (int i=0;i<2;++i)
    {
        const auto& s=Sides[i];
        auto& u=p.front[i];
        if (!Carrier(u,setup,i,i?rightMM:leftMM,p.error) ||
            !Carrier(p.rear[i],setup,i+2,i?rearRight:rearLeft,p.error)) return false;
        const auto& w=setup.geometry.wheel[i];
        const auto king=Rotation{{},Y,9-w.caster}.Vector(Point{-.30573,0,1}.Unit());
        const auto outer=setup.PlateBall(i);
        const auto rack=setup.RackBall(i);
        u.inner=p.Rack(rack);
        u.steer={u.Carrier(s.kingpin),u.camber.Vector(king)};
        // Toe trim changes tie length at the reference pose. Keep that
        // length fixed during suspension movement and rack travel.
        const Rotation trim{s.kingpin,king,(i?-1.:1.)*w.toe+setup.PinYaw(i)};
        const double length=cal.tie[i]+((trim.Move(outer)-rack).Length()-(outer-rack).Length());
        if (!Close(u.steer,u.Carrier(outer),u.inner,length,p.error)) return false;
        u.center=u.Hub(setup.Resolve(i).center);
        Point axle=u.steer.Vector(u.camber.Vector(Y));
        u.yaw=std::atan2(-axle.x,axle.y)/Rad;
        if (!std::isfinite(u.yaw)) return false;
    }
    return true;
}

enum class Source { Local, Radio };
struct Steering
{
    Calibration cal;
    Pose pose;
    double command=0,target=0,angle=0,velocity=0;
    bool stopped=false,failed=false;
    struct Sample { double time=0,value=0; };
    std::array<Sample,128> history{};
    unsigned head=0;
    double time=0;

    void Step(double dt,double input,const Setup& setup,double leftMM,double rightMM,Source source=Source::Local,double rearLeft=0,double rearRight=0)
    {
        StepWithSolver(dt,input,setup,source,[&](double shaft,Pose& candidate) {
            return Solve(candidate,cal,setup.innerHole,shaft,leftMM,rightMM,setup.suspension,rearLeft,rearRight);
        });
    }

    // Driving uses the fitted tire contacts and shock limits for each trial.
    // Bench fixtures supply travel directly.
    template<class Solver>
    void StepWithSolver(double dt,double input,const Setup& setup,Source source,Solver solve)
    {
        if (!(dt>0)) return;
        command=std::clamp(input,-1.,1.);
        double scale=source==Source::Radio?1.:(command<0?setup.leftEPA:setup.rightEPA)*.01;
        double request=cal.center+(std::abs(command)<=cal.deadband?0:command*scale*
            (command<0?cal.leftTravel:cal.rightTravel));
        target=std::clamp(request,-cal.leftStop,cal.rightStop);
        stopped=request!=target;
        history[head++%history.size()]={time,target};
        // Integrate in small increments so servo response does not depend on render FPS.
        double next=angle, rate=velocity;
        int count=static_cast<int>(std::ceil(dt*4000));
        double h=dt/count;
        for (int j=0;j<count;++j)
        {
            double goal=target;
            if (cal.latency>0)
            {
                goal=cal.center;
                for (unsigned k=1;k<=history.size();++k)
                {
                    auto sample=history[(head-k)%history.size()];
                    if (sample.time<=time+j*h-cal.latency) { goal=sample.value; break; }
                }
            }
            double distance=goal-next;
            double desired=std::copysign(std::min(cal.speed,std::sqrt(2*cal.acceleration*std::abs(distance))),distance);
            rate+=std::clamp(desired-rate,-cal.acceleration*h,cal.acceleration*h);
            if (rate*distance>=0 && std::abs(rate*h)>=std::abs(distance)) { next=goal; rate=0; }
            else next+=rate*h;
            if (next<=-cal.leftStop || next>=cal.rightStop)
            {
                next=std::clamp(next,-cal.leftStop,cal.rightStop);
                rate=0;
                stopped=true;
            }
        }
        time+=dt;
        Pose candidate;
        failed=false;
        if (!solve(next,candidate))
        {
            // Suspension motion can move the entire reachable interval off
            // neutral. Recheck the last angle at the new travel first.
            double reachable=angle,blocked=next;
            velocity=0;
            if (!solve(reachable,candidate))
            {
                reachable=cal.center;
                if (!solve(reachable,candidate))
                {
                    // Both ends of the attempted move are blocked. Find an
                    // interior pose before refining the stop toward the goal.
                    bool found=false;
                    for (int k=0;k<=64;++k)
                    {
                        reachable=-cal.leftStop+(cal.leftStop+cal.rightStop)*k/64.;
                        if (solve(reachable,candidate)) { found=true; break; }
                    }
                    if (!found) { failed=true; return; }
                }
            }
            for (int i=0;i<14;++i)
            {
                const double mid=(reachable+blocked)*.5;
                if (solve(mid,candidate)) reachable=mid;
                else blocked=mid;
            }
            // Republish contacts for the accepted angle, never the last trial.
            if (!solve(reachable,candidate)) { failed=true; return; }
            stopped=true;
            next=reachable;
            rate=0;
        }
        pose=candidate;
        angle=next;
        velocity=rate;
    }
};
}
