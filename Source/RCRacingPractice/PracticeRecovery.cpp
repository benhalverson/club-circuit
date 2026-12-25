#include "PracticeRecovery.h"
#include "BuggyDrive.h"
#include "CarpetEditor.h"
#include "Algo/BinarySearch.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"

TOptional<FCarpetSketch> PracticeRecovery::FindPose(const FCarpetLayout& Layout,
    const FCarpetGeometry& Lane, const FTimingLoop& Gate, FVector2D Anchor)
{
    using namespace CarpetRail;
    const auto& Path = Lane.Paths[0];
    const FPracticeCourse Course{Layout,Lane};
    if (!Layout.Sketch.bClosed || Path.Keys.Num()<3 || !Course.OnCourse(Anchor)) return {};
    const double Key = Course.NearestKey(Anchor);
    const int32 N = Path.Keys.Num()-1;
    const bool Reverse = Layout.Sketch.bReverseLoop;
    int32 Index = Algo::UpperBound(Path.Keys, Key) - (Reverse ? 0 : 1);
    TArray<FShape> Obstacles;
    for (const auto& B : Layout.Barriers) Obstacles.Emplace(B);
    TArray<FJumpGeometry> Jumps;
    for (const auto& J : Layout.Jumps) Jumps.Emplace(J);
    double Best = MAX_dbl;
    TOptional<FCarpetSketch> Result;
    const auto Half = Layout.Room*.5;
    auto Legal = [&](const FCarpetSketch& Pose)
    {
        const FRectangle Body = Buggy(Pose);
        const auto Extent = Body.Center.GetAbs() + Body.Bounds().GetExtent();
        if (Extent.X>Half.X || Extent.Y>Half.Y) return false;
        const auto Delta = Pose.Start-Anchor;
        if (Gate.Crossing(Anchor, Pose.Start) || Gate.Crossing(Pose.Start, Anchor)) return false;
        // An upstream reset may revisit a recorded split. Never carry the
        // buggy forward across an unvisited one.
        for (const auto& Line : Gate.Sectors)
            if (Line.Crossing(Anchor, Pose.Start)) return false;
        for (const auto& J : Jumps) if (J.Hits(Body)) return false;
        auto AcrossRail = [&](const FRectangle& Box) {
            double Near, Far;
            if (!Box.Clip(Anchor, Delta, Near, Far) || Near >= 1 || Far <= 0) return false;
            // A brush can put the anchor just inside the rail face. Allow
            // retreating to that same side, never a reset across the divider.
            return Near > 0 || Course.CrossesRail(Anchor, Pose.Start);
        };
        if (Layout.AnyInsideRail([&](FVector2D A, FVector2D B) { return AcrossRail(Segment(A,B)); }))
            return false;
        for (const auto& Obstacle : Obstacles)
        {
            if (Obstacle.Hits(Body)) return false;
            if (Obstacle.Boxes.ContainsByPredicate(AcrossRail)) return false;
        }
        for (double D=3.; D<Delta.Size(); D+=3.)
            if (!Course.OnCourse(Anchor + Delta*(D/Delta.Size()))) return false;
        return FJumpValidation::InsideLane(Body, Lane, true);
    };
    // Try the actual crash station first, then only upstream cross sections.
    // Bound the search to the nearby lane and never jump a stripe or rail.
    FVector2D Last, Direction;
    double Back = 0;
    for (int32 I=0; I<N && Back<=350.; ++I)
    {
        const double Candidate = I ? Path.Keys[(Index+N)%N] : Key;
        if (I) Index += Reverse ? 1 : -1;
        const auto Center = Lane.Frame(Candidate, Direction);
        if (I) Back += FVector2D::Distance(Center,Last);
        Last = Center;
        if (Back>350. || Back>Best*3.+20.) break;
        const auto Section = Lane.Measure(Candidate);
        if (!Section) continue;
        const FVector2D Side(-Direction.Y,Direction.X);
        const double Left = (Section->Left-Center)|Side;
        const double Right = (Section->Right-Center)|Side;
        const double Offset = FMath::Clamp((Anchor-Center)|Side,Left,Right);
        FCarpetSketch Pose;
        Pose.bHasStart = true;
        Pose.Yaw = FVector(Reverse ? -Direction : Direction,0).Rotation().Yaw;
        for (int32 J=0; J<FMath::Min(176.,2+Section->Width()/2.); ++J)
        {
            const double Y = Offset + ((J+1)/2)*4.*(J%2 ? -1. : 1.);
            if (Y<Left || Y>Right) continue;
            Pose.Start = Center + Side*Y;
            const double D = FVector2D::Distance(Anchor,Pose.Start);
            if (D>=Best || !Legal(Pose)) continue;
            Best=D;
            Result=Pose;
            if (Best<.1) return Result;
        }
    }
    return Result;
}

bool ACarpetEditor::SetMarshalDelay(double Seconds)
{
    if (Stand || !FMath::IsFinite(Seconds)) return false;
    auto* Settings = NewObject<UPracticePreferences>();
    Settings->MarshalDelay = FMath::RoundToDouble(FMath::Clamp(Seconds,0.,30.)*2.)*.5;
    if (!UGameplayStatics::SaveGameToSlot(Settings,LibrarySlot()+TEXT("_Practice"),0))
    {
        Notice = TEXT("Could not save marshal delay");
        return false;
    }
    Delay = Settings->MarshalDelay;
    return true;
}

void ACarpetEditor::MarkSection(FVector2D Position, double Yaw)
{
    if (Stand || Preview || Position.ContainsNaN() || !FMath::IsFinite(Yaw)) return;
    BeginEdit();
    Layout.Sketch.bHasSection=true;
    Layout.Sketch.SectionStart=Position;
    Layout.Sketch.SectionYaw=Yaw;
}

FCarpetSketch ACarpetEditor::SectionPose() const
{
    FCarpetSketch Pose;
    Pose.bHasStart=Layout.Sketch.bHasSection;
    Pose.Start=Layout.Sketch.SectionStart;
    Pose.Yaw=Layout.Sketch.SectionYaw;
    return Pose;
}

bool ACarpetEditor::TestSection()
{
    if (Stand || Preview || !Player || !BuggyClass || !VehicleInput || !Layout.Sketch.bHasSection ||
        !JumpCheck.Problem.IsEmpty()) return false;
    const auto Pose = SectionPose();
    Notice = FJumpValidation::PoseError(Layout,Pose);
    if (!Notice.IsEmpty() || !BeginDrive(Pose)) return false;
    Practice=SectionPractice;
    Stand->bJumpPractice=true;
    return true;
}

bool ACarpetEditor::RestartAt(const FCarpetSketch& Pose)
{
    if (!Stand || !IsValid(Buggy)) return false;
    APawn* Old = Buggy;
    auto* Previous = Old->FindComponentByClass<UBuggyDrive>();
    if (!Previous) return false;
    if (!SpawnBuggy(Pose)) { Buggy=Old; return false; }
    auto* Current = Buggy->FindComponentByClass<UBuggyDrive>();
    if (!Current) { Buggy->Destroy(); Buggy=Old; return false; }
    // Fresh Chaos bodies reset wheel spin and suspension history. Keep the
    // same acquired device, held-button history, setup, surface and stand.
    Current->AdoptControls(*Previous);
    RemoveTickPrerequisiteComponent(Previous);
    AddTickPrerequisiteComponent(Current);
    if (ActiveRun) Current->StartTiming();
    Player->UnPossess();
    Old->Destroy();
    // Preserve button edges through possession. Flushing inputs here invents
    // a release while the driver is still holding the retry button.
    Player->Possess(Buggy);
    return true;
}

bool ACarpetEditor::Marshal()
{
    if (!Stand || !ActiveRun || ActiveRun->IsEnded() || RecoveryPose || !TimingLoop || !IsValid(Buggy)) return false;
    auto* Controls = Buggy->FindComponentByClass<UBuggyDrive>();
    auto* Mesh = Cast<UPrimitiveComponent>(Buggy->GetRootComponent());
    if (!Mesh || !Controls) return false;
    UpdateTiming();
    const auto From = FVector2D(Buggy->GetActorLocation());
    const auto Anchor = Clock.LastOnCourse();
    RecoveryPose=PracticeRecovery::FindPose(Layout,Geometry,*TimingLoop,Anchor ? Anchor.GetValue() : From);
    if (!RecoveryPose)
    {
        RecoveryNotice=TEXT("   No clear marshal position");
        return false;
    }
    RecoveryNotice.Reset();
    const double Now = GetWorld()->GetTimeSeconds();
    ReleaseTime=Now+ActiveRun->MarshalDelay;
    ActiveRun->RecordMarshal(Now-WorldStart,Clock.SessionStart,From,RecoveryPose->Start);
    Clock.MarshalAt(RecoveryPose->Start,{Layout,Geometry},ActiveRun->bReverse);
    Controls->HoldForMarshal();
    Mesh->SetSimulatePhysics(false);
    return true;
}

void ACarpetEditor::UpdateRecovery()
{
    auto* Controls=Buggy->FindComponentByClass<UBuggyDrive>();
    if (!Controls) return;
    const auto Action=Controls->TakeRecovery();
    if (RecoveryPose)
    {
        if (GetWorld()->GetTimeSeconds() >= ReleaseTime && Controls->ControlsReleased())
        {
            if (RestartAt(*RecoveryPose)) RecoveryPose.Reset();
            else ReturnToEditor();
        }
        return;
    }
    if (Action==Flysky::Recovery::Retry) RetryJump();
    else if (Action==Flysky::Recovery::Marshal) Marshal();
}
