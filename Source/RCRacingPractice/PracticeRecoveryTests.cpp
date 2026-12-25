#include "PracticeRecovery.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "JumpGeometry.h"
#include "Components/SplineComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPracticeRecoveryTest, "ClubCircuit.Carpet.PracticeRecovery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPracticeRecoveryTest::RunTest(const FString& Parameters)
{
    auto Layout = FCarpetLayout::Demo();
    auto& S = Layout.Sketch;
    FCarpetGeometry Lane;
    Lane.Build(Layout, NewObject<USplineComponent>(), NewObject<USplineComponent>(), NewObject<USplineComponent>());
    const FPracticeCourse Course{Layout,Lane};
    const auto& Path = Lane.Paths[0];
    double Distance;
    S.LoopKey = Path.NearestKey({-350,450}, Distance);
    S.bTimingLoop = true;
    for (bool Reverse : {false,true})
    {
        S.bReverseLoop = Reverse;
        const auto Loop = FTimingLoop::Resolve(S,Lane);
        if (!TestTrue(TEXT("Closed lane"), Loop.IsSet())) return false;
        const auto Anchor = Loop->Center + Loop->Forward*70;
        auto Pose = PracticeRecovery::FindPose(Layout,Lane,*Loop,Anchor);
        TestTrue(TEXT("Return in race direction"), Pose && Pose->Start.Equals(Anchor,.1) &&
            (CarpetRail::Buggy(*Pose).Forward|Loop->Forward)>.999);
        auto& Dot = Layout.Barriers.AddDefaulted_GetRef();
        Dot.Configure(int32(EBarrierKind::Dot),Anchor,0,false);
        Pose = PracticeRecovery::FindPose(Layout,Lane,*Loop,Anchor);
        TestTrue(TEXT("Clear the obstacle without advancing or crossing the loop"), Pose &&
            FJumpValidation::PoseError(Layout,*Pose).IsEmpty() &&
            ((Pose->Start-Anchor)|Loop->Forward)<.1 && ((Pose->Start-Loop->Center)|Loop->Forward)>0);
        Layout.Barriers.Reset();
        FPracticeClock Clock;
        Clock.Start(*Loop,Lane);
        auto* Run = NewObject<UPracticeRun>();
        Run->Begin(Layout,TEXT("recovery test"));
        const auto Near = Loop->Center-Loop->Forward*2.;
        Clock.Step({.7,Near,0},Course,*Run);
        Clock.MarshalAt(Near,Course,Reverse);
        TestTrue(TEXT("Preserve position before first new physics tick"), Clock.LastOnCourse() && Clock.LastOnCourse()->Equals(Near,.001));
        Clock.Step({3.7,Near,0},Course,*Run);
        Clock.Step({3.72,Loop->Center+Loop->Forward*2.,200},Course,*Run);
        TestTrue(TEXT("Short post-marshal run-up counts"), FMath::IsNearlyEqual(Clock.LapStart,3.71,1.e-6));
        Clock.Start(*Loop,Lane);
        const int32 N = Path.Points.Num()-1;
        double Time = 0;
        for (int32 I=0; I<=N*2; ++I)
        {
            const auto Position = Path.Points[Reverse ? N-I%N : I%N];
            Clock.Step({Time,Position,1000},Course,*Run);
            if (I==N)
            {
                const double Started = Clock.LapStart;
                Clock.Step({Time+.01,FVector2D(2500,0),1000},Course,*Run);
                Clock.Step({Time+.02,Position+FVector2D(2,2),0},Course,*Run);
                TestTrue(TEXT("Remember the last on-course position"), Clock.LastOnCourse() &&
                    Clock.LastOnCourse()->Equals(Position,.1));
                Clock.MarshalAt(Position,Course,Reverse);
                Time += 3.;
                Clock.Step({Time,Position,0},Course,*Run);
                TestTrue(TEXT("Marshal retains live lap"), Started>=0 && Clock.LapStart==Started && Run->Laps.IsEmpty());
            }
            Time += .02;
        }
        TestTrue(TEXT("Lap includes the recovery delay"), Run->Laps.Num()==1 &&
            FMath::IsNearlyEqual(Run->Laps[0].Duration, N*.02+3., 1.e-6));
        Run->MarshalDelay = 3.;
        Run->Recoveries.Add({TEXT("Marshal"),N*.02,Run->MarshalDelay,FVector2D(2500,0),Path.Points[0]});
        TArray<uint8> Data;
        if (!TestTrue(TEXT("Save run with recovery history"), UGameplayStatics::SaveGameToMemory(Run,Data))) return false;
        const auto* Saved = Cast<UPracticeRun>(UGameplayStatics::LoadGameFromMemory(Data));
        TestTrue(TEXT("Restore recovery history with the timed laps"), Saved && Saved->MarshalDelay==3. &&
            Saved->Recoveries.Num()==1 && Saved->Recoveries[0].To.Equals(Path.Points[0],.01) &&
            Saved->Recoveries[0].At==N*.02 && Saved->Recoveries[0].Delay==3. && Saved->Laps.Num()==1);
    }
    // A car brushing the inside face can have its center inside the collision
    // box. The closest clear strip is across the guard, on the wrong side.
    S.bReverseLoop = false;
    const auto StraightLoop = FTimingLoop::Resolve(S,Lane);
    if (!TestTrue(TEXT("Demo straight has a timing loop"), StraightLoop.IsSet())) return false;
    auto& Table = Layout.Jumps.AddDefaulted_GetRef();
    Table.Type = ECarpetJumpType::CornerTabletop;
    Table.Position = {-150,450};
    Table.Yaw = 180;
    const auto Contact = Table.World({-60,Table.Corner.EntryWidth*.5 - Table.Corner.RailInset - 1.});
    const auto Recovered = PracticeRecovery::FindPose(Layout,Lane,*StraightLoop,Contact);
    TestTrue(TEXT("Marshal from inside the guard stays on the approach side"),
        Recovered && !Course.CrossesRail(Contact,Recovered->Start) &&
        FJumpValidation::PoseError(Layout,*Recovered).IsEmpty());

    auto NorCal = FCarpetLayout::NorCalCCW();
    Lane.Build(NorCal, NewObject<USplineComponent>(), NewObject<USplineComponent>(), NewObject<USplineComponent>());
    NorCal.Sketch.bTimingLoop = true;
    NorCal.Sketch.LoopKey = Lane.Paths[0].NearestKey(NorCal.Sketch.Start,Distance);
    const auto Gate = FTimingLoop::Resolve(NorCal.Sketch,Lane);
    if (!TestTrue(TEXT("Nor-Cal timing loop"),Gate.IsSet())) return false;
    const FVector2D High(-NorCal.Room.X*.5-4*CmPerFoot,0);
    const auto Flat = PracticeRecovery::FindPose(NorCal,Lane,*Gate,High);
    TestTrue(TEXT("Traverse the apron from bank to the adjacent flat"), Flat &&
        Flat->Start.X > -NorCal.Room.X*.5 && Flat->Start.X < -NorCal.Room.X*.5+NorCal.Lane &&
        FMath::Abs(Flat->Start.Y) < 10. && FJumpValidation::PoseError(NorCal,*Flat).IsEmpty());
    return true;
}
#endif
