#include "PracticeTiming.h"
#include "Algo/BinarySearch.h"
#include "Misc/SecureHash.h"
#include "Serialization/MemoryWriter.h"

void UPracticeRun::Begin(const FCarpetLayout& Layout, FString Identity)
{
    Id = FGuid::NewGuid();
    LayoutId = Layout.Id;
    LayoutName = Layout.Name;
    bReverse = Layout.Sketch.bReverseLoop;
    Setup = MoveTemp(Identity);
    // Include unsaved course edits. Camera changes do not change the circuit.
    auto Copy = Layout;
    Copy.Stand = {};
    TArray<uint8> Data;
    FMemoryWriter Archive(Data);
    Archive.SetWantBinaryPropertySerialization(true);
    FCarpetLayout::StaticStruct()->SerializeItem(Archive, &Copy, nullptr);
    LayoutRevision = FMD5::HashBytes(Data.GetData(), Data.Num());
    StartedUtc = FDateTime::UtcNow();
}

FString UPracticeRun::Slot() const
{
    return (FParse::Param(FCommandLine::Get(), TEXT("CarpetTest")) ?
        TEXT("CarpetTest_Run_") : TEXT("PracticeRun_")) + Id.ToString();
}

FString UPracticeRun::Summary() const
{
    FString Text = FString::Printf(TEXT("%s   ·   %.3f s   ·   %d completed laps"), *LayoutName, Duration, Laps.Num());
    Text += FString::Printf(TEXT("\nMarshal delay %.1f s   ·   %d recoveries"), MarshalDelay, Recoveries.Num());
    for (const auto& Lap : Laps)
        Text += FString::Printf(TEXT("\nLap %d     %.3f s"), Lap.Number, Lap.Duration);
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

void FPracticeClock::Start(const FTimingLoop& Loop, const FCarpetGeometry& Lane)
{
    *this = FPracticeClock();
    Gate = Loop;
    const auto& Points = Lane.Paths[0].Points;
    Arc.Add(0.);
    for (int32 I = 1; I < Points.Num(); ++I)
        Arc.Add(Arc.Last() + FVector2D::Distance(Points[I-1], Points[I]));
}

double FPracticeClock::Station(const FCarpetPathSamples& Path, FVector2D P) const
{
    double Distance;
    const double Key = Path.NearestKey(P, Distance);
    const int32 I = FMath::Clamp(Algo::UpperBound(Path.Keys, Key), 1, Arc.Num()-1);
    return FMath::Lerp(Arc[I-1], Arc[I], (Key-Path.Keys[I-1])/(Path.Keys[I]-Path.Keys[I-1]));
}

void FPracticeClock::Invalidate()
{
    Previous.Reset();
    Travel = 0;
    LapStart = -1;
    bArmed = false;
}

void FPracticeClock::Step(FPracticeSample S, const FCarpetGeometry& Lane, UPracticeRun& Run)
{
    if (!FMath::IsFinite(S.Time) || S.Time < LastTime || S.Position.ContainsNaN() || !FMath::IsFinite(S.Speed))
    {
        Invalidate();
        return;
    }
    const bool FirstSample = !Previous && LastTime == 0.;
    LastTime = S.Time;
    if (!Lane.OnCourse(S.Position))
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
    const double Current = Station(Lane.Paths[0], S.Position);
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
            Distance < Length*.1 && FMath::Abs(Advance) < FMath::Min(Length*.15, Distance*12.+15.);
        for (double D = 3; Continuous && D < Distance; D += 3)
            Continuous = Lane.OnCourse(FMath::Lerp(A.Position, S.Position, D/Distance));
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
                        if (LapStart >= 0)
                            Run.Laps.Add(FPracticeLap{Run.Laps.Num()+1, LapStart, Crossing-LapStart});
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

void FPracticeClock::MarshalAt(FVector2D Position, const FCarpetGeometry& Lane, bool bReverse)
{
    if (BeforeExit)
    {
        LapStart = ExitStart;
        Travel = ExitTravel;
    }
    // A reset cannot advance the lap or count as crossing the stripe.
    if (LastOnCourse())
    {
        double Delta = Station(Lane.Paths[0], Position) - Station(Lane.Paths[0], LastOnCourse().GetValue());
        if (bReverse) Delta *= -1;
        if (Delta > Arc.Last()*.5) Delta -= Arc.Last();
        if (Delta < -Arc.Last()*.5) Delta += Arc.Last();
        Travel += FMath::Min(0., Delta);
    }
    // Seed the new segment at the actual recovery pose. The reset itself
    // never crosses the gate. A short remaining run-up still counts.
    Previous = FPracticeSample{LastTime,Position,0.};
    PreviousArc = Station(Lane.Paths[0], Position);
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
