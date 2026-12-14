#pragma once

#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>

namespace Flysky
{
using Axes = std::array<int,8>; // X Y Z Rx Ry Rz slider 0/1, 0..65535
using Buttons = std::bitset<128>;

enum class Recovery { None, Marshal, Retry };
struct Bindings
{
    int Marshal=-1, Retry=-1;
    bool Valid() const
    {
        return Marshal>=-1 && Marshal<128 && Retry>=-1 && Retry<128 &&
            (Marshal<0 || Marshal!=Retry);
    }
    Recovery Match(const Buttons& Edges) const
    {
        if (!Valid() || Edges.count()!=1) return Recovery::None;
        if (Marshal>=0 && Edges[Marshal]) return Recovery::Marshal;
        if (Retry>=0 && Edges[Retry]) return Recovery::Retry;
        return Recovery::None;
    }
};

struct ButtonMonitor
{
    Buttons Down;
    bool Sampled=false;
    Buttons Read(Buttons Raw)
    {
        const Buttons Rising=Sampled ? Raw & ~Down : Buttons{};
        Sampled=true;
        Down=Raw;
        return Rising;
    }
};

struct Command
{
    float Steering=0, Throttle=0, Brake=0;

    bool Neutral() const
    {
        return std::abs(Steering)<.03f && Throttle==0 && Brake==0;
    }
};

// Only an explicit request can leave local control. Losing acquisition
// invalidates the request even if DirectInput recovers in the same frame.
struct Handoff
{
    enum class State { Local, Waiting, Active };
    State Mode=State::Local;
    double Seconds=0;
    bool Timing=false;
    void Reset() { Mode=State::Local; Seconds=0; Timing=false; }
    void Toggle()
    {
        if (Mode==State::Local) Mode=State::Waiting;
        else Reset();
    }
    bool Override(Command Radio,bool LocalIdle,double Dt)
    {
        if (Mode==State::Waiting)
        {
            const bool Idle=LocalIdle && Radio.Neutral();
            Seconds=Timing && Idle?Seconds+std::clamp(Dt,0.,.04):0.;
            Timing=Idle;
            if (Seconds>=.1) Mode=State::Active;
        }
        return Mode==State::Active;
    }
};

struct Range
{
    int Axis=-1, Center=0, End=0;
    bool Valid() const
    {
        return Axis>=0 && Axis<8 && Center>=0 && End>=0 && Center<=65535 && End<=65535
            && std::abs(End-Center)>=1024;
    }
    float Value(const Axes& Raw) const
    {
        return std::clamp(float(Raw[Axis]-Center)/(End-Center),0.f,1.f);
    }
    static Range Detect(const Axes& Neutral, const Axes& Sample)
    {
        Range Best;
        for (int I=0; I<8; ++I)
            if (std::abs(Sample[I]-Neutral[I])>std::abs(Best.End-Best.Center))
                Best={I,Neutral[I],Sample[I]};
        return Best;
    }
};

struct Profile
{
    Range Left,Right,Gas,Brake;
    std::array<Range*,4> Ordered() { return {&Left,&Right,&Gas,&Brake}; }
    static bool Opposite(const Range& A,const Range& B)
    {
        return A.Axis==B.Axis && A.Center==B.Center && (A.End<A.Center)!=(B.End<B.Center);
    }
    bool Valid() const
    {
        return Left.Valid() && Right.Valid() && Gas.Valid() && Brake.Valid() &&
            Opposite(Left,Right) && Gas.Axis!=Left.Axis && Brake.Axis!=Left.Axis &&
            (Gas.Axis!=Brake.Axis || Opposite(Gas,Brake));
    }
    Command Map(const Axes& Raw) const
    {
        if (!Valid()) return {};
        // The Pro+ trigger can alternate between adjacent reports at rest
        // (~0.94% travel). Suppress idle torque without rescaling the curve.
        const float GasValue=Gas.Value(Raw), BrakeValue=Brake.Value(Raw);
        return {Right.Value(Raw)-Left.Value(Raw),GasValue<.01f?0.f:GasValue,BrakeValue<.01f?0.f:BrakeValue};
    }
};

enum class Stage { Neutral, Left, Right, Throttle, Brake, Release, Count };

struct Calibration
{
    Axes Neutral{};
    Profile Draft;
    Stage Step=Stage::Neutral;
    bool Record(const Axes& Raw)
    {
        Range R=Range::Detect(Neutral,Raw);
        if (Step!=Stage::Neutral && !R.Valid()) return false;
        switch (Step)
        {
        case Stage::Neutral: Neutral=Raw; break;
        case Stage::Left: Draft.Left=R; break;
        case Stage::Right:
            if (!Profile::Opposite(Draft.Left,R)) return false;
            Draft.Right=R;
            break;
        case Stage::Throttle:
            if (R.Axis==Draft.Left.Axis) return false;
            Draft.Gas=R;
            break;
        case Stage::Brake:
            Draft.Brake=R;
            if (!Draft.Valid()) return false;
            break;
        default: return false;
        }
        Step=static_cast<Stage>(static_cast<int>(Step)+1);
        return true;
    }
};
}
