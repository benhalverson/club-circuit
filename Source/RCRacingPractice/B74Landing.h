#pragma once
#include <algorithm>
#include <cmath>

namespace B74
{
// First jump after a rolling approach. All times are physics seconds.
struct Landing
{
    double air=0, elapsed=0, stable=0, previousZ=0, previousDt=0;
    bool compressed[4]{};
    bool rolling=false, landed=false, bottom=false;
    double speed=0, pitch=0, grip=0, peakG=0, recovery=-1, settled=-1;
    double compression[2]{}, rebound=0, hits=0;
    void Sample(double dt,int contacts,double horizontal,double vz,double angle,double friction,
                const double* travel,const double* rest,bool atStop)
    {
        if (elapsed>=1.5 || dt<=0) return;
        if (!landed)
        {
            if (!contacts && rolling) air+=dt;
            else if (contacts)
            {
                if (air>=.04)
                {
                    landed=true;
                    pitch=angle;
                }
                else
                {
                    rolling=horizontal>.5 && (rolling || contacts==4);
                    speed=horizontal;
                    grip=friction;
                    air=0;
                }
            }
        }
        if (landed)
        {
            if (contacts==4 && recovery<0) recovery=elapsed;
            if (previousDt>0) peakG=std::max(peakG,(vz-previousZ)/(previousDt*9.81));
            bool calm=contacts==4;
            for (int i=0;i<4;++i)
            {
                const double displacement=travel[i]-rest[i];
                compression[i/2]=std::max(compression[i/2],displacement);
                compressed[i] |= displacement>0;
                if (compressed[i]) rebound=std::max(rebound,-displacement);
                calm &= std::abs(displacement)<1;
            }
            if (atStop && !bottom) ++hits;
            bottom=atStop;
            stable=calm?stable+dt:0;
            elapsed+=dt;
            if (stable>=.1 && settled<0) settled=elapsed-stable;
        }
        previousDt=dt;
        previousZ=vz;
    }
};
}
