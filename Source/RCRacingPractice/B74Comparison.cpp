#include "B74Comparison.h"
#include "B74Board.h"
#include "BuggyDrive.h"
#include "CarpetEditor.h"
#include "DriverStand.h"
#include "Engine/LevelStreamingDynamic.h"
#include "Engine/World.h"
#include "Engine/Light.h"
#include "Kismet/GameplayStatics.h"

namespace
{
const TCHAR* TestNames[]={TEXT("Accel"),TEXT("Brake"),TEXT("Coast")};
FString PassName(const FB74Result& R)
{
    if (!R.Valid()) return TEXT("—");
    return TestNames[R.Mode];
}
FString ControllerName(B74::ControllerSource Source)
{
    switch (Source)
    {
    case B74::ControllerSource::Keyboard: return TEXT("Keyboard");
    case B74::ControllerSource::Xbox: return TEXT("Xbox");
    case B74::ControllerSource::Flysky: return TEXT("Flysky");
    default: return {};
    }
}

FString ControllerLabel(const FB74Result& R)
{
    if (!R.Valid()) return TEXT("—");
    return R.Controller.IsEmpty()?FString(TEXT("Unknown")):R.Controller;
}

// Old saves retain position and mount even for empty slots.
FString TileDescription(const FB74Result& R,const FString& Prefix)
{
    auto Grams=R.Settings.FindRef(Prefix+TEXT("g"));
    if (FCString::Atod(*Grams)==0) return TEXT("empty");
    const bool Chassis=R.Settings.FindRef(Prefix+TEXT("chassis"))==TEXT("1");
    return Grams+TEXT(" g ")+(Chassis?TEXT("chassis "):TEXT("pack "))+R.Settings.FindRef(Prefix+TEXT("mm"))+TEXT(" mm");
}

FString Outcome(const FB74Result& R)
{
    if (!R.Valid()) return TEXT("—");
    return R.State==B74::Complete?TEXT("Done"):R.State==B74::Interrupted?TEXT("Aborted"):TEXT("Partial");
}
}

FString UB74Comparison::Slot()
{
    return FParse::Param(FCommandLine::Get(),TEXT("CarpetTest"))?TEXT("PowerPassTest"):TEXT("PowerPass");
}

bool UB74Comparison::Store() { return UGameplayStatics::SaveGameToSlot(this,Slot(),0); }

bool UB74Comparison::Clear()
{
    if (UGameplayStatics::DoesSaveGameExist(Slot(),0) && !UGameplayStatics::DeleteGameInSlot(Slot(),0)) return false;
    LastCorner=Corner=FB74Result{};
    Previous=FB74Result{};
    Current=FB74Result{};
    return true;
}

TArray<TArray<FString>> UB74Comparison::Rows() const
{
    TArray<TArray<FString>> Table;
    Table.Add({TEXT("Nor-Cal"),TEXT("Previous"),TEXT("Current"),TEXT("Δ")});
    Table.Add({TEXT("Test"),PassName(Previous),PassName(Current),TEXT("")});
    Table.Add({TEXT("Result"),Outcome(Previous),Outcome(Current),TEXT("")});
    Table.Add({TEXT("Controller"),ControllerLabel(Previous),ControllerLabel(Current),TEXT("")});
    auto Winding=[](const FB74Result& Pass) {
        double Wind;
        return Pass.Valid() && B74Motor::ParseWinding(Pass.Settings.FindRef(B74Motor::WindKey),Wind)?
            B74Motor::Winding(Wind):FString(TEXT("—"));
    };
    Table.Add({TEXT("Winding"),Winding(Previous),Winding(Current),TEXT("")});
    auto Row=[&](FString Name,double A,double B,int Places) {
        auto Value=[&](double V) -> FString { return V<0?TEXT("—"):FString::Printf(TEXT("%.*f"),Places,V); };
        FString Delta=A<0 || B<0 || A==B?TEXT("—"):FString::Printf(TEXT("%+.*f"),Places,B-A);
        Table.Add({Name,Value(A),Value(B),Delta});
    };
    auto Setting=[&](const TCHAR* Name) {
        auto Read=[&](const FB74Result& R){return R.Valid()?FCString::Atod(*R.Settings.FindRef(Name)):-1.;};
        Row(Name,Read(Previous),Read(Current),0);
    };
    Setting(TEXT("Pinion T"));
    Setting(TEXT("Spur T"));
    Row(TEXT("FDR"),Previous.Valid()?Previous.Ratio:-1.,Current.Valid()?Current.Ratio:-1.,3);
    const FString Timing=TEXT("Mechanical °");
    const auto Before=Previous.Settings.FindRef(Timing),After=Current.Settings.FindRef(Timing);
    FString Delta=TEXT("—");
    if (Previous.Valid() && Current.Valid() && Before!=After)
    {
        const double Change=FCString::Atod(*After)-FCString::Atod(*Before);
        if (Change!=0) Delta=FString::Printf(TEXT("%+.10g"),Change);
    }
    Table.Add({Timing,Previous.Valid()?Before:FString(TEXT("—")),Current.Valid()?After:FString(TEXT("—")),Delta});
    const TCHAR* Labels[]={TEXT("5 m · s"),TEXT("7 m · s"),TEXT("7 m · m/s"),TEXT("Peak RPM"),
        TEXT("Brake · m"),TEXT("Stop · s"),TEXT("Coast · m"),TEXT("Grip μ")};
    for (int I=0;I<B74::MetricCount;++I)
        Row(Labels[I],Previous.Valid()?Previous.Metrics[I]:-1,Current.Valid()?Current.Metrics[I]:-1,I==B74::Peak?0:3);
    for (const TCHAR* Key:{TEXT("Front diff oil"),TEXT("Rear diff oil"),TEXT("Center drive")})
        Table.Add({Key,Previous.Settings.FindRef(Key),Current.Settings.FindRef(Key),TEXT("")});
    // Slate keeps the row bindings alive when the player clears a pass.
    {
        const TCHAR* Stats[]={TEXT("FL slip %"),TEXT("FR slip %"),TEXT("RL slip %"),TEXT("RR slip %"),
            TEXT("Front Δ rpm"),TEXT("Rear Δ rpm"),TEXT("Front N·m"),TEXT("Rear N·m"),TEXT("Slip ms")};
        static_assert(UE_ARRAY_COUNT(Stats)==B74::DriveStats::SlipMS+1);
        for (int I=0;I<UE_ARRAY_COUNT(Stats);++I)
            Row(Stats[I],Previous.Drive.Num()==B74::DriveStats::Count?Previous.Drive[I]:-1,
                Current.Drive.Num()==B74::DriveStats::Count?Current.Drive[I]:-1,
                (I==B74::DriveStats::FrontTorque || I==B74::DriveStats::RearTorque)?8:4);
    }
    return Table;
}

FString UB74Comparison::Notes() const
{
    if (!Current.Valid()) return TEXT("No recorded passes");
    FString Notes;
    if (Current.State!=B74::Complete || (Previous.Valid() && Previous.State!=B74::Complete))
        Notes+=TEXT("Interrupted or incomplete pass\n");
    if (Previous.ControllerChanged) Notes+=TEXT("Previous controller changed during pass\n");
    if (Current.ControllerChanged) Notes+=TEXT("Current controller changed during pass\n");
    if (!Previous.Valid()) return Notes+TEXT("Run again to compare.");
    if (!Previous.Controller.IsEmpty() && !Current.Controller.IsEmpty() && Previous.Controller!=Current.Controller)
        Notes+=TEXT("Different launch controllers\n");
    if (Current.Mode!=Previous.Mode) Notes+=TEXT("Different tests\n");
    auto Changed=[&](int Index,double Tolerance) {
        double A=Previous.Metrics[Index],B=Current.Metrics[Index];
        return A>=0 && B>=0 && FMath::Abs(B-A)>Tolerance;
    };
    if (Changed(B74::Entry,.05))
        Notes+=TEXT("Entry speed differs by more than 0.05 m/s\n");
    if (Changed(B74::Grip,.001))
        Notes+=TEXT("Grip changed\n");
    TArray<FString> Differences;
    // Pre-tire power passes always ran the factory carpet assemblies.
    auto PriorSettings=B74DisplayFields(B74ComparisonFields(Previous.Settings));
    RestoreFactoryTires(PriorSettings);
    RestoreStockPackages(PriorSettings);
    for (const auto& Pair:B74DisplayFields(B74ComparisonFields(Current.Settings)))
    {
        if (Pair.Key.StartsWith(TEXT("Tile "))) continue;
        auto Old=B74HardwareValue(Pair.Key,PriorSettings.FindRef(Pair.Key));
        auto Now=B74HardwareValue(Pair.Key,Pair.Value);
        if (Old!=Now) Differences.Add(Pair.Key+TEXT("  ")+Old+TEXT(" → ")+Now);
    }
    for (int I=1;I<=4;++I)
    {
        const auto Prefix=FString::Printf(TEXT("Tile %d "),I);
        auto Old=TileDescription(Previous,Prefix),Now=TileDescription(Current,Prefix);
        if (Old!=Now) Differences.Add(Prefix+Old+TEXT(" → ")+Now);
    }
    if (Differences.Num()>1) Notes+=TEXT("Multiple settings changed\n");
    return Notes+(Differences.IsEmpty()?FString(TEXT("Same setup")):FString::Join(Differences,TEXT("\n")));
}

FString UB74Comparison::Report() const
{
    FString Text;
    for (const auto& Row:Rows()) Text+=FString::Join(Row,TEXT(" | "))+TEXT("\n");
    return Text+Notes();
}

void ACarpetEditor::LoadComparison()
{
    if (Comparison) return;
    if (UGameplayStatics::DoesSaveGameExist(UB74Comparison::Slot(),0))
        Comparison=Cast<UB74Comparison>(UGameplayStatics::LoadGameFromSlot(UB74Comparison::Slot(),0));
    if (!Comparison) Comparison=NewObject<UB74Comparison>();
}

FString ACarpetEditor::PowerComparison() const
{
    return Comparison?Comparison->Report():FString();
}

void ACarpetEditor::RecordDrive()
{
    if (!IsValid(Buggy)) return;
    auto* Controls=Buggy->FindComponentByClass<UBuggyDrive>();
    if (!Controls) return;
    auto Data=Controls->DriveMetrics();
    if (Data[B74::DriveStats::EntryYaw]<0) return;
    LoadComparison();
    Comparison->LastCorner=MoveTemp(Comparison->Corner);
    auto& Run=Comparison->Corner;
    Run.Settings=B74Snapshot(Controls->AppliedSetup());
    Run.Settings.Add(TEXT("Layout"),Layout.Id.ToString());
    Run.Drive=MoveTemp(Data);
    if (!Comparison->Store()) Notice=TEXT("Drive comparison save failed");
}

FString UB74Comparison::DriveReport() const
{
    if (Corner.Drive.Num()!=B74::DriveStats::Count)
        return TEXT("Drive a marked turn, then E to compare. Use Test for straight passes.");
    const bool HasPrior=LastCorner.Drive.Num()==B74::DriveStats::Count;
    FString Result=TEXT("Run peaks and latest turn · prior / current");
    const TCHAR* Labels[]={TEXT("FL slip %"),TEXT("FR slip %"),TEXT("RL slip %"),TEXT("RR slip %"),
        TEXT("Front Δ rpm"),TEXT("Rear Δ rpm"),TEXT("Front N·m"),TEXT("Rear N·m"),TEXT("Slipper ms"),
        TEXT("Entry °/s"),TEXT("Exit km/h"),TEXT("Exit °/s")};
    static_assert(UE_ARRAY_COUNT(Labels)==B74::DriveStats::Count);
    auto Format=[](double X){return X<0?FString(TEXT("—")):FString::Printf(TEXT("%.5g"),X);};
    for (int I=0;I<B74::DriveStats::Count;++I)
        Result+=FString::Printf(TEXT("\n%s  %s / %s"),Labels[I],HasPrior?*Format(LastCorner.Drive[I]):TEXT("—"),*Format(Corner.Drive[I]));
    const auto Prior=B74DisplayFields(B74ComparisonFields(LastCorner.Settings));
    for (const auto& Pair:B74DisplayFields(B74ComparisonFields(Corner.Settings)))
        if (Pair.Key.Contains(TEXT("diff oil")) || Pair.Key==TEXT("Center drive") || Pair.Key==TEXT("Motor") ||
            (HasPrior && Pair.Value!=Prior.FindRef(Pair.Key)))
            Result+=TEXT("\n")+Pair.Key+TEXT("  ")+Prior.FindRef(Pair.Key)+TEXT(" / ")+Pair.Value;
    return Result;
}

void ACarpetEditor::RecordPass()
{
    if (!Straight || !IsValid(Buggy)) return;
    auto* Controls=Buggy->FindComponentByClass<UBuggyDrive>();
    if (!Controls) return;
    auto Pass=Controls->PassStatus();
    auto Setup=Controls->AppliedSetup();
    Comparison->Previous=MoveTemp(Comparison->Current);
    auto& R=Comparison->Current;
    R.Settings=B74Snapshot(Setup);
    R.Ratio=Setup.power.gear.Ratio();
    R.Controller=ControllerName(Pass.launch);
    R.ControllerChanged=Pass.sourceChanged;
    R.Mode=Pass.mode;
    R.State=Pass.state<B74::Complete?B74::Interrupted:Pass.state;
    R.Drive=Controls->DriveMetrics();
    R.Metrics.Reset();
    R.Metrics.Append(Pass.data.data(),B74::MetricCount);
    if (!Comparison->Store()) Notice=TEXT("Comparison save failed");
}

void ACarpetEditor::UpdatePass()
{
    auto* Controls=Buggy->FindComponentByClass<UBuggyDrive>();
    if (!Controls) return;
    auto Pass=Controls->PassStatus();
    if (Pass.state>=B74::Complete)
    {
        ReturnToEditor();
        ShowComparison();
    }
}

// Keep unsaved layout history alive while driving the original measured map.
bool ACarpetEditor::PowertrainTest(int32 Mode)
{
    if (Mode<0 || Mode>2 || !Board || !FinishBoard(EBoardExit::Test)) return false;
    ReturnToEditor();
    if (Stand) return false;
    bool Loaded=false;
    Straight=ULevelStreamingDynamic::LoadLevelInstance(this,TEXT("/Game/ClubCircuit/Lvl_B74_NorCal_Test"),
        FVector::ZeroVector,FRotator::ZeroRotator,Loaded);
    GetWorld()->FlushLevelStreaming();
    if (Loaded && Straight && Straight->GetLoadedLevel())
    {
        for (AActor* Actor:Straight->GetLoadedLevel()->Actors)
        {
            if (auto* Driver=Cast<ADriverStand>(Actor)) Stand=Driver;
            if (IsValid(Actor) && Actor->IsA<ALight>()) Actor->SetActorHiddenInGame(true);
        }
    }
    FCarpetSketch Start;
    Start.Start=FVector2D::ZeroVector;
    Start.Yaw=0;
    SetActorHiddenInGame(true);
    SetActorEnableCollision(false);
    if (!Stand || !SpawnBuggy(Start))
    {
        Stand=nullptr;
        UnloadStraight();
        Notice=TEXT("Unable to load the Nor-Cal test straight");
        return false;
    }
    auto* Controls=Buggy->FindComponentByClass<UBuggyDrive>();
    Controls->StartPass(B74::TestMode(Mode));
    PossessBuggy();
    return true;
}

void ACarpetEditor::UnloadStraight()
{
    SetActorHiddenInGame(false);
    SetActorEnableCollision(true);
    if (!Straight) return;
    Straight->SetShouldBeVisible(false);
    Straight->SetShouldBeLoaded(false);
    Straight->SetIsRequestingUnloadAndRemoval(true);
    GetWorld()->FlushLevelStreaming();
    Straight=nullptr;
}
