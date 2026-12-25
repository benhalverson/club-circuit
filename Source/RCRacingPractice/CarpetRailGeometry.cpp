#include "CarpetRailGeometry.h"

double FCarpetBarrier::Turn() const
{
    return IsBend() ? (bMirror ? -45. : 45.) * (Kind - int32(EBarrierKind::Bend45) + 1) : 0.;
}

double FCarpetBarrier::Length() const
{
    if (IsDot()) return 0;
    if (IsBend()) return CarpetRail::Radius * FMath::DegreesToRadians(FMath::Abs(Turn()));
    return (Type() == EBarrierKind::FourFeet ? 4 : 8) * CmPerFoot;
}

FVector2D FCarpetBarrier::LocalPoint(double Fraction) const
{
    if (!IsBend()) return {(Fraction - .5) * Length(), 0};
    const double Angle = FMath::DegreesToRadians(FMath::Abs(Turn()) * Fraction);
    return FVector2D(FMath::Sin(Angle), (bMirror ? -1 : 1) * (1 - FMath::Cos(Angle))) * CarpetRail::Radius;
}

FVector2D FCarpetBarrier::Point(double Fraction) const
{
    const auto& Path = Mount.ProjectedRail;
    if (Path.IsEmpty()) return Position + LocalPoint(Fraction).GetRotated(Yaw);
    if (!IsBend())
        return FMath::Lerp(Position, Fraction < .5 ? Path[0] : Path.Last(), FMath::Abs(2*Fraction-1));
    const double T = FMath::Clamp(Fraction,0.,1.)*(Path.Num()-1);
    const int32 I = FMath::Min(FMath::FloorToInt(T), Path.Num()-2);
    return FMath::Lerp(Path[I], Path[I+1], T-I);
}

TArray<FVector2D> FCarpetBarrier::Points() const
{
    if (IsDot()) return {Position};
    if (!Mount.ProjectedRail.IsEmpty()) return Mount.ProjectedRail;
    const int32 Steps = IsBend() ? FMath::RoundToInt(FMath::Abs(Turn()) / 5) : 1;
    TArray<FVector2D> Result;
    Result.Reserve(Steps + 1);
    for (int32 I = 0; I <= Steps; ++I) Result.Add(Point(double(I) / Steps));
    return Result;
}

namespace CarpetRail
{
    FRectangle Segment(FVector2D A, FVector2D B, double Thickness)
    {
        // Match the 1 mm extension of each cube end that seals the bend chords.
        return {(A + B) * .5, (B - A).GetSafeNormal(), {(B - A).Size() * .5 + EndPadding, Thickness * .5}};
    }

    FRectangle Buggy(const FCarpetSketch& Sketch)
    {
        // Include the tire edges (14.15 + 3.25 cm fore/aft, 11.715 + 1.25 cm across).
        return {Sketch.Start, FVector2D(1, 0).GetRotated(Sketch.Yaw), {18, 13}};
    }

    double FRectangle::Project(FVector2D Axis) const
    {
        return Half.X * FMath::Abs(Forward | Axis) + Half.Y * FMath::Abs(Side() | Axis);
    }

    FBox2D FRectangle::Bounds() const
    {
        // Extrema of all four transformed corners.
        const FVector2D Extent = (Forward * Half.X).GetAbs() + (Side() * Half.Y).GetAbs();
        return FBox2D(Center - Extent, Center + Extent);
    }

    FTransform FRectangle::Transform(double Height) const
    {
        return FTransform(FVector(Forward, 0).Rotation(), FVector(Center, Height * .5),
            FVector(Half * 2, Height) / 100.);
    }

    double FRectangle::Distance(FVector2D P) const
    {
        const auto Delta = P - Center;
        return FVector2D(FMath::Max(0., FMath::Abs(Delta | Forward) - Half.X),
            FMath::Max(0., FMath::Abs(Delta | Side()) - Half.Y)).Size();
    }

    bool FRectangle::Intersects(const FRectangle& Other) const
    {
        for (auto Axis : {Forward, Side(), Other.Forward, Other.Side()})
            if (FMath::Abs((Center - Other.Center) | Axis) >= Project(Axis) + Other.Project(Axis) - 1.e-8)
                return false;
        return true;
    }

    bool FRectangle::IntersectsSegment(FVector2D A, FVector2D B) const
    {
        double Near, Far;
        return Clip(A, B-A, Near, Far) && Near < 1 && Far > 0;
    }

    bool FRectangle::Clip(FVector2D Origin, FVector2D Axis, double& Near, double& Far) const
    {
        Near = -DBL_MAX;
        Far = DBL_MAX;
        for (auto Normal : {Forward, Side()})
        {
            const double Speed = Axis | Normal;
            const double Delta = (Center - Origin) | Normal;
            const double Extent = Project(Normal);
            if (FMath::Abs(Speed) < 1.e-10)
            {
                if (FMath::Abs(Delta) > Extent) return false;
                continue;
            }
            const double A = (Delta - Extent) / Speed, B = (Delta + Extent) / Speed;
            Near = FMath::Max(Near, FMath::Min(A, B));
            Far = FMath::Min(Far, FMath::Max(A, B));
            if (Near > Far) return false;
        }
        return true;
    }

    FShape::FShape(const FCarpetBarrier& Piece) : Bounds(ForceInit)
    {
        if (Piece.IsDot())
        {
            const FVector2D Extent(DotRadius, DotRadius);
            Bounds = FBox2D(Piece.Position - Extent, Piece.Position + Extent);
            return;
        }
        const auto Points = Piece.Points();
        Boxes.Reserve(Points.Num() - 1);
        for (int32 I = 1; I < Points.Num(); ++I)
        {
            const auto Box = Segment(Points[I-1], Points[I]);
            Boxes.Add(Box);
            Bounds += Box.Bounds();
        }
    }

    static bool OnFloor(const FBox2D& Bounds, FVector2D Room)
    {
        const auto H = Room * .5;
        return Bounds.Min.X >= -H.X && Bounds.Max.X <= H.X && Bounds.Min.Y >= -H.Y && Bounds.Max.Y <= H.Y;
    }

    bool FShape::Inside(FVector2D Room) const { return OnFloor(Bounds, Room); }

    double FShape::Distance(FVector2D P) const
    {
        if (Boxes.IsEmpty()) return FMath::Max(0., (P - Bounds.GetCenter()).Size() - DotRadius);
        double Best = DBL_MAX;
        for (const auto& Box : Boxes) Best = FMath::Min(Best, Box.Distance(P));
        return Best;
    }

    bool FShape::Hits(const FRectangle& Body) const
    {
        if (Boxes.IsEmpty()) return Body.Distance(Bounds.GetCenter()) < DotRadius;
        return Boxes.ContainsByPredicate([&](const FRectangle& Box) { return Body.Intersects(Box); });
    }

    void FDriveCheck::Validate(const FCarpetLayout& Layout)
    {
        *this = FDriveCheck();
        const auto Body = Buggy(Layout.Sketch);
        if (Layout.Sketch.bHasStart && !OnFloor(Body.Bounds(), Layout.Room))
        {
            bStartBlocked = true;
            Problem = TEXT("Move the start pose clear of the perimeter wall.");
        }
        for (int32 I = 0; I < Layout.Barriers.Num(); ++I)
        {
            const auto& B = Layout.Barriers[I];
            const FShape Shape(B);
            if (!Shape.Inside(Layout.Room))
            {
                Invalid.Add(I);
                if (Problem.IsEmpty()) Problem = B.IsDot() ? TEXT("Dot outside the floor.") : TEXT("Rail outside the floor.");
            }
            if (Layout.Sketch.bHasStart && Shape.Hits(Body))
            {
                Invalid.Add(I);
                bStartBlocked = true;
                if (Problem.IsEmpty()) Problem = B.IsDot() ? TEXT("Move the start pose clear of the dot.") :
                    TEXT("Move the start pose clear of the rail.");
            }
        }
    }

    static bool JointContact(const FCarpetBarrier& A, const FCarpetBarrier& B)
    {
        // Use actual end tangents, not the first/last chords (off by 2.5 degrees).
        // At a curved joint the inner faces meet at half-width * tan(angle/2)
        // along each rail. The entire join, including cube padding, must stay
        // within the half-width cap. Straight end faces must also line up.
        const double Angle = FMath::Abs(FMath::FindDeltaAngleDegrees(A.Yaw + A.Turn(), B.Yaw));
        if (Angle >= 90) return false;
        const double Radians = FMath::DegreesToRadians(Angle);
        if (A.IsBend() || B.IsBend())
            return Width * .5 * FMath::Tan(Radians * .5) + EndPadding < Width * .5;
        return Connected(FMath::Sin(Radians) * Width * .5);
    }

    static bool Overlap(const FShape& A, const FShape& B, bool bAB, bool bBA)
    {
        if (!A.Bounds.Intersect(B.Bounds)) return false;
        // A curved cap spans multiple short chords. A two-piece loop can
        // share both caps, so consider each direction independently.
        const double Cap = Width * .5 + 2 * EndPadding;
        for (int32 I = 0; I < A.Boxes.Num(); ++I)
        for (int32 J = 0; J < B.Boxes.Num(); ++J)
        {
            const auto& P = A.Boxes[I];
            const auto& Q = B.Boxes[J];
            if (!P.Intersects(Q)) continue;
            // All chords in one catalog piece have equal length.
            if (bAB && (A.Boxes.Num()-1-I) * 2 * P.Half.X <= Cap && J * 2 * Q.Half.X <= Cap) continue;
            if (bBA && (B.Boxes.Num()-1-J) * 2 * Q.Half.X <= Cap && I * 2 * P.Half.X <= Cap) continue;
            return true;
        }
        return false;
    }

    bool Conflicts(const FCarpetBarrier& A, const FCarpetBarrier& B)
    {
        const FShape First(A), Second(B);
        if (A.IsDot()) return Second.Distance(A.Position) < DotRadius;
        if (B.IsDot()) return First.Distance(B.Position) < DotRadius;
        auto Joined = [](const FCarpetBarrier& From, const FCarpetBarrier& To) {
            return Connected((From.Point(1)-To.Point(0)).Size()) && JointContact(From,To);
        };
        return Overlap(First, Second, Joined(A,B), Joined(B,A));
    }

    void FValidation::Validate(const TArray<FCarpetBarrier>& Pieces, int32 LeftCount,
        const FCarpetLayout& Layout, const FCarpetGeometry& Geometry)
    {
        *this = FValidation();
        TArray<FShape> Shapes;
        TArray<int32> Next;
        Shapes.Reserve(Pieces.Num());
        Next.Init(INDEX_NONE, Pieces.Num());
        for (int32 Side = 0; Side < 2; ++Side)
        {
            const auto Run = FRun::ForSide(Side == 0, LeftCount, Pieces.Num(), Layout.Sketch.bClosed);
            if (Run.Begin == Run.End)
            {
                const auto& Edge = Geometry.Paths[Side + 1].Points;
                Conflicts.Add({INDEX_NONE, Edge[0]});
                Gaps.Add({Edge[0], Edge.Last()});
                continue;
            }
            for (int32 I = Run.Begin; I < Run.End; ++I)
            {
                Shapes.Emplace(Pieces[I]);
                if (!Shapes.Last().Inside(Layout.Room))
                {
                    ++Outside;
                    Invalid.Add(I);
                    Conflicts.Add({I, Pieces[I].Point(.5)});
                }
                const int32 J = Run.Next(I);
                if (J == INDEX_NONE) continue;
                const auto A = Pieces[I].Point(1), B = Pieces[J].Point(0);
                if (I != J && Connected((A - B).Size()))
                {
                    if (JointContact(Pieces[I], Pieces[J])) Next[I] = J;
                }
                else
                {
                    Gaps.Add({A, B});
                    Conflicts.Add({J, B});
                }
            }
        }
        for (int32 I = 0; I < Pieces.Num(); ++I)
        for (int32 J = I + 1; J < Pieces.Num(); ++J)
        {
            if (!Overlap(Shapes[I], Shapes[J], Next[I] == J, Next[J] == I)) continue;
            Overlaps.Emplace(I, J);
            const auto Min = Shapes[I].Bounds.Min.ComponentMax(Shapes[J].Bounds.Min);
            const auto Max = Shapes[I].Bounds.Max.ComponentMin(Shapes[J].Bounds.Max);
            Conflicts.Add({I, (Min + Max) * .5});
            Invalid.Add(I);
            Invalid.Add(J);
        }
    }
}
