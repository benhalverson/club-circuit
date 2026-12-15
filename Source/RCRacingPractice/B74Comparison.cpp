#include "B74Comparison.h"
#include "B74Board.h"
#include "BuggyDrive.h"
#include "CarpetEditor.h"
#include "CarpetOverlay.h"
#include "DriverStand.h"
#include "Engine/LevelStreamingDynamic.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Engine/Light.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"

namespace
{
const TCHAR* TestNames[]={TEXT("Accel"),TEXT("Brake"),TEXT("Coast")};
FString PassName(const FB74Result& R)
{
    if (!R.Valid()) return TEXT("—");
    return TestNames[R.Mode];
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
    Setting(TEXT("Mechanical °"));
    const TCHAR* Labels[]={TEXT("5 m · s"),TEXT("7 m · s"),TEXT("7 m · m/s"),TEXT("Peak RPM"),
        TEXT("Brake · m"),TEXT("Stop · s"),TEXT("Coast · m"),TEXT("Grip μ")};
    for (int I=0;I<B74::MetricCount;++I)
        Row(Labels[I],Previous.Valid()?Previous.Metrics[I]:-1,Current.Valid()?Current.Metrics[I]:-1,I==B74::Peak?0:3);
    return Table;
}

FString UB74Comparison::Notes() const
{
    if (!Current.Valid()) return TEXT("No recorded passes");
    FString Notes;
    if (Current.State!=B74::Complete || (Previous.Valid() && Previous.State!=B74::Complete))
        Notes+=TEXT("Interrupted or incomplete pass\n");
    if (!Previous.Valid()) return Notes+TEXT("Run again to compare.");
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
    for (const auto& Pair:Current.Settings)
    {
        auto Old=Previous.Settings.FindRef(Pair.Key);
        if (Old!=Pair.Value) Differences.Add(Pair.Key+TEXT("  ")+Old+TEXT(" → ")+Pair.Value);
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
    R.Mode=Pass.mode;
    R.State=Pass.state<B74::Complete?B74::Interrupted:Pass.state;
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
    auto* System=ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Player->GetLocalPlayer());
    System->AddMappingContext(VehicleInput,0);
    System->AddMappingContext(Shortcuts,110);
    Player->Possess(Buggy);
    AddTickPrerequisiteComponent(Controls);
    Player->SetViewTarget(Stand);
    Player->SetInputMode(FInputModeGameAndUI().SetHideCursorDuringCapture(false));
    Player->bShowMouseCursor=true;
    Overlay->SetDriving(true);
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
