#pragma once
#include <cmath>
#include <string>

namespace B74
{
// Settings are relative to the Fusion assembly unless the sheet specifies a
// dimension. Grid coordinates are viewed from the car, positive out and up.
struct ArmInsert
{
    double out=0, up=0;
};
struct Alignment
{
    // Front trim sets a reference tie length. Its range must accommodate
    // bump steer and offset plates when targeting a measured neutral toe.
    static constexpr double TrimLimit(int i) { return i<2?12.:4.; }
    ArmInsert forward, aft;
    double toe=0, shim=0, hex=5, axle=3, hub=0;
    // The captured assembly already has 31383 spacers under the outer
    // studs and rear link mounts, and a 31383 + 31382 stack on the rack.
    static constexpr double OuterStack=2, LinkStack=2, RackStack=3;
    double inner=1, innerSpace=0, outer=1, outerSpace=OuterStack, linkSpace=LinkStack;
    double rackHole=1, rackSpace=RackStack, plateSpace=0;
    double caster=9;
    bool reverseInner=false, reverseOuter=false, reverseRack=false, reversePlate=false;
};
struct AxleHardware
{
    std::string arm="Kit", tower="Kit", shaft="CVA", forwardBlock="Kit", aftBlock="Kit";
    double bar=-1, diff=-1;
    double armDrop=0, towerLift=0;
    // Equal material and lever length assumed. The diameter corresponding
    // to the existing Chaos scaling is provisional, not a measured rate.
    double BarScale(bool rear) const
    {
        if (bar<0) return 1;
        double ratio=bar/(rear?1.9:1.7);
        return ratio*ratio*ratio*ratio;
    }
};
struct GeometryPackage
{
    AxleHardware hardware[2];
    Alignment wheel[4];
    std::string rack="Kit", plate="Kit";
    double plateOffset=0;
    GeometryPackage()
    {
        for (int i=2;i<4;++i) wheel[i].hex=6;
    }
};
}
