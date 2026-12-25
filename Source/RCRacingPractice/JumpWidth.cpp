#include "JumpGeometry.h"

namespace
{
    // Measure the clear run from each nominal edge to the near face of a
    // divider. Use the same finite, padded boxes as blocking collision. Only
    // neighboring rails can widen a jump, never a rail across another lane.
    struct FSideFit
    {
        FVector2D Room;
        TArray<CarpetRail::FRectangle> Rails;

        FSideFit(TConstArrayView<FCarpetBarrier> Pieces, FVector2D Size) : Room(Size)
        {
            for (const auto& B : Pieces)
            {
                if (B.IsMounted() || B.IsDot()) continue;
                const auto Points = B.Points();
                for (int32 I = 1; I < Points.Num(); ++I) Rails.Add(CarpetRail::Segment(Points[I-1],Points[I]));
            }
        }

        TArray<FVector> Measure(const FJumpFootprint& Area, bool bInside = true, double DeckEnd = 1.) const
        {
            const auto Axis = Area.U.GetSafeNormal(), Across = Area.V.GetSafeNormal();
            const double Length = Area.U.Size(), Span = Area.V.Size();
            const double Reach = FMath::Min(Span*.75, 3.*CmPerFoot);
            const CarpetRail::FRectangle Search{Area.Point(.5,.5),Axis,{Length*.5,Span*.5+Reach}};
            TArray<CarpetRail::FRectangle> Candidates;
            TArray<double> Stations = {0.,1.};
            if (DeckEnd < 1.) Stations.Add(DeckEnd);
            for (const auto& Box : Rails)
            {
                if (!Search.Intersects(Box)) continue;
                // A ray through the extreme vertex can miss both incident
                // faces by roundoff. Expand the clip test by 0.01 mm while
                // keeping stations at the real box corners.
                auto& ClipBox = Candidates.Add_GetRef(Box);
                ClipBox.Half += FVector2D(.001,.001);
                // Between projected box corners each face is a straight
                // line. The nearest of those lines bounds a safe chord.
                const auto X = Box.Forward*Box.Half.X, Y = Box.Side()*Box.Half.Y;
                for (auto P : {Box.Center-X-Y,Box.Center-X+Y,Box.Center+X-Y,Box.Center+X+Y})
                {
                    const double Station = ((P-Area.Origin) | Axis) / Length;
                    if (Station > 0. && Station < 1.) Stations.Add(Station);
                }
            }
            Stations.Sort();
            const CarpetRail::FRectangle Floor{{0,0},{1,0},Room*.5};
            auto Gap = [&](double Station, double Side) {
                // Past the end of the original deck only the extension is
                // being shaped. A rounded outside corner can cut back into
                // it, but must never cut into the editable deck itself.
                const double Inset = Station > DeckEnd ? .5 : 0.;
                const auto P = Area.Point(Station, Side+Inset);
                const auto Direction = Across * (Side == 0 ? -1. : 1.);
                double Closest = DBL_MAX, Near, Far;
                if (Floor.Clip(P,Direction,Near,Far)) Closest = Far;
                for (const auto& Box : Candidates)
                    if (Box.Clip(P,Direction,Near,Far) && Far >= 0.) Closest = FMath::Min(Closest,Near);
                const double Distance = FMath::Max(0., Closest)/Span-Inset;
                return Distance*Span > Reach ? 0. : Distance;
            };

            TArray<FVector> Result;
            for (const double X : Stations)
            {
                if (!Result.IsEmpty() && X-Result.Last().X < 1.e-8) continue;
                Result.Emplace(X,-Gap(X,0),1.+(bInside ? Gap(X,1) : 0.));
            }
            // Keep both endpoints of a straight face, dropping all the
            // redundant samples at joints between collinear catalog rails.
            for (int32 I = Result.Num()-2; I > 0; --I)
            {
                const auto A = Result[I-1], B = Result[I], C = Result[I+1];
                if (B.Equals(FMath::Lerp(A,C,(B.X-A.X)/(C.X-A.X)),1.e-8)) Result.RemoveAt(I);
            }
            return Result;
        }
    };
}

void FJumpGeometry::FitToRails(FCarpetJump& J, TConstArrayView<FCarpetBarrier> Rails, FVector2D Room)
{
    J.FittedSides.Reset();
    if (!J.bFillLane || !CanDraw(J)) return;
    const FJumpGeometry Base(J);
    const FSideFit Fit(Rails, Room);
    if (J.Type != ECarpetJumpType::CornerTabletop)
    {
        for (const auto& S : Base.Surfaces)
            J.FittedSides.AddDefaulted_GetRef().Rows = Fit.Measure(S.Area);
        return;
    }

    // The outside of a square turn joins two orthogonal rails. Carry the
    // entry and exit widths into the deck, including the bend at the corner.
    const auto& C = J.Corner;
    if (C.TurnDegrees != 90 || C.EntryWidth != C.DeckWidth || C.ExitWidth > C.DeckLength) return;
    J.FittedSides.SetNum(3);
    auto& Entry = J.FittedSides[0].Rows;
    auto& Corner = J.FittedSides[1].Rows;
    auto& Exit = J.FittedSides[2].Rows;
    // A divider ending at the toe continues up the ramp. Carry its far
    // face through the whole entry and the deck, then start the exit there.
    // A divider running alongside the ramp instead must stay clear of it.
    const auto& Ramp = Base.Surfaces[0].Area;
    const auto Forward = Ramp.U.GetSafeNormal(), Across = Ramp.V.GetSafeNormal();
    double Extension = 0.;
    for (const auto& Box : Fit.Rails)
    {
        if (FMath::Abs(Box.Forward ^ Forward) > .001) continue;
        const auto Delta = Box.Center - Ramp.Point(0,1);
        const double Gap = -(Delta | Forward) - Box.Half.X;
        const double Extra = (Delta | Across) + Box.Half.Y;
        if (CarpetRail::Connected(FMath::Abs(Gap)) && Extra > 0 && Extra <= FMath::Min(C.EntryWidth*.75,3.*CmPerFoot) &&
            (!Extension || Extra < Extension)) Extension = Extra;
    }
    const double Limit = 1. + Extension/C.EntryWidth;
    Entry = Fit.Measure(Base.Surfaces[0].Area, false);
    for (auto& Row : Entry) Row.Z = Limit;
    auto Out = Base.Surfaces[2].Area;
    Out.Origin += Across*Extension;
    Exit = Fit.Measure(Out);
    // The exit is centered on the nominal deck. If the builder lengthens
    // it, keep the mouth flush with both ends without changing the nominal
    // exit width or dropping the fit on the entry side of the corner.
    const double Shoulder = .5*(C.DeckLength-C.ExitWidth)/C.ExitWidth;
    Exit[0].Y = FMath::Min(Exit[0].Y, -Shoulder);
    Exit[0].Z = 1. + Shoulder;
    // Bridge to the near face of the exit divider. At a skewed end cap,
    // the first ray can touch the far corner and leave a pointed spur.
    if (Exit.Num() > 2 && Exit[1].Z > Exit[2].Z && (Exit[2].X-Exit[1].X)*C.ExitLength < CarpetRail::Width)
        Exit[1].Z = FMath::Lerp(Exit[0].Z,Exit[2].Z,Exit[1].X/Exit[2].X);
    auto Deck = Base.Surfaces[1].Area;
    const double Scale = J.DeckLengthScale();
    Deck.U *= Scale;
    Corner = Fit.Measure(Deck,false,1./Scale);
    for (auto& Row : Corner) Row.Z = Limit;
    Corner[0].Y = Entry.Last().Y;
}
