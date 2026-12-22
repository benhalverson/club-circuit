#include "PracticeTiming.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "PracticeStats.h"
#include "Components/SplineComponent.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPracticeSectorTest, "ClubCircuit.Carpet.PracticeSectors",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPracticeSectorTest::RunTest(const FString& Parameters)
{
    auto Layout = FCarpetLayout::Demo();
    auto& Sketch = Layout.Sketch;
    FCarpetGeometry Lane;
    Lane.Build(Layout, NewObject<USplineComponent>(), NewObject<USplineComponent>(), NewObject<USplineComponent>());
    const auto& Path = Lane.Paths[0];
    const FPracticeCourse Course{Layout,Lane};
    auto Key = [&](double X) { return Course.NearestKey({X,450}); };
    Sketch.bTimingLoop = true;
    Sketch.LoopKey = Key(-350);
    Sketch.SectorKeys = {Key(-150),Key(-560)};
    Sketch.LapRange = {1.,240.};
    for (bool Reverse : {false,true})
    {
        Sketch.bReverseLoop = Reverse;
        const auto Gate = FTimingLoop::Resolve(Sketch,Lane);
        if (!TestTrue(TEXT("Resolve two splits"),Gate && Gate->Sectors.Num() == 2)) return false;
        TestTrue(TEXT("Order wraps at the loop and follows race direction"),
            Gate->Sectors[0].EditorIndex == (Reverse ? 0 : 1) && Gate->Sectors[1].EditorIndex == (Reverse ? 1 : 0));
        const int32 N = Path.Points.Num()-1;
        FPracticeClock Clock;
        Clock.Start(*Gate,Lane);
        auto* Run = NewObject<UPracticeRun>();
        Run->Begin(Layout,TEXT("Replay"));
        double Time = 0.;
        for (int32 I=0; I<=3*N; ++I)
        {
            const auto Position = Path.Points[Reverse ? N-I%N : I%N];
            Clock.Step({Time,Position,1000.},Course,*Run);
            if (I == 2*N)
            {
                // Crash between splits, bounce back on course, then marshal.
                Clock.Step({Time+.01,{2500,0},1000.},Course,*Run);
                Clock.Step({Time+.02,Position,0.},Course,*Run);
                Clock.MarshalAt(Position,Course,Reverse);
                Time += 3.;
                Clock.Step({Time,Position,0.},Course,*Run);
            }
            Time += .02;
        }
        if (!TestTrue(TEXT("Two scored laps"),Run->Laps.Num() == 2 && Run->Laps[0].bValid && Run->Laps[1].bValid))
            return false;
        const auto& A = Run->Laps[0];
        const auto& B = Run->Laps[1];
        if (!TestTrue(TEXT("All three durations sum to each lap"),A.HasValidTimes(3) && B.HasValidTimes(3))) return false;
        for (int32 I=0; I<3; ++I)
            TestTrue(TEXT("Only the split with the crash includes the delay"),
                FMath::IsNearlyEqual(B.SectorTimes[I]-A.SectorTimes[I],I==1 ? 3. : 0.,1.e-6));
    }

    // One step spans the end of an out-lap and the beginning of lap one.
    // Backing over those lines and returning must not score the previous split.
    Sketch.bReverseLoop = false;
    Sketch.SectorKeys = {Key(-347),Key(-353)};
    const auto Close = FTimingLoop::Resolve(Sketch,Lane);
    if (!TestTrue(TEXT("Close splits resolve"),Close && Close->Sectors.Num()==2)) return false;
    FPracticeClock Clock;
    Clock.Start(*Close,Lane);
    auto* Run = NewObject<UPracticeRun>();
    Run->Begin(Layout,TEXT("Interpolation"));
    auto Along = [&](double T, double Offset) {
        Clock.Step({T,Close->Center+Close->Forward*Offset,1000.},Course,*Run);
    };
    Along(0.,-10.); Along(.02,10.);
    TestTrue(TEXT("First split interpolates after starting in the same step"),
        Clock.Status(.02,*Run).Contains(TEXT("S1 0.003 s")));
    Along(.04,-10.); Along(.06,10.);
    TestTrue(TEXT("No second credit on a recross"),Run->Laps.IsEmpty() &&
        Clock.Status(.06,*Run).Contains(TEXT("S1 0.003 s")));

    // The Nor-Cal apron reaches past the edge of the marked lane. A buggy
    // can legitimately stay on course while passing outside a finite stripe.
    auto NorCal = FCarpetLayout::NorCalCCW();
    Lane.Build(NorCal, NewObject<USplineComponent>(), NewObject<USplineComponent>(), NewObject<USplineComponent>());
    const FPracticeCourse Track{NorCal,Lane};
    auto Floor = [&](double X,double Y) { return FVector2D(X,Y)*CmPerFoot - NorCal.Room*.5; };
    auto& S = NorCal.Sketch;
    S.bTimingLoop = true;
    S.LoopKey = Track.NearestKey(Floor(61.7,4));
    for (bool LaterLine : {false,true})
    {
        S.SectorKeys = {Track.NearestKey(Floor(50,4)), Track.NearestKey(Floor(4.1,20))};
        if (LaterLine) S.SectorKeys.Add(Track.NearestKey(Floor(57,36)));
        const auto Gate = FTimingLoop::Resolve(S,Lane);
        if (!TestTrue(TEXT("Resolve Nor-Cal splits"),Gate.IsSet())) return false;
        Clock.Start(*Gate,Lane);
        Run = NewObject<UPracticeRun>();
        Run->Begin(NorCal,TEXT("Miss and recover"));
        const int32 Count = Path.Points.Num()-1;
        for (int32 I=0; I<=3*Count; ++I)
        {
            auto P = Path.Points[I%Count];
            if (I < Count && P.X < Floor(6,20).X)
                P.X -= FMath::Max(0., 6.*CmPerFoot-FMath::Abs(P.Y-Floor(4,20).Y));
            Clock.Step({I*.02,P,1000.},Track,*Run);
            if (I == Count)
            {
                auto* Stopped = DuplicateObject<UPracticeRun>(Run,GetTransientPackage());
                Clock.Finish(*Stopped,Clock.LastTime);
                TestTrue(TEXT("A missed split is retained even when no later line was crossed"),
                    Stopped->CompletedCount()==0 && Stopped->Laps.Num()==1 && !Stopped->Laps[0].bValid &&
                    Stopped->Laps[0].SectorTimes.Num()==1 &&
                    Stopped->Laps[0].Reason == TEXT("Missed sector 2 · unfinished"));
            }
        }
        if (!TestEqual(TEXT("Finish both attempts"),Run->Laps.Num(),2)) return false;
        TestTrue(TEXT("The cut keeps its reason and the first split only"),!Run->Laps[0].bValid &&
            Run->Laps[0].Reason == TEXT("Missed sector 2") && Run->Laps[0].SectorTimes.Num() == 1);
        TestTrue(TEXT("The next full lap scores"),Run->Laps[1].bValid && Run->Laps[1].HasValidTimes(Run->SectorCount));
    }
    // At the right-hand divider tip the nearest centerline point jumps
    // while a continuous drive physically crosses the infield stripe.
    S.LoopKey = 0.;
    S.SectorKeys = {66.5};
    const auto Hairpin = FTimingLoop::Resolve(S,Lane);
    if (!TestTrue(TEXT("Hairpin stripe resolves"),Hairpin && Hairpin->Sectors.Num()==1)) return false;
    const FVector2D A(821.788,146.5504), B(820.288,146.5504);
    TestTrue(TEXT("Cross the stripe without crossing the divider"),
        Hairpin->Sectors[0].Crossing(A,B).IsSet() && !Track.CrossesRail(A,B));
    Clock.Start(*Hairpin,Lane);
    Run = NewObject<UPracticeRun>();
    Run->Begin(NorCal,TEXT("Hairpin"));
    Clock.Step({0.,Path.Points.Last(1),1000.},Track,*Run);
    double Time = .02;
    for (int32 I=0; I<Path.Points.Num(); ++I)
    {
        if (Path.Keys[I]>66 && Path.Keys[I]<67) continue;
        Clock.Step({Time,Path.Points[I],1000.},Track,*Run);
        if (Path.Keys[I] == 66)
        {
            Time += .25;
            Clock.Step({Time,A,500.},Track,*Run);
            Time += .005;
            Clock.Step({Time,B,300.},Track,*Run);
            TestTrue(TEXT("Count a physical split during a projection jump"),Clock.Status(Time,*Run).Contains(TEXT("S1 ")));
            Time += .25;
        }
        else Time += .02;
    }
    TestTrue(TEXT("Score the lap with the divider-side split"),Run->Laps.Num()==1 &&
        Run->Laps[0].bValid && Run->Laps[0].HasValidTimes(2));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNorCalTimingReplay, "ClubCircuit.Carpet.NorCalTimingReplay",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNorCalTimingReplay::RunTest(const FString& Parameters)
{
    // Synthetic timestamps on the real preset test the clock at club pace.
    // These are not simulated or measured vehicle lap times.
    auto Layout = FCarpetLayout::NorCalCCW();
    FCarpetGeometry Lane;
    Lane.Build(Layout, NewObject<USplineComponent>(), NewObject<USplineComponent>(), NewObject<USplineComponent>());
    const FPracticeCourse Track{Layout,Lane};
    const auto& Path = Lane.Paths[0];
    const int32 Count = Path.Points.Num()-1;
    TArray<double> Arc{0.};
    for (int32 I=1; I<=Count; ++I)
        Arc.Add(Arc.Last() + FVector2D::Distance(Path.Points[I-1],Path.Points[I]));
    auto Marker = [&](double X,double Y) {
        const auto Point = FVector2D(X,Y)*CmPerFoot-Layout.Room*.5;
        return Path.Points.IndexOfByPredicate([&](FVector2D P) { return P.Equals(Point,.01); });
    };
    const int32 Left = Marker(4.1,18.45), Near = Marker(52,36);
    if (!TestTrue(TEXT("Ordered Nor-Cal landmarks"), Left>0 && Near>Left)) return false;
    auto& S = Layout.Sketch;
    S.bTimingLoop = true;
    S.LoopKey = 0.;
    for (bool Infield : {false,true})
    {
        // Halfway down the 50 ft back straight lies between physics samples.
        // Install the lines out of order, then check each expected duration.
        S.SectorKeys = {.5};
        TArray<double> Stations{0.,25.*CmPerFoot};
        if (Infield)
        {
            S.SectorKeys.Insert(Path.Keys[Near],0);
            S.SectorKeys.Add(Path.Keys[Left]);
            Stations.Add(Arc[Left]);
            Stations.Add(Arc[Near]);
        }
        Stations.Add(Arc.Last());
        const auto Gate = FTimingLoop::Resolve(S,Lane);
        if (!TestTrue(TEXT("Resolve Nor-Cal race order"), Gate.IsSet())) return false;
        auto* Run = NewObject<UPracticeRun>();
        Run->Begin(Layout,TEXT("Synthetic Nor-Cal timing replay"));
        FPracticeClock Clock;
        Clock.Start(*Gate,Lane);
        Clock.Step({0.,Path.Points[Count-1],1000.},Track,*Run);
        double Start = .02;
        Clock.Step({Start,Path.Points[0],1000.},Track,*Run);
        for (double Period : {13.400,14.100})
        {
            const double Speed = Arc.Last()/Period;
            const int32 Before = Run->Laps.Num();
            for (int32 I=1; I<=Count; ++I)
                Clock.Step({Start+Arc[I]/Speed,Path.Points[I],Speed},Track,*Run);
            Start += Period;
            if (!TestEqual(TEXT("One complete timed circuit"), Run->Laps.Num(),Before+1)) return false;
            const auto& Lap = Run->Laps.Last();
            if (!TestTrue(FString::Printf(TEXT("%.3f s scores at the default limits"),Period),
                Lap.bValid && FMath::IsNearlyEqual(Lap.Duration,Period,1.e-6) &&
                Lap.HasValidTimes(Stations.Num()-1))) return false;
            for (int32 I=0; I<Lap.SectorTimes.Num(); ++I)
                TestTrue(TEXT("Ordered interpolated sector duration"),FMath::IsNearlyEqual(
                    Lap.SectorTimes[I],(Stations[I+1]-Stations[I])/Speed,1.e-5));
        }
        const auto Stats = Practice::Calculate(Run->Laps);
        TestTrue(TEXT("Both replay laps count toward fastest and average"),Stats.valid==2 &&
            FMath::IsNearlyEqual(Stats.fastest,13.400,1.e-6) && FMath::IsNearlyEqual(Stats.mean,13.750,1.e-6));
    }
    return true;
}
#endif
