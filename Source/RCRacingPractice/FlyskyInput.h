#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace Flysky
{
using Axes = std::array<int,8>; // X Y Z Rx Ry Rz slider 0/1, 0..65535

struct Command
{
    float Steering=0, Throttle=0, Brake=0;

    bool Neutral() const
    {
        return std::abs(Steering)<.03f && Throttle<.03f && Brake<.03f;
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

struct Calibration
{
    Axes Neutral{};
    Profile Draft;
    int Step=0;
    bool Record(const Axes& Raw)
    {
        Range R=Range::Detect(Neutral,Raw);
        if (Step && !R.Valid()) return false;
        switch (Step)
        {
        case 0: Neutral=Raw; break;
        case 1: Draft.Left=R; break;
        case 2:
            if (!Profile::Opposite(Draft.Left,R)) return false;
            Draft.Right=R;
            break;
        case 3:
            if (R.Axis==Draft.Left.Axis) return false;
            Draft.Gas=R;
            break;
        case 4:
            Draft.Brake=R;
            if (!Draft.Valid()) return false;
            break;
        default: return false;
        }
        ++Step;
        return true;
    }
};
}
