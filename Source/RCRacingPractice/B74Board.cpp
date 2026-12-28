#include "B74Board.h"
#include "Kismet/GameplayStatics.h"

namespace
{
bool TestSession() { return FParse::Param(FCommandLine::Get(),TEXT("CarpetTest")); }
FString Slot() { return TestSession()?TEXT("B74BoardTest"):TEXT("B74Board"); }
bool UseSlot() { return !TestSession() || FParse::Param(FCommandLine::Get(),TEXT("BoardFixture")); }
FString TireSlot(int Index) { return Slot()+(Index==0?TEXT("_TiresA"):TEXT("_TiresB")); }

// A v7 zero left the factory spacers in the unsplit CAD assembly. Keep
// explicitly entered stack sizes. From v8 onward zero means a bare mount.
FString StackValue(int Version,const FString& Key,const FString& Value)
{
    if (Version==7 && Value==TEXT("0"))
    {
        if (Key.EndsWith(TEXT(" Outer stack mm"))) return FString::FromInt(B74::Alignment::OuterStack);
        if (Key.EndsWith(TEXT(" Rack stack mm"))) return FString::FromInt(B74::Alignment::RackStack);
    }
    return Value;
}
}

TMap<FString,FString> B74TireFields(B74::Setup& Setup)
{
    TMap<FString,FString> Result;
    for (const auto& Field:B74Fields(Setup))
        if (Field.Group()==EB74Group::Tires) Result.Add(Field.Key,Field.SerializedValue());
    return Result;
}

bool UB74TireSet::Store(int Index, B74::Setup& Setup)
{
    if (!UseSlot() || Index<0 || Index>1) return false;
    auto* Set=NewObject<UB74TireSet>();
    Set->Assemblies=B74TireFields(Setup);
    return UGameplayStatics::SaveGameToSlot(Set,TireSlot(Index),0);
}

bool UB74TireSet::Recall(int Index, B74::Setup& Setup)
{
    if (!UseSlot() || Index<0 || Index>1) return false;
    const auto* Set=Cast<UB74TireSet>(UGameplayStatics::LoadGameFromSlot(TireSlot(Index),0));
    if (!Set) return false;
    auto Candidate=Setup;
    for (const auto& Field:B74Fields(Candidate))
        if (Field.Group()==EB74Group::Tires && !Field.Assign(Set->Assemblies.FindRef(Field.Key))) return false;
    Setup=Candidate;
    return true;
}

// Reuse the string map save container, but isolate each subsystem's slots.
bool B74Package(EB74Group Group,int Index,bool Save,B74::Setup& Setup)
{
    if (!UseSlot() || Index<0 || Index>1) return false;
    FString Key=Slot();
    switch (Group)
    {
    case EB74Group::Geometry: Key+=TEXT("_Geometry"); break;
    case EB74Group::Drive: Key+=TEXT("_Drive"); break;
    case EB74Group::Shocks: Key+=TEXT("_Shocks"); break;
    default: return false;
    }
    Key+=Index?TEXT("B"):TEXT("A");
    auto* Set=Save?NewObject<UB74TireSet>():Cast<UB74TireSet>(UGameplayStatics::LoadGameFromSlot(Key,0));
    if (!Set) return false;
    auto Candidate=Setup;
    if (Group==EB74Group::Geometry)
    {
        if (Save) Set->GeometryVersion=UB74BoardSave::CurrentVersion;
        else
        {
            if (Set->GeometryVersion<7 || Set->GeometryVersion>UB74BoardSave::CurrentVersion) return false;
            Candidate.suspension.ResetGeometry();
        }
    }
    for (const auto& Field:B74Fields(Candidate))
    {
        if (Field.Group()!=Group) continue;
        if (Group==EB74Group::Geometry && Field.Since()>Set->GeometryVersion) continue;
        if (Save) Set->Assemblies.Add(Field.Key,Field.SerializedValue());
        else
        {
            auto* Stored=Set->Assemblies.Find(Field.Key);
            if (!Stored || !Field.Assign(StackValue(Set->GeometryVersion,Field.Key,*Stored))) return false;
        }
    }
    if (Save) return UGameplayStatics::SaveGameToSlot(Set,Key,0);
    Setup=Candidate;
    return true;
}

void RestoreStockPackages(TMap<FString,FString>& Snapshot)
{
    if (!Snapshot.Contains(TEXT("Front tread"))) return;
    B74::Setup Stock;
    const auto Fields=B74Fields(Stock);
    for (auto Group:{EB74Group::Shocks,EB74Group::Drive})
    {
        if (Fields.ContainsByPredicate([&](const auto& F){return F.Group()==Group && Snapshot.Contains(F.Key);}))
            continue;
        for (const auto& Field:Fields)
            if (Field.Group()==Group) Snapshot.Add(Field.Key,Field.Available(Stock)?Field.SerializedValue():FString(TEXT("N/A")));
    }
}

// Pre-geometry builds ran fixed hardware. Compare against those defaults
// without adding inferred settings to a frozen report. Keep the original
// front stud keys and never fill gaps in a partially recorded package.
TMap<FString,FString> B74ComparisonFields(const TMap<FString,FString>& Recorded)
{
    auto Values=Recorded;
    if (Recorded.IsEmpty()) return Values;
    B74::Setup Stock;
    const auto Fields=B74Fields(Stock);
    // A complete v7 snapshot lacks only the subsequently added dimensions.
    // Don't synthesize them for a partial or damaged geometry record.
    bool HasGeometry=false,CompleteV7=true;
    for (const auto& Field:Fields)
        if (Field.Group()==EB74Group::Geometry && !Field.Stud)
        {
            if (Recorded.Contains(Field.Key))
            {
                if (Field.Since()>7) return Values;
                HasGeometry=true;
            }
            else if (Field.Since()==7) CompleteV7=false;
        }
    if (HasGeometry && !CompleteV7) return Values;
    for (const auto& Field:Fields)
    {
        if (Field.Group()!=EB74Group::Geometry || Field.Stud) continue;
        if (auto* Stored=Values.Find(Field.Key)) *Stored=StackValue(7,Field.Key,*Stored);
        else Values.Add(Field.Key,Field.SerializedValue());
    }
    return Values;
}

void RestoreFactoryTires(TMap<FString,FString>& Snapshot)
{
    // Before selectable tires, every run used the same carpet assemblies.
    // Leave description-only history and partially populated tire data alone.
    if (Snapshot.IsEmpty() || Snapshot.Contains(TEXT("Front tread")) ||
        Snapshot.Contains(TEXT("Rear tread"))) return;
    B74::Setup Stock;
    for (const auto& Pair:B74TireFields(Stock))
        if (!Snapshot.Contains(Pair.Key)) Snapshot.Add(Pair.Key,Pair.Value);
}

FString B74HardwareValue(const FString& Key,const FString& Value)
{
    // Early v4 builds named the default hardware after one tread.
    if ((Key==TEXT("Front wheel") && Value==TEXT("Mono 3353W")) ||
        (Key==TEXT("Rear wheel") && Value==TEXT("Mono 3348W")) ||
        ((Key==TEXT("Front insert") || Key==TEXT("Rear insert")) && Value==TEXT("Open cell")))
        return TEXT("As supplied");
    return Value;
}

bool UB74BoardSave::Restore(B74::Setup& Setup) const
{
    const bool HasMounts=Holes.Num()==2 && Spacers.Num()==2;
    const bool Legacy=Version==1 && Holes.IsEmpty() && Spacers.IsEmpty();
    if ((Legacy || (HasMounts && Version>=1 && Version<=CurrentVersion)) && Revision.IsValid() &&
        Links.Num()==4 && Collars.Num()==4 &&
        Left>=0 && Left<=108 && Right>=0 && Right<=107)
    {
        B74::Setup Candidate{Left,Right,Inner};
        for (int I=0;I<4;++I) Candidate.suspension.corner[I]={Collars[I],Links[I]};
        if (HasMounts)
            for (int I=0;I<2;++I) Candidate.suspension.front[I]={Holes[I],Spacers[I]};
        B74::Reading Reading;
        bool Valid=true;
        if (Version>=3)
            for (auto& Field:B74Fields(Candidate))
            {
                const auto* Value=Power.Find(Field.Key);
                if (Field.Stud || Version<Field.Since()) continue;
                if (!Value && Field.Group()!=EB74Group::Power) return false;
                if (!Value) continue;
                Valid &= Field.Assign(Field.Group()==EB74Group::Geometry ?
                    StackValue(Version,Field.Key,*Value) : B74HardwareValue(Field.Key,*Value));
            }
        B74Motor::CleanName(Candidate.power.motor);
        if (Valid && B74::Settle(Candidate,Reading))
        {
            Setup=Candidate;
            return true;
        }
    }
    return false;
}

B74::Setup LoadB74Setup(FString* Identity,FChassisNotesSource* Source)
{
    B74::Setup Setup;
    if (Source) *Source={};
    if (Identity) *Identity=TEXT("B74.2 / Fusion");
    if (UseSlot() && UGameplayStatics::DoesSaveGameExist(Slot(),0))
    {
        auto* Data=Cast<UB74BoardSave>(UGameplayStatics::LoadGameFromSlot(Slot(),0));
        if (Data && Data->Restore(Setup))
        {
            if (Identity) *Identity=TEXT("B74.2 / ")+Data->Revision.ToString();
            if (Data->Version>=9 && Data->Source.IsSet())
            {
                if (Source) *Source=Data->Source;
                if (Identity) *Identity+=TEXT(" / ChassisNotes ")+Data->Source.Label()+TEXT(" / ")+Data->Source.SetupId;
            }
            return Setup;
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
    return DescribeB74Setup(Setup,Identity);
}

FString DescribeB74Setup(const B74::Setup& Setup,const FString& Revision)
{
    FString Identity=Revision;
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
    auto Copy=Setup;
    for (const auto& Field:B74Fields(Copy))
    {
        if (Field.Stud || (Field.Panel==EB74Panel::Motor && Field.Label)) continue;
        if (Field.Key==B74Motor::WindKey) Identity+=TEXT(" / Motor ")+B74Motor::Label(Setup.power.motor);
        else Identity+=TEXT(" / ")+Field.Key+TEXT(" ")+(Field.Available(Setup)?Field.Value():FString(TEXT("N/A")));
    }
    return Identity;
}

void UB74BoardSave::CapturePower(const B74::Setup& Setup)
{
    Power.Reset();
    auto Copy=Setup;
    for (const auto& Field:B74Fields(Copy))
        if (!Field.Stud && Field.Number!=&Copy.leftEPA && Field.Number!=&Copy.rightEPA)
            Power.Add(Field.Key,Field.SerializedValue());
}

UB74BoardSave* UB74BoardSave::FromSetup(const B74::Setup& Setup,const FChassisNotesSource& Source)
{
    B74::Reading Reading;
    if (!B74::Settle(Setup,Reading)) return nullptr;
    auto* Data=NewObject<UB74BoardSave>();
    Data->Version=UB74BoardSave::CurrentVersion;
    Data->Source=Source;
    Data->CapturePower(Setup);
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
    return Data;
}

bool SaveB74Setup(const B74::Setup& Setup,const FChassisNotesSource& Source)
{
    if (!UseSlot()) return false;
    auto* Data=UB74BoardSave::FromSetup(Setup,Source);
    return Data && UGameplayStatics::SaveGameToSlot(Data,Slot(),0);
}
