#include "PracticeTiming.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "B74Board.h"
#include "CarpetEditor.h"
#include "CarpetOverlay.h"
#include "Components/SplineComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPracticeReportTest, "ClubCircuit.Carpet.PracticeReport",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPracticeReportTest::RunTest(const FString& Parameters)
{
    auto Layout = FCarpetLayout::Demo();
    auto* A = NewObject<UPracticeRun>();
    A->Begin(Layout, TEXT("A"));
    B74::Setup Setup;
    A->SetupFields = B74Snapshot(Setup);
    A->RecordMarshal(2.,-1.,{}, {});
    A->RecordMarshal(12.,10.,{}, {});
    for (double Seconds : {16.016-5.016, 256.004-16.004, 10.999, 240.001, 16.016-5.016})
    {
        A->CompleteLap(A->Duration, Seconds);
        A->Duration += Seconds;
    }
    A->EndedUtc = FDateTime::UtcNow();
    TestTrue(TEXT("Inclusive range"), A->Laps[0].bValid && A->Laps[1].bValid &&
        !A->Laps[2].bValid && !A->Laps[3].bValid && A->Laps[4].bValid);
    TestTrue(TEXT("Save first"), UGameplayStatics::SaveGameToSlot(A, A->Slot(), 0));
    Setup.suspension.IslandGeometry();
    Setup.power.motor.wind = 13.5;
    Setup.leftEPA = 70;
    Setup.tires[0].glued = true;
    Setup.tires[1].tread = B74::Tread::FuzzRear;
    Layout.Sketch.LapRange = {5., 60.};
    auto* B = NewObject<UPracticeRun>();
    B->Begin(Layout, TEXT("B"));
    B->SetupFields = B74Snapshot(Setup);
    B->CompleteLap(0, 8.);
    B->Duration = 8.;
    B->EndedUtc = FDateTime::UtcNow();
    TestTrue(TEXT("Save second"), UGameplayStatics::SaveGameToSlot(B, B->Slot(), 0));
    const auto* First = UPracticeRun::Read(A->Slot());
    const auto* Second = UPracticeRun::Read(B->Slot());
    TestTrue(TEXT("Reopened reports preserve both tire pairs across garage edits"),
        First && Second &&
        First->SetupFields.FindRef(TEXT("Rear tread"))==TEXT("Mezzo yellow U6891") &&
        Second->SetupFields.FindRef(TEXT("Rear tread"))==TEXT("Fuzz Bite LP pink 3152-101021") &&
        First->SetupFields.FindRef(TEXT("Front sidewall glue"))==TEXT("Off") &&
        Second->SetupFields.FindRef(TEXT("Front sidewall glue"))==TEXT("On"));
    TestTrue(TEXT("Run snapshots preserve geometry and distinguish an unset bar from removal"),
        First && Second && First->SetupFields.FindRef(TEXT("Front bar mm"))==TEXT("?") &&
        Second->SetupFields.FindRef(TEXT("Front bar mm"))==TEXT("1.7") &&
        Second->SetupFields.FindRef(TEXT("RL C up"))==TEXT("2") &&
        Second->SetupFields.FindRef(TEXT("RR D out"))==TEXT("-2"));
    TestTrue(TEXT("Only post-stripe marshals count toward the session"), First &&
        First->Recoveries.Num()==1 && First->Recoveries[0].At==2. &&
        First->OutLapRecoveries.Num()==1 && First->OutLapRecoveries[0].At==2.);
    TestTrue(TEXT("Actual setup, range, invalidation and original course survive"), First &&
        First->SetupFields.OrderIndependentCompareEqual(A->SetupFields) &&
        First->SetupFields.FindRef(TEXT("Left EPA %")) != B->SetupFields.FindRef(TEXT("Left EPA %")) &&
        First->LapRange.Minimum == 11. && First->LayoutRevision == B->LayoutRevision &&
        First->Laps.Num() == 5 && !First->Laps[2].bValid && !First->Laps[2].Reason.IsEmpty());
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    B74::Setup Factory;
    A->Version = 3;
    for (const auto& Pair:B74TireFields(Factory)) A->SetupFields.Remove(Pair.Key);
    TestTrue(TEXT("Save pre-tire practice report"), UGameplayStatics::SaveGameToSlot(A,A->Slot(),0));
    const auto* Prior = UPracticeRun::Read(A->Slot());
    TestTrue(TEXT("Fixed-tire v3 runs match the current stock setup"),
        First && Prior && Prior->Version == 3 && Prior->SectorCount == 0 &&
        Prior->SetupFields.OrderIndependentCompareEqual(First->SetupFields));
    auto* Split = NewObject<UPracticeRun>();
    Layout.Sketch.bTimingLoop = true;
    Layout.Sketch.SectorKeys = {3.,7.};
    Split->Begin(Layout,TEXT("With splits"));
    Split->CompleteLap(0.,10.,{},{2.,3.,5.});
    Split->CompleteLap(10.,6.,TEXT("Missed sector 2"),{1.});
    Split->CompleteLap(16.,12.,{},{3.,2.,7.});
    Split->Duration = 28.;
    Split->EndedUtc = FDateTime::UtcNow();
    TestTrue(TEXT("Save report with splits"), UGameplayStatics::SaveGameToSlot(Split,Split->Slot(),0));
    const auto* Saved = UPracticeRun::Read(Split->Slot());
    TestTrue(TEXT("Saved sector durations and cut reason survive"), Saved && Saved->SectorCount == 3 &&
        Saved->Laps.Num() == 3 && Saved->Laps[0].SectorTimes == Split->Laps[0].SectorTimes &&
        Saved->Laps[1].Reason == TEXT("Missed sector 2") && Saved->Laps[1].SectorTimes.Num() == 1 &&
        Saved->Summary().Contains(TEXT("Best sectors   S1 2.000 s     S2 2.000 s     S3 5.000 s")));
    auto Malformed = Split->Laps[0];
    Malformed.SectorTimes.Pop();
    TestFalse(TEXT("A valid lap must have every split"), Malformed.HasValidTimes(3));
    Malformed.SectorTimes.Add(6.);
    TestFalse(TEXT("Sector times must add up to the lap"), Malformed.HasValidTimes(3));
    auto* Tool = World->SpawnActor<ACarpetEditor>();
    {
        auto UI = SNew(SCarpetOverlay).Editor(Tool);
        auto Captions = [&]() {
            FString Result;
            TFunction<void(SWidget&)> Collect = [&](SWidget& Widget) {
                if (Widget.GetType() == TEXT("STextBlock"))
                    Result += static_cast<STextBlock&>(Widget).GetText().ToString();
                auto* Children = Widget.GetChildren();
                for (int32 I = 0; I < Children->Num(); ++I) Collect(*Children->GetChildAt(I));
            };
            Collect(*UI->Form);
            return Result;
        };
        UI->RunHistory(A->Slot());
        TestTrue(TEXT("Can select second report"), Captions().Contains(TEXT("1 lap")));
        UI->ShowReports(A->Slot(), B->Slot());
        const auto Text = Captions();
        TestTrue(TEXT("Report labels come from the recorded motor, with no extra winding row"),
            Text.Contains(TEXT("Motor    Team Powers 17.5T")) && Text.Contains(TEXT("Motor    Team Powers 13.5T")) &&
            !Text.Contains(TEXT("Wind T    ")));
        TestTrue(TEXT("Both reports rendered"), Text.Contains(TEXT("11–240 s")) && Text.Contains(TEXT("5–60 s")) &&
            Text.Contains(TEXT("Invalid · Below minimum")) && Text.Contains(TEXT("Lap 5     11.000 s     Fastest")) &&
            Text.Contains(TEXT("Rear tread    Mezzo yellow U6891")) &&
            Text.Contains(TEXT("Rear tread    Fuzz Bite LP pink 3152-101021")) &&
            Text.Contains(TEXT("Left EPA %    70")));
        UI->ShowReports(A->Slot(), Split->Slot());
        const auto Comparison = Captions();
        TestTrue(TEXT("Sector comparison renders the cut prefix and excludes it from bests"),
            Comparison.Contains(TEXT("Invalid · Missed sector 2\nS1 1.000 s")) &&
            Comparison.Contains(TEXT("Best sectors   S1 2.000 s     S2 2.000 s     S3 5.000 s")) &&
            Comparison.Contains(TEXT("Lap 1     10.000 s     Fastest\nS1 2.000 s     S2 3.000 s     S3 5.000 s")));
    }
    World->DestroyWorld(false);
    // An earlier run had no scoring limits. Its valid sub-11-second lap must stay visible.
    B->Version = 2;
    B->SetupFields.Reset();
    B->LapRange = {};
    TestTrue(TEXT("Save legacy slot"), UGameplayStatics::SaveGameToSlot(B, B->Slot(), 0));
    const auto* Legacy = UPracticeRun::Read(B->Slot());
    TestTrue(TEXT("Read description and preserve validity"), Legacy && Legacy->Version == 2 &&
        Legacy->Setup == TEXT("B") && Legacy->SetupFields.IsEmpty() && Legacy->Laps.Num() == 1 &&
        Legacy->Laps[0].bValid && Legacy->Summary().Contains(TEXT("Unrecorded")));
    UGameplayStatics::DeleteGameInSlot(A->Slot(), 0);
    UGameplayStatics::DeleteGameInSlot(B->Slot(), 0);
    UGameplayStatics::DeleteGameInSlot(Split->Slot(), 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPracticeTimingTest, "ClubCircuit.Carpet.PracticeTiming",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPracticeTimingTest::RunTest(const FString& Parameters)
{
    auto Layout = FCarpetLayout::Demo();
    auto& S = Layout.Sketch;
    FCarpetGeometry Lane;
    Lane.Build(Layout, NewObject<USplineComponent>(), NewObject<USplineComponent>(), NewObject<USplineComponent>());
    const FPracticeCourse Course{Layout,Lane};
    const auto& Path = Lane.Paths[0];
    TestFalse(TEXT("Existing layouts stay untimed"), FTimingLoop::Resolve(S, Lane).IsSet());
    double Distance;
    S.LoopKey = Path.NearestKey({-350, 450}, Distance);
    S.bTimingLoop = true;
    for (bool Reverse : {false,true})
    {
        S.bReverseLoop = Reverse;
        const auto Loop = FTimingLoop::Resolve(S, Lane);
        if (!TestTrue(TEXT("Span the lane"), Loop && Loop->Line.Width() > 200.)) return false;
        FPracticeClock Clock;
        Clock.Start(*Loop, Lane);
        auto* Run = NewObject<UPracticeRun>();
        Run->Begin(Layout, TEXT("B74 test"));
        auto At = [&](double T, double Along) {
            Clock.Step({T, Loop->Center + Loop->Forward*Along, 1000.}, Course, *Run);
        };
        At(0, -2); At(.01, 2);
        TestTrue(TEXT("Short run-up counts"), FMath::IsNearlyEqual(Clock.LapStart, .005, 1.e-6));
        Clock.Start(*Loop, Lane);
        At(0, 10); At(.02, -5);
        TestTrue(TEXT("Reverse never starts"), Clock.LapStart < 0);
        TestEqual(TEXT("Out-lap remains untimed"), Clock.TimedDuration(.02), 0.);
        At(.04, 15);
        TestTrue(TEXT("Interpolate first crossing"), FMath::IsNearlyEqual(Clock.LapStart, .025, 1.e-6));
        At(.06, -5); At(.08, 15);
        TestTrue(TEXT("Recross neither records nor restarts"), Run->Laps.IsEmpty() && FMath::IsNearlyEqual(Clock.LapStart, .025, 1.e-6));
        TestTrue(TEXT("Report duration starts at first crossing"), FMath::IsNearlyEqual(Clock.TimedDuration(17.025), 17., 1.e-6));
        At(.10, -15);
        At(.101, 15);
        TestTrue(TEXT("Teleport across stripe invalidates"), Clock.LapStart < 0 && Run->Laps.IsEmpty());
        At(.12, -1); At(.14, 1);
        TestTrue(TEXT("Jitter does not arm"), Clock.LapStart < 0);
        Clock.Start(*Loop, Lane);
        const int32 N = Path.Points.Num()-1;
        const double Interval = .02;
        for (int32 I = 0; I <= N*3; ++I)
        {
            const int32 Index = Reverse ? N-I%N : I%N;
            Clock.Step({I*Interval, Path.Points[Index], 1000.}, Course, *Run);
        }
        if (!TestEqual(TEXT("Out-lap then two laps"), Run->Laps.Num(), 2)) return false;
        TestEqual(TEXT("Lap two"), Run->Laps.Last().Number, 2);
        TestTrue(TEXT("Interpolated period"), FMath::IsNearlyEqual(Run->Laps.Last().Duration, N*Interval, 1.e-6));
        Clock.Step({N*3*Interval+.02, FVector2D(2000,2000), 1000.}, Course, *Run);
        TestTrue(TEXT("A shortcut cannot complete the next lap"), Clock.LapStart < 0 && Run->Laps.Num() == 2);
        auto* Interrupted = DuplicateObject<UPracticeRun>(Run, GetTransientPackage());
        Clock.Finish(*Interrupted, Clock.LastTime);
        const double FrozenDuration = Interrupted->Duration;
        Clock.Finish(*Interrupted, Clock.LastTime+5.);
        TestTrue(TEXT("End before stripe keeps the cut once across save retries"),
            Interrupted->CompletedCount()==2 && Interrupted->Laps.Num()==3 &&
            Interrupted->Duration==FrozenDuration && !Interrupted->Laps.Last().bValid &&
            Interrupted->Laps.Last().Reason.Contains(TEXT("unfinished")));
        Run->EndedUtc = FDateTime::UtcNow();
        Run->Duration = Clock.LastTime;
        const FString Slot = TEXT("CarpetAutomation_") + Run->Id.ToString();
        TestTrue(TEXT("Run saved"), UGameplayStatics::SaveGameToSlot(Run, Slot, 0));
        auto* Saved = Cast<UPracticeRun>(UGameplayStatics::LoadGameFromSlot(Slot, 0));
        TestTrue(TEXT("Timing and identity survive reopening"), Saved && Saved->Id == Run->Id &&
            Saved->Setup == Run->Setup && Saved->LayoutId == Layout.Id && Saved->bReverse == Reverse &&
            !Saved->LayoutRevision.IsEmpty() && Saved->LayoutRevision == Run->LayoutRevision &&
            Saved->Laps.Num() == 2 && Saved->Laps[1].Duration == Run->Laps[1].Duration &&
            Saved->Duration == Run->Duration && Saved->EndedUtc == Run->EndedUtc);
        UGameplayStatics::DeleteGameInSlot(Slot, 0);
        // A discarded segment cannot silently join two streaks. Wait for a
        // proper crossing and retain the original start even after more exits.
        const double Resume = Clock.LastTime + 12.;
        At(Resume, -10.);
        At(Resume+.02, 10.);
        TestTrue(TEXT("First crossing after a shortcut retains an invalid lap"),
            Run->Laps.Num()==3 && !Run->Laps.Last().bValid &&
            Run->Laps.Last().Reason == TEXT("Course interrupted") && Clock.LapStart>Resume);
    }
    auto NorCal = FCarpetLayout::NorCalCCW();
    Lane.Build(NorCal, NewObject<USplineComponent>(), NewObject<USplineComponent>(), NewObject<USplineComponent>());
    const FPracticeCourse Track{NorCal,Lane};
    for (int I=-120; I<=125; ++I)
        TestTrue(TEXT("No gap between bank and flat straight"), Track.OnCourse({-NorCal.Room.X*.5+I,0}));
    TestTrue(TEXT("Bank counts"), Track.OnCourse({-NorCal.Room.X*.5-4*CmPerFoot,0}));
    TestFalse(TEXT("Beyond bank invalidates"), Track.OnCourse({-NorCal.Room.X*.5-NorCal.Lane-1,0}));
    auto Floor = [&](double X, double Y) { return FVector2D(X,Y)*CmPerFoot - NorCal.Room*.5; };
    NorCal.Sketch.bTimingLoop = true;
    NorCal.Sketch.LoopKey = Lane.Paths[0].NearestKey(Floor(4.1,12.5),Distance);
    const auto Gate = FTimingLoop::Resolve(NorCal.Sketch,Lane);
    if (!TestTrue(TEXT("Wall ride timing loop"), Gate.IsSet())) return false;
    FPracticeClock Clock;
    Clock.Start(*Gate,Lane);
    auto* Run = NewObject<UPracticeRun>();
    Clock.Step({0.,Floor(7.5,12.3),460.},Track,*Run);
    Clock.Step({.04,Floor(7.5,12.8),460.},Track,*Run);
    const double Started = Clock.LapStart;
    if (!TestTrue(TEXT("Cross the loop before contact"), Started >= 0.)) return false;
    // Recorded approach and contact on the wall side of the first divider.
    Clock.Step({.10,Floor(7.6109,13.5151),458.},Track,*Run);
    Clock.Step({.117,Floor(7.7264,13.2913),446.},Track,*Run);
    Clock.Step({.13,Floor(7.7872,13.1243),357.},Track,*Run);
    Clock.Step({.17,Floor(7.55,13.15),250.},Track,*Run);
    TestTrue(TEXT("Brushing the divider preserves the lap"), Clock.LapStart == Started && Run->Laps.IsEmpty());
    TestTrue(TEXT("A divider crossing is a cut"), Track.CrossesRail(Floor(8.13,20),Floor(8.17,20)));
    TestTrue(TEXT("The raised tabletop guard continues the divider for timing"),
        Track.CrossesRail(Floor(16.19,17),Floor(16.21,17)) && Track.NearBoundary(Floor(16.19,17),0.));
    TestTrue(TEXT("The sealed joint at the ramp toe is part of the cut line"),
        Track.CrossesRail(Floor(16.19,18.3984),Floor(16.21,18.3984)));
    TestFalse(TEXT("Brushing the tabletop guard stays on the same side"),
        Track.CrossesRail(Floor(16.1,17),Floor(16.19,17)));
    NorCal.Jumps[0].Corner.bInsideRail = false;
    TestFalse(TEXT("Removing the guard also removes its cut line"),
        Track.CrossesRail(Floor(16.19,17),Floor(16.21,17)));
    NorCal.Jumps[0].Corner.bInsideRail = true;
    TestTrue(TEXT("Wide exit around the green tip counts"), Track.OnCourse(Floor(13.10,38.53)));
    const FVector2D RoomFeet = NorCal.Room / CmPerFoot;
    TestTrue(TEXT("Touching the stand end wall counts"), Track.OnCourse(Floor(8.88,RoomFeet.Y-.22)));
    TestFalse(TEXT("Beyond the stand end wall invalidates"), Track.OnCourse(Floor(8.88,RoomFeet.Y+.01)));
    // Drive from the centerline to the white barrier and back. A contact
    // must neither discard a lap nor leave a stale Marshal anchor.
    auto Brush = [&](FVector2D Contact)
    {
        const double Key = Path.NearestKey(Contact,Distance);
        FVector2D Forward;
        const FVector2D Center = Lane.Frame(Key,Forward);
        NorCal.Sketch.LoopKey = Key;
        const auto Stripe = FTimingLoop::Resolve(NorCal.Sketch,Lane);
        if (!TestTrue(TEXT("Loop for contact test"),Stripe.IsSet())) return;
        Clock.Start(*Stripe,Lane);
        Clock.Step({0.,Center-Forward*5.,500.},Track,*Run);
        Clock.Step({.02,Center+Forward*2.,500.},Track,*Run);
        const double Start = Clock.LapStart;
        const int32 Steps = FMath::CeilToInt(Distance/2.);
        for (int32 I=1; I<=2*Steps; ++I)
        {
            const double T = 1.-FMath::Abs(I-Steps)/double(Steps);
            Clock.Step({.02+.005*I,FMath::Lerp(Center+Forward*2.,Contact,T),500.},Track,*Run);
        }
        TestTrue(FString::Printf(TEXT("Keep lap and current anchor at %s"), *Contact.ToString()),
            Start>=0 && Clock.LapStart==Start && Run->Laps.IsEmpty() && Clock.LastOnCourse() &&
            Clock.LastOnCourse()->Equals(Center+Forward*2.,.01));
    };
    Brush(Floor(29.135,8.61));  // back straight divider, jump side
    Brush(Floor(45.41,11.5));   // central divider, left
    Brush(Floor(46.59,11.5));   // central divider, right
    Brush(Floor(62.16,28.48));  // freestanding chicane rail
    Brush(Floor(72.65,24.75));  // rounded island nose
    Brush(Floor(RoomFeet.X-.43,28.45)); // outside the hairpin

    // On the jump side of the back divider, the back straight briefly
    // becomes closer than the lane the car is actually driving.
    const auto Slide = Floor(11.8,8.61);
    FVector2D Direction;
    const auto Projected = Lane.Frame(Track.NearestKey(Slide),Direction);
    TestFalse(TEXT("Projection stays on this side of the divider"),Track.CrossesRail(Slide,Projected));
    NorCal.Sketch.LoopKey = Track.NearestKey(Slide);
    const auto SlideGate = FTimingLoop::Resolve(NorCal.Sketch,Lane);
    if (!TestTrue(TEXT("Loop before rail slide"),SlideGate.IsSet())) return false;
    Clock.Start(*SlideGate,Lane);
    Clock.Step({0.,Projected-Direction*5.,500.},Track,*Run);
    Clock.Step({.02,Projected+Direction*2.,500.},Track,*Run);
    const double BeforeSlide = Clock.LapStart;
    for (int32 I=1; I<=100; ++I)
        Clock.Step({.02+I*.005,FMath::Lerp(Projected+Direction*2.,Slide,I/100.),500.},Track,*Run);
    for (int32 I=1; I<=20; ++I)
        Clock.Step({.52+I*.005,Floor(11.8+.05*I,8.61),500.},Track,*Run);
    TestTrue(TEXT("Sliding along a shared rail keeps lap"),BeforeSlide>=0 && Clock.LapStart==BeforeSlide);
    for (int32 I=1; I<=14; ++I)
        Clock.Step({.62+I*.005,Floor(12.8,8.61-.05*I),500.},Track,*Run);
    TestTrue(TEXT("Actually crossing that rail loses lap"),Clock.LapStart<0 && Run->Laps.IsEmpty());

    // Complete a timed lap with a detour to the central divider. The
    // elapsed time must include the entire approach and rebound.
    NorCal.Sketch.LoopKey = Path.NearestKey(Floor(61.7,4),Distance);
    const auto Finish = FTimingLoop::Resolve(NorCal.Sketch,Lane);
    if (!TestTrue(TEXT("Back straight finish"),Finish.IsSet())) return false;
    Clock.Start(*Finish,Lane);
    const auto Contact = Floor(45.41,11.5);
    const double Key = Track.NearestKey(Contact);
    const int32 Count = Path.Points.Num()-1;
    double Time = 0.;
    bool Touched = false;
    for (int32 I=0; I<=2*Count; ++I)
    {
        const int32 Index = I%Count;
        const auto Point = Path.Points[Index];
        Clock.Step({Time,Point,1000.},Track,*Run);
        if (!Touched && Path.Keys[Index]>=Key)
        {
            Touched = true;
            for (int32 J=1; J<=200; ++J)
            {
                Time += .005;
                const double Alpha = 1.-FMath::Abs(J-100)/100.;
                Clock.Step({Time,FMath::Lerp(Point,Contact,Alpha),500.},Track,*Run);
            }
        }
        Time += .02;
    }
    TestTrue(TEXT("Lap time includes the second spent at the divider"),Touched && Run->Laps.Num()==1 &&
        FMath::IsNearlyEqual(Run->Laps[0].Duration,Count*.02+1.,1.e-6));
    return true;
}
#endif
