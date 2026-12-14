#include "B74Board.h"
#include "Kismet/GameplayStatics.h"

namespace
{
bool TestSession() { return FParse::Param(FCommandLine::Get(),TEXT("CarpetTest")); }
FString Slot() { return TestSession()?TEXT("B74BoardTest"):TEXT("B74Board"); }
bool UseSlot() { return !TestSession() || FParse::Param(FCommandLine::Get(),TEXT("BoardFixture")); }
}

B74::Setup LoadB74Setup(FString* Identity)
{
    B74::Setup Setup;
    if (Identity) *Identity=TEXT("B74.2 / Fusion");
    if (UseSlot() && UGameplayStatics::DoesSaveGameExist(Slot(),0))
    {
        auto* Data=Cast<UB74BoardSave>(UGameplayStatics::LoadGameFromSlot(Slot(),0));
        const bool HasMounts=Data && Data->Holes.Num()==2 && Data->Spacers.Num()==2;
        const bool Legacy=Data && Data->Version==1 && Data->Holes.IsEmpty() && Data->Spacers.IsEmpty();
        if (Data && (Legacy || (HasMounts && (Data->Version==1 || Data->Version==2))) && Data->Revision.IsValid() &&
            Data->Links.Num()==4 && Data->Collars.Num()==4 &&
            Data->Left>=0 && Data->Left<=108 && Data->Right>=0 && Data->Right<=107)
        {
            B74::Setup Candidate{Data->Left,Data->Right,Data->Inner};
            for (int I=0;I<4;++I) Candidate.suspension.corner[I]={Data->Collars[I],Data->Links[I]};
            if (HasMounts)
                for (int I=0;I<2;++I) Candidate.suspension.front[I]={Data->Holes[I],Data->Spacers[I]};
            B74::Reading Reading;
            if (B74::Settle(Candidate,Reading))
            {
                if (Identity) *Identity=TEXT("B74.2 / ")+Data->Revision.ToString();
                return Candidate;
            }
        }
        UE_LOG(LogTemp,Warning,TEXT("Invalid B74 board save. Restoring Fusion geometry."));
    }
    if (!TestSession())
    {
        GConfig->GetDouble(TEXT("B74.Steering"),TEXT("LeftEPA"),Setup.leftEPA,GGameUserSettingsIni);
        GConfig->GetDouble(TEXT("B74.Steering"),TEXT("RightEPA"),Setup.rightEPA,GGameUserSettingsIni);
        GConfig->GetBool(TEXT("B74.Steering"),TEXT("InnerHole"),Setup.innerHole,GGameUserSettingsIni);
    }
    return Setup;
}

FString B74SetupIdentity()
{
    FString Identity;
    auto Setup=LoadB74Setup(&Identity);
    // The local slot may be overwritten after End Run. Preserve enough
    // information to identify the actual hardware positions in that run.
    const TCHAR* Names[]={TEXT("FL"),TEXT("FR"),TEXT("RL"),TEXT("RR")};
    for (int I=0;I<4;++I)
    {
        const auto& A=Setup.suspension.corner[I];
        Identity+=FString::Printf(TEXT(" / %s collar %.6f mm link %.6f mm"),Names[I],A.collar,A.length);
        if (I<2)
        {
            const auto& M=Setup.suspension.front[I];
            Identity+=FString::Printf(TEXT(" H%d +%d mm"),M.hole+1,M.washers);
        }
    }
    return Identity;
}

bool SaveB74Setup(const B74::Setup& Setup)
{
    B74::Reading Reading;
    if (!UseSlot() || !B74::Settle(Setup,Reading)) return false;
    auto* Data=NewObject<UB74BoardSave>();
    Data->Version=2;
    Data->Revision=FGuid::NewGuid();
    Data->Left=Setup.leftEPA;
    Data->Right=Setup.rightEPA;
    Data->Inner=Setup.innerHole;
    for (const auto& M:Setup.suspension.front)
    {
        Data->Holes.Add(M.hole);
        Data->Spacers.Add(M.washers);
    }
    for (auto& A:Setup.suspension.corner)
    {
        Data->Collars.Add(A.collar);
        Data->Links.Add(A.length);
    }
    return UGameplayStatics::SaveGameToSlot(Data,Slot(),0);
}
