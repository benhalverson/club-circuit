#include "PracticeTiming.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Components/SplineComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPracticeTimingTest, "ClubCircuit.Carpet.PracticeTiming",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPracticeTimingTest::RunTest(const FString& Parameters)
{
    auto Layout = FCarpetLayout::Demo();
    auto& S = Layout.Sketch;
    FCarpetGeometry Lane;
    Lane.Build(Layout, NewObject<USplineComponent>(), NewObject<USplineComponent>(), NewObject<USplineComponent>());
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
            Clock.Step({T, Loop->Center + Loop->Forward*Along, 1000.}, Lane, *Run);
        };
        At(0, -2); At(.01, 2);
        TestTrue(TEXT("Short run-up counts"), FMath::IsNearlyEqual(Clock.LapStart, .005, 1.e-6));
        Clock.Start(*Loop, Lane);
        At(0, 10); At(.02, -5);
        TestTrue(TEXT("Reverse never starts"), Clock.LapStart < 0);
        At(.04, 15);
        TestTrue(TEXT("Interpolate first crossing"), FMath::IsNearlyEqual(Clock.LapStart, .025, 1.e-6));
        At(.06, -5); At(.08, 15);
        TestTrue(TEXT("Recross neither records nor restarts"), Run->Laps.IsEmpty() && FMath::IsNearlyEqual(Clock.LapStart, .025, 1.e-6));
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
            Clock.Step({I*Interval, Path.Points[Index], 1000.}, Lane, *Run);
        }
        if (!TestEqual(TEXT("Out-lap then two laps"), Run->Laps.Num(), 2)) return false;
        TestEqual(TEXT("Lap two"), Run->Laps.Last().Number, 2);
        TestTrue(TEXT("Interpolated period"), FMath::IsNearlyEqual(Run->Laps.Last().Duration, N*Interval, 1.e-6));
        Clock.Step({N*3*Interval+.02, FVector2D(2000,2000), 1000.}, Lane, *Run);
        TestTrue(TEXT("A shortcut cannot complete the next lap"), Clock.LapStart < 0 && Run->Laps.Num() == 2);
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
    }
    auto NorCal = FCarpetLayout::NorCalCCW();
    Lane.Build(NorCal, NewObject<USplineComponent>(), NewObject<USplineComponent>(), NewObject<USplineComponent>());
    for (int I=-120; I<=125; ++I)
        TestTrue(TEXT("No gap between bank and flat straight"), Lane.OnCourse({-NorCal.Room.X*.5+I,0}));
    TestTrue(TEXT("Bank counts"), Lane.OnCourse({-NorCal.Room.X*.5-4*CmPerFoot,0}));
    TestFalse(TEXT("Beyond bank invalidates"), Lane.OnCourse({-NorCal.Room.X*.5-NorCal.Lane-1,0}));
    return true;
}
#endif
