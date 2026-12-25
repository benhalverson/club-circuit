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
    Version = 4;
    LapRange = Layout.Sketch.LapRange;
    LayoutId = Layout.Id;
    LayoutName = Layout.Name;
    bReverse = Layout.Sketch.bReverseLoop;
    SectorCount = Layout.Sketch.SectorKeys.IsEmpty() ? 0 : Layout.Sketch.SectorKeys.Num()+1;
    Setup = MoveTemp(Identity);
    // Include unsaved course edits. Camera changes do not change the circuit.
    auto Copy = Layout;
    Copy.Stand = {};
    Copy.Sketch.LapRange = {};
    Copy.Sketch.SectorKeys.Sort();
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
    if (!Run || Run->Id != Expected || !Run->IsEnded() || Run->Version < 1 || Run->Version > 4 ||
        !Run->LapRange.IsValid() || Run->SectorCount < 0 || Run->SectorCount == 1 ||
        (Run->Version < 4 && Run->SectorCount)) return nullptr;
    for (const auto& Lap : Run->Laps)
        if (!Lap.HasValidTimes(Run->SectorCount)) return nullptr;
    if (Run->Version >= 3) RestoreFactoryTires(Run->SetupFields);
    RestoreStockPackages(Run->SetupFields);
    return Run;
}

bool FPracticeLap::HasValidTimes(int32 SectorCount) const
{
    if (!FMath::IsFinite(Duration) || Duration <= 0 || SectorTimes.Num() > SectorCount) return false;
    if (!SectorCount) return true;
    double Total = 0;
    for (double Time : SectorTimes)
    {
        if (!FMath::IsFinite(Time) || Time <= 0.) return false;
        Total += Time;
    }
    if (SectorTimes.Num() == SectorCount) return FMath::IsNearlyEqual(Total,Duration,1.e-6);
    return !bValid && Total <= Duration+1.e-6;
}

void UPracticeRun::CompleteLap(double Start, double Seconds, FString Reason, TArray<double> SectorTimes)
{
    FPracticeLap Lap;
    Lap.Number = Laps.Num()+1;
    Lap.Start = Start;
    Lap.Duration = Seconds;
    Lap.SectorTimes = MoveTemp(SectorTimes);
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

namespace
{
    template<typename Durations>
    FString FormatSectors(const Durations& Times)
    {
        FString Text;
        int32 Index = 0;
        for (double Seconds : Times)
        {
            if (Index) Text += TEXT("     ");
            Text += FString::Printf(TEXT("S%d %.3f s"), ++Index, Seconds);
        }
        return Text;
    }
}

FString FPracticeLap::SectorSummary() const
{
    return SectorTimes.IsEmpty() ? FString() : TEXT("\n") + FormatSectors(SectorTimes);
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
    if (SectorCount)
        Result += TEXT("\nBest sectors   ") + (Stats.valid ? FormatSectors(Stats.bestSectors) : FString(TEXT("—")));
    return Result;
}

FString UPracticeRun::Summary() const
{
    FString Text = Statistics();
    for (const auto& Lap : Laps)
        Text += FString::Printf(TEXT("\nLap %d     %.3f s   %s"), Lap.Number, Lap.Duration, *Lap.Reason) + Lap.SectorSummary();
    return Text;
}

TOptional<double> FTimingLine::Crossing(FVector2D From, FVector2D To) const
{
    const double Before = (From-Center) | Forward;
    const double After = (To-Center) | Forward;
    if (Before >= 0. || After < 0.) return {};
    const double Alpha = Before/(Before-After);
    const auto Hit = FMath::Lerp(From,To,Alpha);
    if (((Hit-Line.Left) | (Hit-Line.Right)) > 0.) return {};
    return Alpha;
}

TOptional<FTimingLoop> FTimingLoop::Resolve(const FCarpetSketch& S, const FCarpetGeometry& G)
{
    if (!S.bTimingLoop || !S.bClosed) return {};
    auto Place = [&](FTimingLine& Stripe, double AtKey) {
        if (!FMath::IsFinite(AtKey) || AtKey < 0 || AtKey > S.Center.Num()) return false;
        const auto Section = G.Measure(AtKey);
        if (!Section || Section->Width() < 1.) return false;
        Stripe.Line = *Section;
        Stripe.Key = AtKey;
        Stripe.Center = G.Frame(AtKey, Stripe.Forward);
        if (S.bReverseLoop) Stripe.Forward *= -1.;
        return true;
    };
    FTimingLoop Result;
    if (!Place(Result,S.LoopKey)) return {};
    for (int32 I=0; I<S.SectorKeys.Num(); ++I)
    {
        FTimingLine Split;
        if (!Place(Split,S.SectorKeys[I])) return {};
        Split.EditorIndex = I;
        // Intersecting stripes make the split order depend on the driving line.
        auto Overlaps = [&](const FTimingLine& Other) {
            FVector A, B;
            FMath::SegmentDistToSegmentSafe(FVector(Split.Line.Left,0), FVector(Split.Line.Right,0),
                FVector(Other.Line.Left,0), FVector(Other.Line.Right,0), A, B);
            return (A-B).SizeSquared() < 1.;
        };
        // Keep the lines available for repair after changing the lane shape.
        if (Overlaps(Result)) ++Result.OverlapCount;
        for (const auto& Other : Result.Sectors)
            if (Overlaps(Other)) ++Result.OverlapCount;
        Result.Sectors.Add(Split);
    }
    auto Order = [&](const FTimingLine& Split) {
        const double Relative = (Split.Key-S.LoopKey) * (S.bReverseLoop ? -1. : 1.);
        return Relative < 0. ? Relative + S.Center.Num() : Relative;
    };
    Result.Sectors.Sort([&](const FTimingLine& A, const FTimingLine& B) { return Order(A) < Order(B); });
    return Result;
}

namespace
{
    // Ignore the low green dots. Use the same chords as the collision mesh
    // for bends, and reject distant pieces before doing any tessellation.
    template<typename Predicate>
    bool AnyRail(const FCarpetLayout& Layout, FVector2D P, double Range, Predicate Matches)
    {
        // Use the same end caps as the physical guard. At the toe the cap
        // seals the last millimeter up to the floor divider's centerline.
        if (Layout.AnyInsideRail([&](FVector2D A, FVector2D B) {
            const auto Cap = (B-A).GetSafeNormal()*CarpetRail::EndPadding;
            return Matches(A-Cap,B+Cap);
        })) return true;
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
    if (Layout.Barriers.IsEmpty() && Layout.Jumps.IsEmpty()) return Key;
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
    if (Gate.Sectors.IsEmpty()) return;
    FVector2D Forward;
    Lane.Frame(Gate.Key,Forward);
    RaceDirection = (Forward | Gate.Forward) < 0 ? -1. : 1.;
    LoopStation = StationAtKey(Lane.Paths[0],Gate.Key);
    for (const auto& Sector : Gate.Sectors)
        SectorEnds.Add(DistanceFromLoop(StationAtKey(Lane.Paths[0],Sector.Key)));
}

double FPracticeClock::DistanceFromLoop(double AtStation) const
{
    const double Distance = RaceDirection*(AtStation-LoopStation);
    return Distance < 0. ? Distance + Arc.Last() : Distance;
}

double FPracticeClock::Station(const FPracticeCourse& Course, FVector2D P) const
{
    return StationAtKey(Course.Lane.Paths[0], Course.NearestKey(P));
}

double FPracticeClock::StationAtKey(const FCarpetPathSamples& Path, double Key) const
{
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
    const double Interrupted = LapStart >= 0 ? LapStart : InvalidStart;
    const FString Reason = InterruptionReason();
    if (!Reason.IsEmpty() && Interrupted >= 0 && End > Interrupted)
    {
        Run.CompleteLap(Interrupted, End-Interrupted, Reason + TEXT(" · unfinished"), SectorTimes);
        Run.bInterruptedAtEnd = true;
    }
    for (auto& Lap : Run.Laps) Lap.Start -= SessionStart;
}

void FPracticeClock::Invalidate()
{
    // Preserve a started attempt until the next genuine crossing. A marshal
    // back to its last legal pose can still restore the original lap. Freeze
    // the split prefix while interrupted, even if we bounce back on course.
    if (LapStart >= 0) InvalidStart = LapStart;
    Previous.Reset();
    Travel = 0;
    LapStart = -1;
    bArmed = false;
}

FString FPracticeClock::MissedSector() const
{
    return FString::Printf(TEXT("Missed sector %d"), SectorTimes.Num()+1);
}

FString FPracticeClock::InterruptionReason() const
{
    // No later stripe may reveal a bypass on the bank. Require both
    // progress and position to be past the stripe. A projection jump
    // beside a divider can put one ahead of the other.
    if (bSkippedSector) return MissedSector();
    const int32 Next = SectorTimes.Num();
    if (LapStart >= 0. && SectorEnds.IsValidIndex(Next) && Travel > SectorEnds[Next])
    {
        // The bank can bypass the loop as well. Unwrap the position to
        // the circuit nearest Travel, even if no new lap was started.
        const double Position = DistanceFromLoop(PreviousArc);
        const double Circuits = FMath::RoundToDouble((Travel-Position)/Arc.Last());
        if (Position + Circuits*Arc.Last() > SectorEnds[Next]) return MissedSector();
    }
    return InvalidStart >= 0. ? FString(TEXT("Course interrupted")) : FString();
}

void FPracticeClock::CrossLoop(double Time, double Progress, UPracticeRun& Run)
{
    if (SessionStart < 0.)
    {
        SessionStart = Time;
        Run.StartedUtc = FDateTime::UtcNow();
    }
    if (LapStart >= 0.)
    {
        FString Reason;
        if (SectorTimes.Num() != Gate.Sectors.Num()) Reason = MissedSector();
        else if (Progress < Arc.Last()*.95) Reason = TEXT("Incomplete course");
        else if (!SectorTimes.IsEmpty()) SectorTimes.Add(Time-SectorStart);
        Run.CompleteLap(LapStart, Time-LapStart, MoveTemp(Reason), MoveTemp(SectorTimes));
    }
    else if (InvalidStart >= 0. && Time > InvalidStart)
    {
        const FString Reason = InterruptionReason();
        Run.CompleteLap(InvalidStart, Time-InvalidStart, Reason, MoveTemp(SectorTimes));
    }
    InvalidStart = -1.;
    SectorTimes.Reset();
    bSkippedSector = false;
    SectorStart = LapStart = Time;
    BeforeExit.Reset();
}

void FPracticeClock::CrossLines(const FPracticeSample& From, const FPracticeSample& To,
    double Advance, UPracticeRun& Run)
{
    // A single physics step can span the finish and the first split of
    // the next lap. Dispatch hits by crossing time, not by stripe number.
    struct FHit { double Alpha; int32 Index; };
    TArray<FHit,TInlineAllocator<4>> Hits;
    if (bArmed)
        if (const auto Alpha = Gate.Crossing(From.Position, To.Position))
            Hits.Add({*Alpha, INDEX_NONE});
    for (int32 I=0; I<Gate.Sectors.Num(); ++I)
        if (const auto Alpha = Gate.Sectors[I].Crossing(From.Position, To.Position))
            Hits.Add({*Alpha, I});
    Hits.Sort([](const FHit& A, const FHit& B) { return A.Alpha < B.Alpha; });
    Travel += Advance;
    for (const FHit& Hit : Hits)
    {
        const double Time = FMath::Lerp(From.Time, To.Time, Hit.Alpha);
        const double Remainder = Advance*(1.-Hit.Alpha);
        const double Progress = Travel-Remainder;
        if (Hit.Index == INDEX_NONE)
        {
            bArmed = false;
            // Signed progress at the same stripe is near zero after a
            // backtrack, near one circuit for a returning lap.
            if (LapStart >= 0. && Progress < Arc.Last()*.5) continue;
            CrossLoop(Time, Progress, Run);
            Travel = Remainder;
        }
        // Use the stripe's position to disambiguate laps. Close to a
        // divider, projected progress alone can fall either side of zero.
        else if (LapStart >= 0. && !bSkippedSector &&
            FMath::Abs(Progress-SectorEnds[Hit.Index]) < Arc.Last()*.5)
        {
            if (Hit.Index < SectorTimes.Num()) continue; // Already crossed before backtracking.
            if (Hit.Index > SectorTimes.Num()) bSkippedSector = true;
            else
            {
                SectorTimes.Add(Time-SectorStart);
                SectorStart = Time;
            }
        }
    }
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
    double Current = Station(Course, S.Position);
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
        // earns no projected distance. Keep genuine physical crossings
        // after the displacement and divider checks above have passed.
        if (Continuous && ProjectionJump)
        {
            const double BuggyRadius = CarpetRail::Buggy(Course.Layout.Sketch).Half.Size();
            Continuous = Course.NearBoundary(A.Position,BuggyRadius) && Course.NearBoundary(S.Position,BuggyRadius);
            if (Continuous)
            {
                // Keep the last projection if this one belongs to a
                // distant lane. The car must return to it before leaving the wall.
                if (FMath::Abs(Advance) >= FMath::Min(Length*.15,Course.Layout.Lane*2.))
                    Current = PreviousArc;
                Advance = 0.;
            }
        }
        if (!Continuous) Invalidate();
        else CrossLines(A, S, Advance, Run);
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
    if (bSkippedSector) Text += TEXT("     ") + MissedSector();
    else if (!SectorTimes.IsEmpty()) Text += FString::Printf(TEXT("     S%d %.3f s"),SectorTimes.Num(),SectorTimes.Last());
    if (!Run.Laps.IsEmpty()) Text += FString::Printf(TEXT("     Last  %.3f s"), Run.Laps.Last().Duration);
    return Text;
}
