#include "CarpetRailGeometry.h"
#include "Algo/BinarySearch.h"

namespace CarpetRail
{
    // Intersect neighbouring offset lines at each vertex, then measure travel
    // on that polyline. Inside and outside bends have different travel lengths.
    struct FOffsetPath
    {
        TArray<FVector2D> Points;
        TArray<double> Distances;

        FOffsetPath(const TArray<FVector2D>& Edge, double Offset, bool bClosed)
        {
            const int32 Last = Edge.Num() - 1;
            for (int32 I = 0; I <= Last; ++I)
            {
                auto In = (Edge[I] - Edge[I ? I-1 : bClosed ? Last-1 : 0]).GetSafeNormal();
                auto Out = (Edge[I < Last ? I+1 : bClosed ? 1 : Last] - Edge[I]).GetSafeNormal();
                if (In.IsZero()) In = Out;
                if (Out.IsZero()) Out = In;
                const auto Bisector = (In + Out) / FMath::Max(.5, 1. + (In | Out));
                const auto P = Edge[I] + FVector2D(-Bisector.Y, Bisector.X) * Offset;
                const double D = I ? Distances.Last() + (P - Points.Last()).Size() : 0.;
                Points.Add(P);
                Distances.Add(D);
            }
        }

        FVector2D Sample(double Distance) const
        {
            const int32 I = FMath::Clamp(Algo::LowerBound(Distances, Distance), 1, Points.Num() - 1);
            const double Span = Distances[I] - Distances[I-1];
            return FMath::Lerp(Points[I-1], Points[I],
                FMath::Clamp((Distance - Distances[I-1]) / FMath::Max(Span, 1.e-8), 0., 1.));
        }
    };

    static void Align(FCarpetBarrier& Piece, FVector2D A, FVector2D B)
    {
        const auto Chord = B - A;
        Piece.Yaw = FMath::RadiansToDegrees(FMath::Atan2(Chord.Y, Chord.X)) - Piece.Turn() * .5;
        Piece.Position = (A + B - (Piece.LocalPoint(0) + Piece.LocalPoint(1)).GetRotated(Piece.Yaw)) * .5;
    }

    struct FFitStep
    {
        double Cost = DBL_MAX;
        double Travel = 0;
        int32 Previous = INDEX_NONE;
        EBarrierKind Type = EBarrierKind::FourFeet;
        bool bMirror = false;
    };

    void Fit(const TArray<FVector2D>& Edge, double Offset, bool bClosed, TArray<FCarpetBarrier>& Result)
    {
        const FOffsetPath Path(Edge, Offset, bClosed);
        // Keep the best combination per cm of progress. Bucketing only prunes
        // alternatives. Sampling and placement always use exact catalog lengths.
        constexpr int32 MaxTravel = 100000;
        const double Total = Path.Distances.Last();
        // Refuse a path beyond the search budget instead of certifying a truncated chain.
        if (!FMath::IsFinite(Total) || Total > MaxTravel) return;
        // An open straight can end between catalog lengths. Leave its
        // terminal free instead of using a row of bends to consume the residual.
        const bool bStraight = !bClosed &&
            Total - (Path.Points.Last() - Path.Points[0]).Size() <= JointTolerance;
        TArray<FFitStep> Steps;
        Steps.SetNum(FMath::CeilToInt(Total) + 2);
        Steps[0].Cost = 0;
        double Best = DBL_MAX;
        int32 End = 0;
        FCarpetBarrier Piece;
        for (int32 I = 0; I < Steps.Num(); ++I)
        {
            const auto& Step = Steps[I];
            if (Step.Cost == DBL_MAX) continue;
            const double Remaining = Total - Step.Travel;
            const double Cost = Step.Cost + FMath::Square(Remaining) * 8;
            if (I && Cost < Best) { End = I; Best = Cost; }
            for (auto Type : {EBarrierKind::EightFeet, EBarrierKind::FourFeet, EBarrierKind::Bend45,
                EBarrierKind::Bend90, EBarrierKind::Bend135})
            {
                Piece.SetType(Type);
                if (bStraight && Piece.IsBend()) continue;
                const double Length = Piece.Length();
                if (Length > Remaining + .5) continue;
                const double Travel = Step.Travel + Length;
                const int32 Bucket = FMath::RoundToInt(Travel);
                const auto A = Path.Sample(Step.Travel), B = Path.Sample(Travel);
                for (int32 Mirror = 0; Mirror <= int32(Piece.IsBend()); ++Mirror)
                {
                    Piece.bMirror = Mirror != 0;
                    Align(Piece, A, B);
                    double Error = 0;
                    for (int32 K = 0; K <= 4; ++K)
                    {
                        const double F = K * .25;
                        Error += (Piece.Point(F) - Path.Sample(Step.Travel + Length * F)).SizeSquared();
                    }
                    const double Score = Step.Cost + Error * Length / 5 + 100;
                    if (Score < Steps[Bucket].Cost)
                        Steps[Bucket] = {Score, Travel, I, Type, Piece.bMirror};
                }
            }
        }
        TArray<int32> Chain;
        for (int32 I = End; I > 0; I = Steps[I].Previous) Chain.Add(I);
        while (!Chain.IsEmpty())
        {
            const auto& Step = Steps[Chain.Pop()];
            auto& B = Result.AddDefaulted_GetRef();
            B.SetType(Step.Type);
            B.bMirror = Step.bMirror;
            Align(B, Path.Sample(Steps[Step.Previous].Travel), Path.Sample(Step.Travel));
        }
    }

    // Project every collision box so that the correction clears the entire
    // piece, even when several of its chords intersect the other rail.
    static FVector2D Interval(const FShape& Shape, FVector2D Axis)
    {
        FVector2D Range(DBL_MAX, -DBL_MAX);
        for (const auto& Box : Shape.Boxes)
        {
            const double Center = Box.Center | Axis, Half = Box.Project(Axis);
            Range.X = FMath::Min(Range.X, Center - Half);
            Range.Y = FMath::Max(Range.Y, Center + Half);
        }
        return Range;
    }

    static FVector2D Separation(const FShape& A, const FShape& B)
    {
        double Best = DBL_MAX;
        FVector2D Move(0, 0);
        for (const auto* Shape : {&A, &B})
        for (const auto& Box : Shape->Boxes)
        for (const auto Axis : {Box.Forward, Box.Side()})
        {
            const auto U = Interval(A, Axis), V = Interval(B, Axis);
            const double Positive = V.Y - U.X, Negative = U.Y - V.X;
            if (FMath::Min(Positive, Negative) >= Best) continue;
            Best = FMath::Min(Positive, Negative);
            Move = Axis * ((Positive < Negative ? 1 : -1) * (Best + .5));
        }
        return Move;
    }

    void Separate(TArray<FCarpetBarrier>& Pieces, int32 LeftCount, bool bClosed, const TArray<FIntPoint>& Pairs)
    {
        for (auto Pair : Pairs)
        {
            const auto Run = FRun::ForSide(Pair.X < LeftCount, LeftCount, Pieces.Num(), bClosed);
            if (Run.Previous(Pair.X) == Pair.Y) Swap(Pair.X, Pair.Y);
            auto& A = Pieces[Pair.X];
            auto& B = Pieces[Pair.Y];
            if (Run.Next(Pair.X) == Pair.Y)
            {
                // Unfold the shared joint about its pivot.
                const double Angle = FMath::FindDeltaAngleDegrees(A.Yaw + A.Turn(), B.Yaw) * .25;
                const auto Pivot = (A.Point(1) + B.Point(0)) * .5;
                A.Yaw += Angle;
                B.Yaw -= Angle;
                A.Position += Pivot - A.Point(1);
                B.Position += Pivot - B.Point(0);
                continue;
            }
            const auto Move = Separation(FShape(A), FShape(B)) * .5;
            A.Position += Move;
            B.Position -= Move;
        }
    }

    void Connect(TArrayView<FCarpetBarrier> Pieces, bool bClosed, FVector2D Room)
    {
        // Project neighbouring joint positions onto the fixed chord length
        // constraints. Reconstruct rigid pieces even if the solve cannot close.
        const int32 N = Pieces.Num();
        if (N < 2) return;
        TArray<FVector2D> Nodes;
        TArray<double> Chords;
        for (int32 I = 0; I < N; ++I)
        {
            const auto A = Pieces[I].Point(0), B = Pieces[I].Point(1);
            Nodes.Add(I || bClosed ? (A + Pieces[(I + N - 1) % N].Point(1)) * .5 : A);
            Chords.Add((B - A).Size());
        }
        if (!bClosed) Nodes.Add(Pieces.Last().Point(1));
        for (int32 Iteration = 0; Iteration < 512; ++Iteration)
        {
            double Error = 0;
            for (int32 I = 0; I < N; ++I)
            {
                auto& A = Nodes[I];
                auto& B = Nodes[(I+1) % Nodes.Num()];
                // Keep a run of straights collinear while moving its joints.
                // Project the shared node toward its position on the line
                // between the two outer endpoints, weighted by catalog length.
                const int32 Next = (I + 1) % N;
                if ((bClosed || Next) && !Pieces[I].IsBend() && !Pieces[Next].IsBend())
                {
                    const auto C = Nodes[(I + 2) % Nodes.Num()];
                    const auto Target = FMath::Lerp(A, C, Chords[I] / (Chords[I] + Chords[Next]));
                    const auto Shift = (Target - B) * .5;
                    B += Shift;
                    Error = FMath::Max(Error, Shift.Size());
                }
                const auto Delta = B - A;
                const double D = Delta.Size();
                if (D < 1.e-8) continue;
                const auto Correction = Delta * (.5 * (D - Chords[I]) / D);
                A += Correction;
                B -= Correction;
                Error = FMath::Max(Error, FMath::Abs(D - Chords[I]));
                if (Iteration % 8 != 0) continue;
                Align(Pieces[I], A, B);
                const auto Bounds = FShape(Pieces[I]).Bounds;
                const auto Limit = Room * .5 - FVector2D(.05, .05);
                const auto Shift = (-Limit - Bounds.Min).ComponentMax(FVector2D::ZeroVector) +
                    (Limit - Bounds.Max).ComponentMin(FVector2D::ZeroVector);
                A += Shift;
                B += Shift;
                Error = FMath::Max(Error, Shift.Size());
            }
            if (Iteration % 8 == 0 && Error < .001) break;
        }
        for (int32 I = 0; I < N; ++I) Align(Pieces[I], Nodes[I], Nodes[(I+1) % Nodes.Num()]);
    }
}
