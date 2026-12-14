#pragma once

#include "Async/Async.h"
#include "FlyskyProfiles.h"
#include "FlyskyWindows.h"

#if PLATFORM_WINDOWS
namespace Flysky
{
struct Controller : DeviceInfo
{
    GUID Instance{};
    bool IsRadio() const
    {
        return Known!=Model::Unknown || (Product&0xffff)==0x284e ||
            Name.Contains(TEXT("Flysky")) || Name.Contains(TEXT("Noble")) || Name.Contains(TEXT("NB4"));
    }
};

// No background task holds a pointer to a pawn, viewport or acquired stick.
class Discovery
{
    TFuture<std::vector<Device>> Pending;
    double Next=0;
    bool Cycle=false;
public:
    TArray<Controller> Found;
    bool Searching() const { return Pending.IsValid(); }
    void Invalidate() { Pending={}; Cycle=false; Next=0; Found.Reset(); }

    bool Update(bool bCycle,bool Connected,bool Fixture,bool Unplugged)
    {
        Cycle|=bCycle;
        if (!Cycle && !Searching() && (Connected || FPlatformTime::Seconds()<Next)) return false;
        if (!Fixture && !Searching())
        {
            Pending=Async(EAsyncExecution::ThreadPool,[] { return WindowsInput().List(); });
            return false;
        }
        if (!Fixture && !Pending.IsReady()) return false;
        Found.Reset();
        Next=FPlatformTime::Seconds()+(Fixture?0.:1.);
        if (Fixture)
        {
            // Synthetic products and independent GUIDs. Neither assigns an NB4 hardware PID.
            if (!Unplugged) Found.Add(Controller{{TEXT("12345678-1111-2222-3333-123456789ABC"),
                TEXT("Simulated Pro+"),0x1001FFFF,Model::ProPlus},{}});
            Found.Add(Controller{{TEXT("87654321-AAAA-BBBB-CCCC-123456789ABC"),
                TEXT("Simulated Flysky"),0x1003FFFF,Model::Unknown},{}});
        }
        else
        {
            for (const Device& D : Pending.Consume())
            {
                const FString Name(D.Name.c_str());
                if (Name.Contains(TEXT("3Dconnexion")) || Name.Contains(TEXT("Xbox"))) continue;
                const bool Pro=D.Product==0x8D0C284E;
                Found.Add(Controller{{FString(D.Id.c_str()),Pro?FString(TEXT("Flysky Noble Pro+ EN")):Name,
                    D.Product,Pro?Model::ProPlus:Model::Unknown},D.Instance});
            }
        }
        return true;
    }

    const Controller* Choose(const FString& Selected,const FString& Preferred)
    {
        const FString& Target=Selected.IsEmpty()?Preferred:Selected;
        int32 Index=Found.IndexOfByPredicate([&](const Controller& D) {
            return D.Key()==Target || (Selected.IsEmpty() && D.Id==Target);
        });
        if (Cycle && Found.Num()) Index=(Index+1)%Found.Num();
        else if (Target.IsEmpty()) Index=Found.IndexOfByPredicate([](const Controller& D){ return D.IsRadio(); });
        Cycle=false;
        return Found.IsValidIndex(Index)?&Found[Index]:nullptr;
    }
};
}
#endif
