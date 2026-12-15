#pragma once
#include "B74Steering.h"

namespace B74
{
constexpr Point FusionPack=CAD(29.983125,118.779987,11.9);
inline Point PackCenter(const Power& p) { return FusionPack+X*p.battery.offset; }
inline Point TileCenter(const Power& p,const Ballast& tile)
{
    // Bare 2 mm chassis between the left guard and rear brace, CAD Y 70.5–94.5.
    if (tile.mount==Mount::Chassis) return CAD(-25,82.5+tile.x,2+tile.Height()/2);
    return {PackCenter(p).x+tile.x,45,30.6+tile.Height()/2};
}

struct MassProperties
{
    double grams=1620;
    Point center{-5,0,30};
    Point inertiaDelta{}; // about the new COM, kg cm², relative to the running Blueprint
};

inline MassProperties Weigh(const Power& p)
{
    MassProperties result;
    const Point origin=result.center;
    Point moment;
    auto inertia=[](Point r,Point size,double g) {
        auto axis=[](double x,double width){return x*x+width*width/12;};
        double a=axis(r.x,size.x), b=axis(r.y,size.y), c=axis(r.z,size.z);
        return Point{b+c,a+c,a+b}*(g*.00001);
    };
    auto add=[&](Point pos,Point size,double grams) {
        result.grams+=grams;
        moment=moment+(pos-origin)*grams;
        result.inertiaDelta=result.inertiaDelta+inertia(pos-origin,size,grams);
    };
    constexpr Point envelope{95.8,46.5,19.8};
    add(FusionPack,envelope,-Battery{}.grams);
    add(PackCenter(p),envelope,p.battery.grams);
    for (const auto& tile:p.weights)
        if (tile.grams) add(TileCenter(p,tile),{12,10,tile.Height()},tile.grams);
    auto shift=moment*(1/result.grams);
    result.center=origin+shift;
    result.inertiaDelta=result.inertiaDelta-inertia(shift,{},result.grams);
    return result;
}
}
