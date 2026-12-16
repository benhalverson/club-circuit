#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace B74
{
// Oil is always entered, stored and displayed in K. -1 is unmeasured.
struct Differential
{
    std::string type="Gear", gears="Metal", description="4 x LTC";
    double oil=-1;
    bool Valid() const
    {
        return (type=="Gear" || type=="Open" || type=="Spool") &&
            (oil==-1 || (oil>=1 && oil<=200));
    }
    // Relax a fraction of relative speed, never reverse the slip.
    // Equivalent inertia at one wheel in kg cm^2. Return kg cm^2/s^2.
    double Transfer(double delta,double dt,double inertia) const
    {
        if (dt<=0 || inertia<=0 || type=="Open") return 0;
        double fraction=1;
        if (type!="Spool")
        {
            if (oil<1) return 0; // original uncoupled split
            fraction=-std::expm1(-dt*12*std::sqrt(oil/10));
        }
        return .5*inertia*delta*fraction/dt;
    }
};

struct Drivetrain
{
    Differential axle[2], center;
    std::string layout="Decoupled", material="Unknown", padStack="Unknown";
    double pads=2, turns=-1;
    bool CenterDiff() const { return layout=="Center diff"; }
    bool Valid() const
    {
        return (CenterDiff() || layout=="Decoupled" || layout=="Slipper") &&
            axle[0].Valid() && axle[1].Valid() && center.Valid() &&
            pads>=1 && pads<=6 && pads==std::floor(pads) && (turns==-1 || (turns>=0 && turns<=5));
    }
    // Provisional wheel-side torque limit. Leave unmeasured builds on
    // the original motor torque ceiling. Pad compound/part IDs are metadata.
    double Capacity() const
    {
        return CenterDiff() || turns<0?1.e12:10000.*.85*pads/(1.+2.*turns);
    }
};

struct DriveStats
{
    // Absolute peaks per run. Entry at 30 degrees/s, exit below 15.
    enum Index { FL,FR,RL,RR,FrontRPM,RearRPM,FrontTorque,RearTorque,SlipMS,EntryYaw,ExitSpeed,ExitYaw,Count };
    std::array<double,Count> data{};
    bool turning=false;
    double pendingYaw=0;
    DriveStats() { data[EntryYaw]=data[ExitSpeed]=data[ExitYaw]=-1; }
    void Corner(double speed,double yaw)
    {
        if (speed<1) { turning=false; return; }
        if (!turning && yaw>=30)
        {
            turning=true;
            pendingYaw=yaw;
        }
        else if (turning && yaw<15)
        {
            turning=false;
            data[EntryYaw]=pendingYaw;
            data[ExitSpeed]=speed*3.6;
            data[ExitYaw]=yaw;
        }
    }
};

// Unloaded wheels must still exchange torque above the stock spin cap.
inline double FreeSpin(double omega,double drive,double brake,double dt,double inertia,double limit)
{
    const double cap=std::max(limit,std::abs(omega));
    const double driven=std::clamp(omega+drive*dt/inertia,-cap,cap);
    return std::copysign(std::max(0.,std::abs(driven)-std::max(0.,brake)*dt/inertia),driven);
}

struct DriveForces
{
    // Chaos chooses brake or drive. Give it one net demand, preserving
    // its stop clamp for deceleration and static braking at zero speed.
    void BlendBrake(int i,double speed)
    {
        if (brake[i]<=0 || drive[i]==0) return;
        const double direction=std::copysign(1.,speed==0?drive[i]:speed);
        const double net=direction*drive[i]-brake[i];
        drive[i]=direction*std::max(0.,net);
        brake[i]=std::max(0.,-net);
    }
    double drive[4]{}, brake[4]{}, transfer[3]{};
    bool slipping=false;
    void Resolve(const Drivetrain& d,const double* omega,double dt,double inertia)
    {
        if (dt<=0) return;
        double requested=0,braking=0;
        for (int i=0;i<4;++i)
        {
            requested+=std::abs(drive[i]);
            braking+=brake[i];
        }
        slipping=requested>d.Capacity();
        for (int i=0;i<4;++i)
        {
            if (slipping) drive[i]*=d.Capacity()/requested;
            // The stock chassis already has rear-biased decoupled braking.
            if (d.layout!="Decoupled") brake[i]=braking*.25;
        }
        // Relative wheel speeds and the axle-mean difference are orthogonal
        // modes for equal wheel inertias. Equal and opposite torques in each
        // mode conserve angular momentum, including during flight.
        for (int a=0;a<2;++a)
        {
            int i=2*a;
            transfer[a]=d.axle[a].Transfer(omega[i]-omega[i+1],dt,inertia);
            drive[i]-=transfer[a];
            drive[i+1]+=transfer[a];
        }
        if (d.CenterDiff())
        {
            const double delta=.5*(omega[0]+omega[1]-omega[2]-omega[3]);
            transfer[2]=d.center.Transfer(delta,dt,inertia);
            for (int i=0;i<4;++i) drive[i]+=(i<2?-1:1)*transfer[2];
        }
    }
};
}
