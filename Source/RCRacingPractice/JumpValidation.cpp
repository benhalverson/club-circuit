#include "JumpGeometry.h"

using namespace CarpetRail;

namespace
{
    bool OnCarpet(const FRectangle& Box, FVector2D Room)
    {
        const auto Extent = Box.Center.GetAbs() + Box.Bounds().GetExtent();
        return Extent.X <= Room.X*.5 && Extent.Y <= Room.Y*.5;
    }

    bool WithinLane(const FJumpFootprint& Box, const FCarpetGeometry& Lane, bool bClosed)
    {
        if (!Lane.InLane(Box.Point(.5,.5), bClosed)) return false;
        // An edge through the interior also catches bends between the corners.
        auto Crosses = [&](FVector2D A, FVector2D B) {
            return Box.Crosses(A, B);
        };
        for (int32 Side : {1,2})
        {
            const auto& Path = Lane.Paths[Side].Points;
            for (int32 I = 1; I < Path.Num(); ++I)
                if (Crosses(Path[I-1], Path[I])) return false;
        }
        const auto& L = Lane.Paths[1].Points;
        const auto& R = Lane.Paths[2].Points;
        return bClosed || !(Crosses(L[0],R[0]) || Crosses(L.Last(),R.Last()));
    }
}

void FJumpValidation::Validate(const FCarpetLayout& L, const FCarpetGeometry& Lane)
{
    *this = FJumpValidation();
    TArray<TOptional<FJumpGeometry>> Previous;
    Previous.SetNum(L.Jumps.Num());
    TArray<FShape> Shapes;
    Shapes.Reserve(L.Barriers.Num());
    for (const auto& B : L.Barriers) Shapes.Emplace(B);

    for (int32 I = 0; I < L.Jumps.Num(); ++I)
    {
        const auto& J = L.Jumps[I];
        auto Flag = [&](const FString& Why) {
            Invalid.Add(I);
            if (Problem.IsEmpty()) Problem = Why;
        };
        const FString Error = FJumpGeometry::ProfileError(J);
        if (!Error.IsEmpty()) { Flag(Error); continue; }
        const auto& G = Previous[I].Emplace(J);
        for (const auto& Area : G.Footprints)
        {
            for (auto P : Area.Outline())
                if ((P.GetAbs()-L.Room*.5).GetMax() > 1.e-6) Flag(TEXT("Jump extends outside the carpet."));
            for (int32 K = 0; K < I; ++K)
            {
                if (Previous[K] && Previous[K]->Footprints.ContainsByPredicate(
                    [&](const FJumpFootprint& Other) { return Area.Intersects(Other); }))
                {
                    Invalid.Add(K);
                    Flag(TEXT("Jumps overlap."));
                }
            }
            if (Lane.Paths[1].Points.Num() >= 2 && !WithinLane(Area, Lane, L.Sketch.bClosed))
                Warning = TEXT("Jump extends beyond the drawn lane.");
        }
        for (int32 K = 0; K < L.Barriers.Num(); ++K)
        {
            const auto& Piece = L.Barriers[K];
            const auto& Shape = Shapes[K];
            if (Piece.Mount.JumpId == J.Id)
            {
                if (!G.Supports(Shape))
                {
                    Barriers.Add(K);
                    Flag(TEXT("Keep the entire marker or rail on its jump."));
                }
                if (!G.InsideRail.IsEmpty() && Shape.Hits(Segment(G.InsideRail[0],G.InsideRail.Last())))
                {
                    Barriers.Add(K);
                    Flag(TEXT("Move the marker or rail clear of the inside rail."));
                }
                for (int32 Other = 0; Other < L.Barriers.Num(); ++Other)
                {
                    if (Other == K || !Shape.Bounds.Intersect(Shapes[Other].Bounds)) continue;
                    if (Conflicts(Piece, L.Barriers[Other]))
                    {
                        Barriers.Add(K);
                        Barriers.Add(Other);
                        Flag(TEXT("A mounted rail or marker overlaps another barrier."));
                    }
                }
            }
            else if (G.Hits(Shape))
            {
                Barriers.Add(K);
                Flag(Piece.IsDot() ? TEXT("Ramp intersects a dot.") : TEXT("Ramp intersects a rail."));
            }
        }
        if (L.Sketch.bHasStart && G.Hits(Buggy(L.Sketch))) bStartBlocked = true;
    }
}

FString FJumpValidation::ApproachError(const FCarpetLayout& L, int32 Index)
{
    if (!L.Jumps.IsValidIndex(Index) || !L.Jumps[Index].Approach.bSet) return TEXT("Set an approach first.");
    return PoseError(L, L.Jumps[Index].Spawn());
}

bool FJumpValidation::InsideLane(const FRectangle& Box, const FCarpetGeometry& Lane, bool bClosed)
{
    const auto X = Box.Forward*Box.Half.X, Y = Box.Side()*Box.Half.Y;
    return WithinLane({Box.Center-X-Y, X*2, Y*2}, Lane, bClosed);
}

TOptional<double> FJumpValidation::StartHeight(const FCarpetLayout& L, const FCarpetSketch& Pose)
{
    const auto Body = Buggy(Pose);
    double Height = 0;
    for (const auto& J : L.Jumps)
    {
        const FJumpGeometry G(J);
        if (!G.Hits(Body)) continue;
        // A jump approach may start on a level tabletop. The whole car,
        // including both axles, must fit without straddling a slope or rail.
        if (J.Type != ECarpetJumpType::CornerTabletop || G.Surfaces.Num() != 3) return {};
        if (!G.InsideRail.IsEmpty() && Segment(G.InsideRail[0],G.InsideRail.Last()).Intersects(Body)) return {};
        const auto& Deck = G.Surfaces[1].Area;
        if (!Deck.Contains(Body.Center)) return {};
        const auto Edges = Deck.Outline();
        for (int32 K = 1; K < Edges.Num(); ++K)
        {
            double Near, Far;
            if (Body.Clip(Edges[K-1],Edges[K]-Edges[K-1],Near,Far) && Near < 1 && Far > 0) return {};
        }
        Height = J.Corner.Height;
    }
    return Height;
}

FString FJumpValidation::PoseError(const FCarpetLayout& L, const FCarpetSketch& Pose)
{
    const auto Body = Buggy(Pose);
    if (!OnCarpet(Body, L.Room)) return TEXT("Approach crosses the perimeter.");
    for (const auto& B : L.Barriers)
    {
        const FShape Shape(B);
        if (!Shape.Inside(L.Room)) return TEXT("Barrier outside the carpet.");
        if (Shape.Hits(Body)) return TEXT("Approach intersects a rail or dot.");
    }
    if (!StartHeight(L,Pose)) return TEXT("Approach intersects a ramp or the edge of a deck.");
    return {};
}
