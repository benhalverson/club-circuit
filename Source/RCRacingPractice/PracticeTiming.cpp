#include "PracticeTiming.h"
#include "B74Board.h"
#include "PracticeStats.h"
#include "Kismet/GameplayStatics.h"
#include "CarpetRailGeometry.h"
#include "Algo/BinarySearch.h"
#include "Misc/SecureHash.h"
#include "Serialization/MemoryWriter.h"

void UPracticeRun::Begin(const FCarpetLayout& Layout, FString Identity)
{
    Id = FGuid::NewGuid();
    Version = 3;
    LapRange = Layout.Sketch.LapRange;
    LayoutId = Layout.Id;
    LayoutName = Layout.Name;
    bReverse = Layout.Sketch.bReverseLoop;
    Setup = MoveTemp(Identity);
    // Include unsaved course edits. Camera changes do not change the circuit.
    auto Copy = Layout;
    Copy.Stand = {};
    Copy.Sketch.LapRange = {};
    TArray<uint8> Data;
    FMemoryWriter Archive(Data);
    Archive.SetWantBinaryPropertySerialization(true);
    FCarpetLayout::StaticStruct()->SerializeItem(Archive, &Copy, nullptr);
    LayoutRevision = FMD5::HashBytes(Data.GetData(), Data.Num());
    StartedUtc = FDateTime::UtcNow();
}

FString UPracticeRun::SlotPrefix()
{
    return FParse::Param(FCommandLine::Get(), TEXT("CarpetTest")) ? TEXT("CarpetTest_Run_") : TEXT("PracticeRun_");
}

FString UPracticeRun::Slot() const
{
    return SlotPrefix() + Id.ToString();
}

UPracticeRun* UPracticeRun::Read(const FString& RunSlot)
{
    FGuid Expected;
    if (!RunSlot.StartsWith(SlotPrefix()) || !FGuid::ParseExact(RunSlot.RightChop(SlotPrefix().Len()),
        EGuidFormats::Digits, Expected)) return nullptr;
    auto* Run = Cast<UPracticeRun>(UGameplayStatics::LoadGameFromSlot(RunSlot, 0));
    if (!Run || Run->Id != Expected || !Run->IsEnded() || Run->Version < 1 || Run->Version > 3 ||
        !Run->LapRange.IsValid()) return nullptr;
    for (const auto& Lap : Run->Laps)
        if (!FMath::IsFinite(Lap.Duration) || Lap.Duration <= 0) return nullptr;
    if (Run->Version == 3) RestoreFactoryTires(Run->SetupFields);
    RestoreStockPackages(Run->SetupFields);
    return Run;
}

void UPracticeRun::CompleteLap(double Start, double Seconds, FString Reason)
{
    FPracticeLap Lap;
    Lap.Number = Laps.Num()+1;
    Lap.Start = Start;
    Lap.Duration = Seconds;
    // Subtracting two interpolated crossing times can move an exact
    // boundary by a few floating-point units.
    constexpr double TimeTolerance = 1.e-9;
    if (!Reason.IsEmpty()) Lap.Reason = MoveTemp(Reason);
    else if (Seconds < LapRange.Minimum-TimeTolerance) Lap.Reason = TEXT("Below minimum");
    else if (Seconds > LapRange.Maximum+TimeTolerance) Lap.Reason = TEXT("Above maximum");
    Lap.bValid = Lap.Reason.IsEmpty();
    Laps.Add(MoveTemp(Lap));
}

void UPracticeRun::RecordMarshal(double Elapsed, double SessionStart, FVector2D From, FVector2D To)
{
    if (SessionStart < 0)
        OutLapRecoveries.Add({TEXT("Marshal"),Elapsed,MarshalDelay,From,To});
    else
        Recoveries.Add({TEXT("Marshal"),FMath::Max(0.,Elapsed-SessionStart),MarshalDelay,From,To});
}

FString UPracticeRun::Statistics() const
{
    const auto Stats = Practice::Calculate(Laps);
    auto Seconds = [](double Value) -> FString {
        if (Value <= 0.) return TEXT("—");
        return FString::Printf(TEXT("%.3f s"), FMath::RoundToDouble(Value*1000.+1.e-9)/1000.);
    };
    FString Result = FString::Printf(TEXT("%s   ·   %s   ·   %s\nStart  %s UTC\nEnd    %s UTC\n")
        TEXT("%.3f s   ·   %d completed laps   ·   %d valid\nMarshal delay %.1f s   ·   %d recoveries\n"),
        *LayoutName, bReverse ? TEXT("Reverse") : TEXT("Forward"), *LayoutRevision.Left(8),
        *StartedUtc.ToString(TEXT("%Y-%m-%d %H:%M:%S")), *EndedUtc.ToString(TEXT("%Y-%m-%d %H:%M:%S")),
        Duration, CompletedCount(), Stats.valid, MarshalDelay, Recoveries.Num());
    if (!OutLapRecoveries.IsEmpty())
        Result += FString::Printf(TEXT("Out-lap recoveries   %d\n"),OutLapRecoveries.Num());
    Result += Version < 3 ? FString(TEXT("Valid range   Unrecorded (legacy run)")) :
        FString::Printf(TEXT("Valid range   %g–%g s"), LapRange.Minimum, LapRange.Maximum);
    Result += FString::Printf(TEXT("\n\nFastest   %s\nBest 3 consecutive   %s\nMean   %s\n")
        TEXT("Top 5   %s     Top 10   %s     Top 15   %s\n"), *Seconds(Stats.fastest),
        *Seconds(Stats.consecutive), *Seconds(Stats.mean), *Seconds(Stats.top5), *Seconds(Stats.top10), *Seconds(Stats.top15));
    Result += Stats.valid ? FString::Printf(TEXT("Std deviation   %.3f s     Consistency   %.3f%%"),
        Stats.deviation, Stats.consistency) : FString(TEXT("Std deviation   —     Consistency   —"));
    return Result;
}

FString UPracticeRun::Summary() const
{
    FString Text = Statistics();
    for (const auto& Lap : Laps)
        Text += FString::Printf(TEXT("\nLap %d     %.3f s   %s"), Lap.Number, Lap.Duration, *Lap.Reason);
    return Text;
}

TOptional<FTimingLoop> FTimingLoop::Resolve(const FCarpetSketch& S, const FCarpetGeometry& G)
{
    if (!S.bTimingLoop || !S.bClosed || S.LoopKey < 0 || S.LoopKey > S.Center.Num()) return {};
    const auto Section = G.Measure(S.LoopKey);
    if (!Section || Section->Width() < 1.) return {};
    FTimingLoop Result;
    Result.Line = *Section;
    Result.Center = G.Frame(S.LoopKey, Result.Forward);
    if (S.bReverseLoop) Result.Forward *= -1.;
    return Result;
}

namespace
{
    // Ignore the low green dots. Use the same chords as the collision mesh
    // for bends, and reject distant pieces before doing any tessellation.
    template<typename Predicate>
    bool AnyRail(const FCarpetLayout& Layout, FVector2D P, double Range, Predicate Matches)
    {
        for (const auto& Piece : Layout.Barriers)
        {
            if (Piece.IsDot()) continue;
            const double PieceRadius = Piece.IsBend() ? 2.*CarpetRail::Radius : Piece.Length()*.5;
            if ((P-Piece.Position).SizeSquared() > FMath::Square(Range+PieceRadius)) continue;
            if (!Piece.IsBend())
            {
                if (Matches(Piece.Point(0),Piece.Point(1))) return true;
                continue;
            }
            const auto Points = Piece.Points();
            for (int32 I=1; I<Points.Num(); ++I)
                if (Matches(Points[I-1],Points[I])) return true;
        }
        return false;
    }
}

bool FPracticeCourse::NearBoundary(FVector2D P, double Margin) const
{
    const FVector2D Clearance = Layout.Room*.5-P.GetAbs();
    if (Clearance.X<0. || Clearance.Y<0.) return false;
    if (FMath::Min(Clearance.X,Clearance.Y)<=Margin && Layout.bNorCalWallRides) return true;
    const double Reach = Margin + CarpetRail::Width*.5;
    return AnyRail(Layout,P,Reach,[&](FVector2D A, FVector2D B)
    {
        return (P-FMath::ClosestPointOnSegment2D(P,A,B)).SizeSquared() <= FMath::Square(Reach);
    });
}

bool FPracticeCourse::OnCourse(FVector2D P) const
{
    if (Lane.OnCourse(P)) return true;
    // The sketch can end before a physical boundary. Bridge the gap next
    // to a rail or the Nor-Cal perimeter, keeping painted courses strict.
    if (!NearBoundary(P,Layout.Lane*.5)) return false;
    if (Layout.bNorCalWallRides) return true;
    double Distance;
    Lane.Paths[0].NearestKey(P,Distance);
    return Distance <= Layout.Lane;
}

bool FPracticeCourse::CrossesRail(FVector2D From, FVector2D To) const
{
    // A tire can climb the face. Reject a passage through the divider
    // only when the chassis origin moves across its centerline.
    const FVector2D Motion = To-From;
    return AnyRail(Layout,From,Motion.Size(),[&](FVector2D A, FVector2D B)
    {
        const FVector2D Axis = B-A;
        const double Denom = Motion ^ Axis;
        if (FMath::Abs(Denom)<1.e-9) return false;
        const double Along = ((A-From)^Axis)/Denom;
        const double Across = ((A-From)^Motion)/Denom;
        return Along>0. && Along<=1. && Across>=0. && Across<=1.;
    });
}

double FPracticeCourse::NearestKey(FVector2D P) const
{
    const auto& Path = Lane.Paths[0];
    double Distance;
    const double Key = Path.NearestKey(P,Distance);
    if (Layout.Barriers.IsEmpty()) return Key;
    const int32 End = FMath::Clamp(Algo::UpperBound(Path.Keys,Key),1,Path.Points.Num()-1);
    const auto Closest = FMath::ClosestPointOnSegment2D(P,Path.Points[End-1],Path.Points[End]);
    if (!CrossesRail(P,Closest)) return Key;

    // Beside a shared rail the geometrically nearest point can belong to
    // the opposite lane. Project onto the nearest unobstructed segment.
    double Best = FMath::Square(Distance + Layout.Lane);
    double Result = Key;
    for (int32 I=1; I<Path.Points.Num(); ++I)
    {
        const auto A = Path.Points[I-1], B = Path.Points[I];
        const auto Q = FMath::ClosestPointOnSegment2D(P,A,B);
        const double D = (P-Q).SizeSquared();
        if (D>=Best || CrossesRail(P,Q)) continue;
        Best = D;
        const double T = ((Q-A)|(B-A)) / FMath::Max((B-A).SizeSquared(),1.e-9);
        Result = FMath::Lerp(Path.Keys[I-1],Path.Keys[I],T);
    }
    return Result;
}

void FPracticeClock::Start(const FTimingLoop& Loop, const FCarpetGeometry& Lane)
{
    *this = FPracticeClock();
    Gate = Loop;
    const auto& Points = Lane.Paths[0].Points;
    Arc.Add(0.);
    for (int32 I = 1; I < Points.Num(); ++I)
        Arc.Add(Arc.Last() + FVector2D::Distance(Points[I-1], Points[I]));
}

double FPracticeClock::Station(const FPracticeCourse& Course, FVector2D P) const
{
    const auto& Path = Course.Lane.Paths[0];
    const double Key = Course.NearestKey(P);
    const int32 I = FMath::Clamp(Algo::UpperBound(Path.Keys, Key), 1, Arc.Num()-1);
    return FMath::Lerp(Arc[I-1], Arc[I], (Key-Path.Keys[I-1])/(Path.Keys[I]-Path.Keys[I-1]));
}

void FPracticeClock::Finish(UPracticeRun& Run, double Elapsed) const
{
    if (Run.IsEnded()) return;
    Run.EndedUtc = FDateTime::UtcNow();
    Run.Duration = TimedDuration(Elapsed);
    if (SessionStart < 0)
    {
        Run.StartedUtc = Run.EndedUtc;
        return;
    }
    const double End = FMath::Max(Elapsed, LastTime);
    if (InvalidStart >= 0 && End > InvalidStart)
    {
        Run.CompleteLap(InvalidStart, End-InvalidStart, TEXT("Course interrupted · unfinished"));
        Run.bInterruptedAtEnd = true;
    }
    for (auto& Lap : Run.Laps) Lap.Start -= SessionStart;
}

void FPracticeClock::Invalidate()
{
    // Preserve a started attempt until the next genuine crossing. A marshal
    // back to its last legal pose can still restore the original lap.
    if (LapStart >= 0) InvalidStart = LapStart;
    Previous.Reset();
    Travel = 0;
    LapStart = -1;
    bArmed = false;
}

void FPracticeClock::Step(FPracticeSample S, const FPracticeCourse& Course, UPracticeRun& Run)
{
    if (!FMath::IsFinite(S.Time) || S.Time < LastTime || S.Position.ContainsNaN() || !FMath::IsFinite(S.Speed))
    {
        Invalidate();
        return;
    }
    const bool FirstSample = !Previous && LastTime == 0.;
    LastTime = S.Time;
    if (!Course.OnCourse(S.Position) || (Previous && Course.CrossesRail(Previous->Position,S.Position)))
    {
        if (Previous && !BeforeExit)
        {
            BeforeExit = Previous;
            ExitStart = LapStart;
            ExitTravel = Travel;
        }
        Invalidate();
        return;
    }
    // A crash can bounce back into the lane while the driver reaches
    // for Marshal. Preserve its original exit until a fresh lap begins.
    const double Current = Station(Course, S.Position);
    const double Side = (S.Position - Gate.Center) | Gate.Forward;
    if (Previous)
    {
        const auto& A = Previous.GetValue();
        const double Dt = S.Time - A.Time;
        const double Distance = FVector2D::Distance(A.Position, S.Position);
        double Advance = Current - PreviousArc;
        const double Length = Arc.Last();
        // Unwrap the seam, retaining signed progress. Backtracking must be
        // driven again and repeated gate crossings cannot add lap distance.
        if (Advance > Length*.5) Advance -= Length;
        if (Advance < -Length*.5) Advance += Length;
        if (Run.bReverse) Advance *= -1.;
        // Bound displacement by measured speed. Never join distant samples
        // across a teleport, an infield cut or a change to an adjacent lane.
        bool Continuous = Dt > 0 && Distance <= 3. + Dt * FMath::Max(A.Speed, S.Speed) * 1.25 &&
            Distance < Length*.1;
        for (double D = 3; Continuous && D < Distance; D += 3)
            Continuous = Course.OnCourse(FMath::Lerp(A.Position, S.Position, D/Distance));
        const bool ProjectionJump = FMath::Abs(Advance) >= FMath::Min(Length*.15, Distance*12.+15.);
        // At a tight apex two visible points on the same turn can trade
        // places as the nearest projection. A slide against the boundary
        // earns no distance or crossing on that sample. The physical
        // displacement and divider checks above still have to pass.
        if (Continuous && ProjectionJump)
        {
            const double BuggyRadius = CarpetRail::Buggy(Course.Layout.Sketch).Half.Size();
            if (Course.NearBoundary(A.Position,BuggyRadius) && Course.NearBoundary(S.Position,BuggyRadius))
            {
                // Keep checking physical motion along the wall. A projection
                // onto a distant lane must return before leaving the wall.
                Previous = S;
                if (FMath::Abs(Advance) < FMath::Min(Length*.15,Course.Layout.Lane*2.))
                    PreviousArc = Current;
                return;
            }
            Continuous = false;
        }
        if (!Continuous) Invalidate();
        else
        {
            Travel += Advance;
            const double Before = (A.Position - Gate.Center) | Gate.Forward;
            if (bArmed && Before < 0 && Side >= 0)
            {
                const double Alpha = Before / (Before - Side);
                const auto Hit = FMath::Lerp(A.Position, S.Position, Alpha);
                if (((Hit - Gate.Line.Left) | (Hit - Gate.Line.Right)) <= 0.)
                {
                    bArmed = false;
                    const double Crossing = FMath::Lerp(A.Time, S.Time, Alpha);
                    if (LapStart < 0 || Travel >= Length*.95)
                    {
                        if (SessionStart < 0)
                        {
                            SessionStart = Crossing;
                            Run.StartedUtc = FDateTime::UtcNow();
                        }
                        if (LapStart >= 0)
                            Run.CompleteLap(LapStart, Crossing-LapStart);
                        else if (InvalidStart >= 0 && Crossing > InvalidStart)
                            Run.CompleteLap(InvalidStart, Crossing-InvalidStart, TEXT("Course interrupted"));
                        InvalidStart = -1;
                        LapStart = Crossing;
                        BeforeExit.Reset();
                        Travel = Advance*(1.-Alpha);
                    }
                }
            }
        }
    }
    if (Side < -3. || (FirstSample && Side < 0.)) bArmed = true;
    Previous = S;
    PreviousArc = Current;
}

TOptional<FVector2D> FPracticeClock::LastOnCourse() const
{
    if (BeforeExit) return BeforeExit->Position;
    if (Previous) return Previous->Position;
    return {};
}

void FPracticeClock::MarshalAt(FVector2D Position, const FPracticeCourse& Course, bool bReverse)
{
    if (BeforeExit)
    {
        LapStart = ExitStart;
        if (LapStart >= 0) InvalidStart = -1;
        Travel = ExitTravel;
    }
    // A reset cannot advance the lap or count as crossing the stripe.
    if (LastOnCourse())
    {
        double Delta = Station(Course, Position) - Station(Course, LastOnCourse().GetValue());
        if (bReverse) Delta *= -1;
        if (Delta > Arc.Last()*.5) Delta -= Arc.Last();
        if (Delta < -Arc.Last()*.5) Delta += Arc.Last();
        Travel += FMath::Min(0., Delta);
    }
    // Seed the new segment at the actual recovery pose. The reset itself
    // never crosses the gate. A short remaining run-up still counts.
    Previous = FPracticeSample{LastTime,Position,0.};
    PreviousArc = Station(Course, Position);
    BeforeExit.Reset();
    bArmed = ((Position-Gate.Center)|Gate.Forward) < 0.;
}

FString FPracticeClock::Status(double Elapsed, const UPracticeRun& Run) const
{
    if (LapStart < 0) return TEXT("Out-lap   ·   Cross the timing loop in the arrow direction");
    FString Text = FString::Printf(TEXT("Lap %d     %.3f s"), Run.Laps.Num()+1, FMath::Max(0., Elapsed-LapStart));
    if (!Run.Laps.IsEmpty()) Text += FString::Printf(TEXT("     Last  %.3f s"), Run.Laps.Last().Duration);
    return Text;
}
