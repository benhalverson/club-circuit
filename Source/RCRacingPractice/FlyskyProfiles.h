#pragma once

#include "CoreMinimal.h"
#include "FlyskyInput.h"

namespace Flysky
{
enum class Model { Unknown, NB4, ProPlus };

struct DeviceInfo
{
    FString Id, Name;
    uint32 Product=0;
    Model Known=Model::Unknown;
    FString Key() const { return FString::Printf(TEXT("%08X.%s"),Product,*Id); }
};

class Profiles
{
    FConfigFile File;
    FString Path;
    static constexpr const TCHAR* Root=TEXT("B74.Flysky");
    static FString Section(const FString& Key) { return FString(Root)+TEXT(".")+Key; }
    static FString Ranges(const FString& Key, Model Type)
    {
        return Section(Key)+(Type==Model::ProPlus?TEXT(".ProPlus"):TEXT(".NB4"));
    }

    bool ReadModel(const FString& Key,Model& Type) const
    {
        bool Pro=false;
        if (!File.GetBool(*Section(Key),TEXT("ProPlus"),Pro)) return false;
        Type=Pro?Model::ProPlus:Model::NB4;
        return true;
    }
public:
    FString Preferred;
    void Open(bool Fixture)
    {
        Path=FPaths::ProjectSavedDir()/(Fixture?TEXT("FlyskyTest.ini"):TEXT("Flysky.ini"));
        if (FPaths::FileExists(Path))
        {
            File.Read(Path);
            if (!File.GetString(Root,TEXT("Preferred"),Preferred))
                File.GetString(Root,TEXT("Active"),Preferred); // Legacy hint, never permission to drive.
        }
    }

    Profile Load(const DeviceInfo& D, Model& Type) const
    {
        FString Key=D.Key();
        Model Stored=Model::Unknown;
        if (!ReadModel(Key,Stored))
        {
            // The original build stored GUID-only profiles. Import the matching
            // model only after hardware recognition or explicit selection.
            Key=D.Id;
            ReadModel(Key,Stored);
        }
        if (D.Known!=Model::Unknown) Type=D.Known;
        else if (Type==Model::Unknown && Key!=D.Id) Type=Stored;
        if (Type==Model::Unknown) return {};
        Profile Result;
        TArray<FString> Values;
        File.GetArray(*Ranges(Key,Type),TEXT("Range"),Values);
        if (Values.Num()!=int32(Result.Ordered().size())) return {};
        int I=0;
        for (Range* R : Result.Ordered())
        {
            TArray<FString> Parts;
            if (Values[I++].ParseIntoArray(Parts,TEXT(","),false)!=3 ||
                !LexTryParseString(R->Axis,*Parts[0]) || !LexTryParseString(R->Center,*Parts[1]) ||
                !LexTryParseString(R->End,*Parts[2])) return {};
        }
        return Result.Valid()?Result:Profile{};
    }

    bool PreferredModel(const DeviceInfo& D,Model Type) const
    {
        Model Stored=Model::Unknown;
        return D.Key()==Preferred && ReadModel(Preferred,Stored) && Stored==Type;
    }

    Bindings LoadButtons(const DeviceInfo& D,Model Type) const
    {
        if (Type==Model::Unknown) return {};
        Bindings Result;
        const FString Key=Ranges(D.Key(),Type);
        File.GetInt(*Key,TEXT("Marshal"),Result.Marshal);
        File.GetInt(*Key,TEXT("Retry"),Result.Retry);
        return Result.Valid()?Result:Bindings{};
    }

    bool SaveButtons(const DeviceInfo& D,Model Type,Bindings Map)
    {
        if (Path.IsEmpty() || Type==Model::Unknown || !Map.Valid() ||
            (D.Known!=Model::Unknown && Type!=D.Known)) return false;
        FConfigFile Pending(File);
        const FString Key=Ranges(D.Key(),Type);
        Pending.SetString(*Key,TEXT("Marshal"),*FString::FromInt(Map.Marshal));
        Pending.SetString(*Key,TEXT("Retry"),*FString::FromInt(Map.Retry));
        if (!Pending.Write(Path,false)) return false;
        File=MoveTemp(Pending);
        return true;
    }

    bool Save(const DeviceInfo& D,Model Type,Profile Value)
    {
        if (Path.IsEmpty() || Type==Model::Unknown || !Value.Valid() ||
            (D.Known!=Model::Unknown && Type!=D.Known)) return false;
        TArray<FString> Values;
        for (const Range* R : Value.Ordered())
            Values.Add(FString::Printf(TEXT("%d,%d,%d"),R->Axis,R->Center,R->End));
        FConfigFile Pending(File);
        Pending.SetArray(*Ranges(D.Key(),Type),TEXT("Range"),Values);
        Pending.SetBool(*Section(D.Key()),TEXT("ProPlus"),Type==Model::ProPlus);
        Pending.SetString(Root,TEXT("Preferred"),*D.Key());
        Pending.SetString(Root,TEXT("Active"),TEXT(""));
        if (!Pending.Write(Path,false)) return false;
        File=MoveTemp(Pending);
        Preferred=D.Key();
        return true;
    }
};
}
