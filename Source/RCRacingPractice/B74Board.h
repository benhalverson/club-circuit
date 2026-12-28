#pragma once
#include "GameFramework/SaveGame.h"
#include "B74Settlement.h"
#include "ChassisNotesSource.h"
#include "B74Board.generated.h"

UCLASS()
class UB74BoardSave : public USaveGame
{
    GENERATED_BODY()
public:
    // UE omits values equal to the class default. Original saves have
    // no version tag, so keep their read default stable across upgrades.
    UPROPERTY() int32 Version=1;
    static constexpr int32 CurrentVersion=9;
    UPROPERTY() FChassisNotesSource Source;
    UPROPERTY() TArray<int32> Holes;
    UPROPERTY() TArray<int32> Spacers;
    UPROPERTY() FGuid Revision;
    UPROPERTY() TArray<double> Collars;
    UPROPERTY() TArray<double> Links;
    UPROPERTY() double Left=100;
    UPROPERTY() double Right=100;
    UPROPERTY() bool Inner=false;
    UPROPERTY() TMap<FString,FString> Power;
    static UB74BoardSave* FromSetup(const B74::Setup& Setup,const FChassisNotesSource& Source);
    void CapturePower(const B74::Setup& Setup);
    bool Restore(B74::Setup& Setup) const;
};

UCLASS()
class UB74TireSet : public USaveGame
{
    GENERATED_BODY()
public:
    UPROPERTY() TMap<FString,FString> Assemblies;
    UPROPERTY() int32 GeometryVersion=7; // First A/B geometry slots had no tag.
    static bool Store(int Index, B74::Setup& Setup);
    static bool Recall(int Index, B74::Setup& Setup);
};

enum class EB74Group { Power=3, Tires=4, Shocks=5, Drive=6, Geometry=7 };
bool B74Package(EB74Group Group,int Index,bool Save,B74::Setup& Setup);

namespace B74Motor
{
    inline constexpr TCHAR WindKey[]=TEXT("Wind T"); // Stable key in board saves, run snapshots and optimizer data.
    bool ParseWinding(const FString& Text,double& Wind);
    void SplitProduct(FString& Product,const FString& Make,TArray<double>* Windings=nullptr);
    void CleanName(B74::Motor& Motor,TArray<double>* Windings=nullptr);
    FString Winding(double Wind);
    FString Label(const B74::Motor& Motor,int32 MaxName=MAX_int32);
}

enum class EB74Panel { Radio, Servo, ESC, Motor, Gearing, Battery, Ballast, FrontTires, RearTires, FrontShock, RearShock, FrontDiff, RearDiff, CenterDrive, CenterDiff, Slipper, Geometry, FrontGeometry, RearGeometry };
struct FB74Option
{
    FString Name;
    B74::Tread Pattern=B74::Tread::PinSwag;
    B74::TirePart Part=B74::TirePart::Supplied;
};
struct FB74Field
{
    EB74Panel Panel;
    FString Key; // Stable identifier, independent of UI copy.
    double* Number=nullptr;
    std::string* Label=nullptr;
    double Min=0, Max=0, Step=0, Fallback=-2;
    bool Integer=false;
    B74::Mount* Mount=nullptr;
    FString DisplayName;
    B74::Tread* Pattern=nullptr;
    B74::TirePart* Part=nullptr;
    bool* Flag=nullptr;
    TArray<FB74Option> Options;
    const FString& Caption() const { return DisplayName.IsEmpty()?Key:DisplayName; }
    bool OilK=false;
    int Corner=-1;
    int* Stud=nullptr; // Full board saves use the original Holes/Spacers arrays.
    int AddedIn=0;
    int Since() const { return AddedIn?AddedIn:int(Group()); }
    bool Available(const B74::Setup& S) const;
    EB74Group Group() const
    {
        if (Panel==EB74Panel::FrontShock || Panel==EB74Panel::RearShock) return EB74Group::Shocks;
        if (Panel==EB74Panel::FrontTires || Panel==EB74Panel::RearTires) return EB74Group::Tires;
        if (Panel>=EB74Panel::Geometry) return EB74Group::Geometry;
        if (Panel>=EB74Panel::FrontDiff) return EB74Group::Drive;
        return EB74Group::Power;
    }
    FString Value() const;
    FString SerializedValue() const;
    bool Assign(const FString& Text) const;
};
TArray<FB74Field> B74Fields(B74::Setup& Setup);
TMap<FString,FString> B74TireFields(B74::Setup& Setup);
FString B74HardwareValue(const FString& Key,const FString& Value);
void RestoreStockPackages(TMap<FString,FString>& Snapshot);
TMap<FString,FString> B74ComparisonFields(const TMap<FString,FString>& Recorded);
TMap<FString,FString> B74DisplayFields(TMap<FString,FString> Fields);
void RestoreFactoryTires(TMap<FString,FString>& Snapshot);
TMap<FString,FString> B74Snapshot(const B74::Setup& Setup);
FString DescribeB74Setup(const B74::Setup& Setup,const FString& Identity);

B74::Setup LoadB74Setup(FString* Identity=nullptr,FChassisNotesSource* Source=nullptr);
bool SaveB74Setup(const B74::Setup& Setup,const FChassisNotesSource& Source);
FString B74SetupIdentity();
