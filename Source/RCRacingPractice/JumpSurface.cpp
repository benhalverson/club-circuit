#include "JumpGeometry.h"
#include "Algo/BinarySearch.h"

using namespace CarpetRail;

FVector2D FJumpFootprint::Limits(double X) const
{
    if (Rows.IsEmpty()) return {0,1};
    const int32 I = FMath::Clamp(Algo::LowerBoundBy(Rows, X, [](FVector R) { return R.X; }), 1, Rows.Num()-1);
    const auto A = Rows[I-1], B = Rows[I];
    const double T = FMath::Clamp((X-A.X)/(B.X-A.X), 0., 1.);
    return FMath::Lerp(FVector2D(A.Y,A.Z), FVector2D(B.Y,B.Z), T);
}

FVector2D FJumpFootprint::Point(double X, double Y) const
{
    const auto Span = Limits(X);
    return Origin + U*X + V*FMath::Lerp(Span.X, Span.Y, Y);
}

FVector2D FJumpFootprint::Coordinates(FVector2D P) const
{
    const auto Delta = P - Origin;
    const double Det = U ^ V;
    const double X = (Delta ^ V) / Det;
    const auto Span = Limits(X);
    return {X, ((U ^ Delta)/Det-Span.X)/(Span.Y-Span.X)};
}

bool FJumpFootprint::Contains(FVector2D P) const
{
    const auto UV = Coordinates(P);
    return UV.GetMin() >= -1.e-8 && UV.GetMax() <= 1. + 1.e-8;
}

TArray<FVector2D> FJumpFootprint::Outline() const
{
    if (Rows.IsEmpty()) return {Origin, Origin + U, Origin + U + V, Origin + V, Origin};
    TArray<FVector2D> Result;
    Result.Reserve(2*Rows.Num()+1);
    for (const auto& R : Rows) Result.Add(Origin + U*R.X + V*R.Y);
    for (int32 I = Rows.Num()-1; I >= 0; --I) Result.Add(Origin + U*Rows[I].X + V*Rows[I].Z);
    Result.Add(Point(0,0));
    return Result;
}

bool FJumpFootprint::Intersects(const FJumpFootprint& Other) const
{
    if (!Rows.IsEmpty() || !Other.Rows.IsEmpty())
    {
        const auto Loop = Outline(), OtherLoop = Other.Outline();
        if (!FBox2D(Loop).Intersect(FBox2D(OtherLoop))) return false;
        for (int32 I = 1; I < Loop.Num(); ++I)
            if (Other.Crosses(Loop[I-1],Loop[I])) return true;
        for (int32 I = 1; I < OtherLoop.Num(); ++I)
            if (Crosses(OtherLoop[I-1],OtherLoop[I])) return true;
        return Contains(Other.Point(.5,.5)) || Other.Contains(Point(.5,.5));
    }
    const auto TwiceDelta = (Point(.5,.5) - Other.Point(.5,.5))*2;
    for (const auto Axis : {U, V, Other.U, Other.V})
    {
        const auto N = Axis.GetSafeNormal();
        const double Span = FMath::Abs(U ^ N) + FMath::Abs(V ^ N) +
            FMath::Abs(Other.U ^ N) + FMath::Abs(Other.V ^ N);
        if (FMath::Abs(TwiceDelta ^ N) >= Span - 1.e-8) return false;
    }
    return true;
}

bool FJumpFootprint::Intersects(const FRectangle& Box) const
{
    if (!Rows.IsEmpty())
    {
        const auto Loop = Outline();
        if (!FBox2D(Loop).Intersect(Box.Bounds())) return false;
        if (Contains(Box.Center)) return true;
        FRectangle Interior = Box;
        Interior.Half -= FVector2D(1.e-6,1.e-6);
        for (int32 I = 1; I < Loop.Num(); ++I)
        {
            double Near, Far;
            if (Interior.Clip(Loop[I-1], Loop[I]-Loop[I-1], Near, Far) && Near < 1 && Far > 0) return true;
        }
        return false;
    }
    const auto X = Box.Forward*Box.Half.X, Y = Box.Side()*Box.Half.Y;
    return Intersects(FJumpFootprint{Box.Center-X-Y, X*2, Y*2});
}

bool FJumpFootprint::Intersects(const FShape& Shape) const
{
    if (!Shape.Boxes.IsEmpty())
        return Shape.Boxes.ContainsByPredicate([&](const auto& Box) { return Intersects(Box); });
    const auto P = Shape.Bounds.GetCenter();
    if (Contains(P)) return true;
    const auto Loop = Outline();
    for (int32 I = 1; I < Loop.Num(); ++I)
        if (FVector2D::Distance(P, FMath::ClosestPointOnSegment2D(P, Loop[I-1], Loop[I])) < DotRadius)
            return true;
    return false;
}

bool FJumpFootprint::Crosses(FVector2D A, FVector2D B) const
{
    if (!Rows.IsEmpty())
    {
        // Clip the line against each trapezoid. A bend in a divider can
        // produce a non-convex outline, so a single bounding box won't do.
        const double Sign = (U ^ V) < 0 ? -1. : 1.;
        for (int32 I = 1; I < Rows.Num(); ++I)
        {
            const auto L = Rows[I-1], R = Rows[I];
            const FVector2D Quad[] = {Origin+U*L.X+V*L.Y, Origin+U*R.X+V*R.Y,
                Origin+U*R.X+V*R.Z, Origin+U*L.X+V*L.Z};
            double Near = 0, Far = 1;
            for (int32 K = 0; K < 4; ++K)
            {
                const auto Edge = (Quad[(K+1)%4]-Quad[K]).GetSafeNormal()*Sign;
                const double Margin = (K == 1 && I < Rows.Num()-1) || (K == 3 && I > 1) ? 0. : .00001;
                const double Offset = (Edge ^ (A-Quad[K]))-Margin;
                const double Speed = Edge ^ (B-A);
                if (FMath::Abs(Speed) < 1.e-10)
                {
                    if (Offset < 0) { Far = -1.; break; }
                }
                else if (Speed > 0) Near = FMath::Max(Near, -Offset/Speed);
                else Far = FMath::Min(Far, -Offset/Speed);
            }
            if (Near < Far) return true;
        }
        return false;
    }
    const auto P = Coordinates(A);
    const FRectangle Unit{{.5,.5}, {1,0}, {.5-.01/U.Size(), .5-.01/V.Size()}};
    double Near, Far;
    return Unit.Clip(P, Coordinates(B)-P, Near, Far) && Near < 1 && Far > 0;
}

double FJumpSurface::HeightAt(double U, FVector* Normal) const
{
    const double Span = Chords.Last().X - Chords[0].X;
    const double X = Chords[0].X + Span * FMath::Clamp(U, 0., 1.);
    const int32 I = FMath::Clamp(Algo::LowerBoundBy(Chords, X, [](FVector2D P) { return P.X; }), 1, Chords.Num()-1);
    const auto A = Chords[I-1], Edge = Chords[I]-A;
    const double Slope = Edge.Y / Edge.X;
    if (Normal)
    {
        const auto Gradient = FVector2D(Area.V.Y, -Area.V.X) * (Span * Slope / (Area.U ^ Area.V));
        *Normal = FVector(-Gradient, 1).GetSafeNormal();
    }
    return A.Y + Slope*(X-A.X);
}

FVector FJumpSurface::Vertex(int32 Sample, double V) const
{
    const double U = (Chords[Sample].X-Chords[0].X)/(Chords.Last().X-Chords[0].X);
    return FVector(Area.Point(U,V), Chords[Sample].Y);
}

TOptional<double> FJumpGeometry::HeightAt(FVector2D P, FVector* Normal) const
{
    for (const auto& S : Surfaces)
        if (S.Area.Contains(P)) return S.HeightAt(S.Area.Coordinates(P).X, Normal);
    return {};
}

bool FJumpGeometry::Contains(FVector2D P) const
{
    return Footprints.ContainsByPredicate([&](const auto& Area) { return Area.Contains(P); });
}

bool FJumpGeometry::Hits(const FRectangle& Body) const
{
    return Surfaces.ContainsByPredicate([&](const auto& S) { return S.Area.Intersects(Body); });
}

bool FJumpGeometry::Hits(const FShape& Barrier) const
{
    return Surfaces.ContainsByPredicate([&](const auto& S) { return S.Area.Intersects(Barrier); });
}
