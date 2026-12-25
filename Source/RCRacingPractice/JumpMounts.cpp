#include "JumpGeometry.h"

namespace
{
    bool Supported(const FJumpGeometry& Geometry, CarpetRail::FRectangle Box)
    {
        if (!Geometry.HeightAt(Box.Center)) return false;
        // A convex piece can straddle a seam. Only an exposed edge through
        // its interior means part of it is over air.
        Box.Half -= FVector2D(1.e-5, 1.e-5);
        for (const auto& Edge : Geometry.Edges)
        {
            if (Box.IntersectsSegment(FVector2D(Edge.A),FVector2D(Edge.B))) return false;
        }
        return true;
    }

    double Heading(const FJumpFootprint& Area)
    {
        return FVector(Area.U, 0).Rotation().Yaw;
    }

    // Use the same physical chords to measure and build a mounted rail.
    TArray<double, TInlineAllocator<64>> RailCuts(const TArray<FJumpSurface>& Surfaces, FVector2D A, FVector2D B)
    {
        TArray<double, TInlineAllocator<64>> Cuts = {0.,1.};
        for (const auto& S : Surfaces)
        {
            const auto From = S.Area.Coordinates(A), Delta = S.Area.Coordinates(B) - From;
            auto Cut = [&](double Start, double Span, double Coordinate) {
                if (FMath::Abs(Span) < 1.e-8) return;
                const double T = (Coordinate-Start)/Span;
                if (T > 0 && T < 1 && S.Area.Contains(FMath::Lerp(A,B,T))) Cuts.Add(T);
            };
            Cut(From.Y, Delta.Y, 0);
            Cut(From.Y, Delta.Y, 1);
            for (const auto& P : S.Chords)
                Cut(From.X, Delta.X, (P.X-S.Chords[0].X)/(S.Chords.Last().X-S.Chords[0].X));
        }
        Cuts.Sort();
        return Cuts;
    }

    FVector2D AlongSurface(const FJumpGeometry& Geometry, FVector2D Start, FVector2D Step)
    {
        // Step is the flat catalog chord. Spend its length along the slope,
        // keeping the requested plan heading through every change of grade.
        double Remaining = Step.Size();
        double Previous = 0.;
        for (double T : RailCuts(Geometry.Surfaces, Start, Start + Step))
        {
            if (T <= Previous) continue;
            FVector Normal;
            const auto Mid = Start + Step*((Previous+T)*.5);
            if (!Geometry.HeightAt(Mid, &Normal)) break;
            const double Rise = (Step | FVector2D(Normal)) / Normal.Z;
            const double Length = FVector(Step,Rise).Size();
            if (Remaining <= (T-Previous)*Length)
                return Start + Step*(Previous + Remaining/Length);
            Remaining -= (T-Previous)*Length;
            Previous = T;
        }
        // Keep unsupported ends outside the footprint so validation rejects them.
        return Start + Step;
    }

    // At a convex seam the feet of two rail boxes meet but their upper
    // edges fan apart. Extend the two ends to the bisector of the joint.
    void CloseTopSeam(FTransform& A, FTransform& B)
    {
        const FVector Along = A.GetUnitAxis(EAxis::X)+B.GetUnitAxis(EAxis::X);
        const FVector Change = B.GetUnitAxis(EAxis::Z)-A.GetUnitAxis(EAxis::Z);
        const double Extra = CarpetRail::Width*(Change | Along)/Along.SizeSquared();
        if (Extra <= 0) return;
        auto Extend = [Extra](FTransform& Box, double Sign) {
            Box.AddToTranslation(Box.GetUnitAxis(EAxis::X)*(Sign*Extra*.5));
            Box.SetScale3D(Box.GetScale3D()+FVector(Extra/100.,0,0));
        };
        Extend(A,1.);
        Extend(B,-1.);
    }
}

bool FJumpGeometry::SupportsRail(FVector2D A, FVector2D B) const
{
    const auto Delta = B-A;
    return Delta.Size() >= 1 && Supported(*this, {(A+B)*.5, Delta.GetSafeNormal(), {Delta.Size()*.5, CarpetRail::Width*.5}});
}

bool FJumpGeometry::Supports(const CarpetRail::FShape& Shape) const
{
    if (Shape.Boxes.IsEmpty())
    {
        const auto P = Shape.Bounds.GetCenter();
        if (!HeightAt(P)) return false;
        for (const auto& Edge : Edges)
            if (FVector2D::Distance(P, FMath::ClosestPointOnSegment2D(P,FVector2D(Edge.A),FVector2D(Edge.B))) < CarpetRail::DotRadius-1.e-5)
                return false;
    }
    for (auto Box : Shape.Boxes)
    {
        // The 1 mm cap seals adjacent instances, outside the catalog length.
        Box.Half.X -= CarpetRail::EndPadding;
        if (!Supported(*this, Box)) return false;
    }
    return true;
}

bool FJumpGeometry::Mount(FCarpetBarrier& B, FGuid Id) const
{
    for (int32 I = 0; I < Surfaces.Num(); ++I)
    {
        const auto& Area = Surfaces[I].Area;
        if (!Area.Contains(B.Position)) continue;
        const bool bLeft = (Area.U ^ Area.V) < 0;
        auto& M = B.Mount;
        M.JumpId = Id;
        M.Surface = I;
        M.UV = Area.Coordinates(B.Position).ClampAxes(0.,1.);
        M.RelativeYaw = (bLeft ? -1 : 1)*FRotator::NormalizeAxis(B.Yaw - Heading(Area));
        M.bMirror = B.bMirror != bLeft;
        Resolve(B);
        return true;
    }
    return false;
}

void FJumpGeometry::Resolve(FCarpetBarrier& B) const
{
    const auto& M = B.Mount;
    auto& Projected = B.Mount.ProjectedRail;
    Projected.Reset();
    if (!Surfaces.IsValidIndex(M.Surface)) return;
    const auto& Area = Surfaces[M.Surface].Area;
    const bool bLeft = (Area.U ^ Area.V) < 0;
    B.Position = Area.Point(M.UV.X, M.UV.Y);
    B.Yaw = FRotator::NormalizeAxis(Heading(Area) + (bLeft ? -1 : 1)*M.RelativeYaw);
    B.bMirror = bLeft != M.bMirror;
    if (B.IsDot()) return;
    // Straight pieces pivot about their middle. Bends pivot about the first end.
    const auto Flat = B.Points();
    if (!B.IsBend())
    {
        for (const auto& End : Flat) Projected.Add(AlongSurface(*this, B.Position, End - B.Position));
        return;
    }
    Projected.Add(B.Position);
    const auto HeadingXY = FVector2D(1,0).GetRotated(B.Yaw);
    for (int32 I = 1; I < Flat.Num(); ++I)
    {
        // Measure the bend angle in the tangent plane. Rotating each chord
        // in XY would keep its length but distort the radius on a slope.
        FVector Normal = FVector::UpVector;
        HeightAt(Projected.Last(), &Normal);
        const auto Along = FVector(HeadingXY,-(HeadingXY | FVector2D(Normal))/Normal.Z).GetSafeNormal();
        const auto Local = (Flat[I] - Flat[I-1]).GetRotated(-B.Yaw);
        const auto Direction = FVector2D(Along*Local.X + (Normal ^ Along)*Local.Y).GetSafeNormal();
        Projected.Add(AlongSurface(*this, Projected.Last(), Direction * Local.Size()));
    }
}

void FJumpGeometry::Attach(FCarpetBarrier& Piece, const TArray<FCarpetJump>& Jumps)
{
    Piece.Mount = {};
    for (const auto& J : Jumps)
        if (FJumpGeometry(J).Mount(Piece, J.Id)) return;
}

void FJumpGeometry::ResolveMounts(FCarpetLayout& Layout)
{
    for (const auto& Jump : Layout.Jumps)
    {
        TOptional<FJumpGeometry> Geometry;
        for (auto& Piece : Layout.Barriers)
        {
            if (Piece.Mount.JumpId != Jump.Id) continue;
            if (!Geometry) Geometry.Emplace(Jump);
            Geometry->Resolve(Piece);
        }
    }
}

FTransform FJumpGeometry::DotTransform(FVector2D P) const
{
    FVector Normal = FVector::UpVector;
    const double Z = HeightAt(P, &Normal).Get(0.);
    return FTransform(FRotationMatrix::MakeFromZ(Normal).ToQuat(), FVector(P,Z) + Normal*CarpetRail::DotHeight*.5,
        FVector(CarpetRail::DotRadius*2, CarpetRail::DotRadius*2, CarpetRail::DotHeight)/100.);
}

void FJumpGeometry::AppendRail(FVector2D A, FVector2D B, TArray<FTransform>& Instances) const
{
    // Split at actual mesh chords and deck seams. The visible instance is
    // also the collision body, including the pitch and roll of each chord.
    const auto Cuts = RailCuts(Surfaces, A, B);
    auto Point = [&](double T) {
        const auto P = FMath::Lerp(A, B, T);
        return FVector(P, HeightAt(P).Get(0.));
    };
    FVector Start = Point(0);
    const int32 First = Instances.Num();
    for (int32 I = 1; I < Cuts.Num(); ++I)
    {
        const auto End = Point(Cuts[I]);
        const auto Delta = End-Start;
        if (Delta.Size() < 1.e-4) continue;
        const auto Mid = (Start+End)*.5;
        FVector Normal = FVector::UpVector;
        HeightAt(FVector2D(Mid), &Normal);
        Instances.Emplace(FRotationMatrix::MakeFromXZ(Delta, Normal).ToQuat(), Mid + Normal*CarpetRail::Width*.5,
            FVector(Delta.Size()+2*CarpetRail::EndPadding, CarpetRail::Width, CarpetRail::Width)/100.);
        if (Instances.Num() > First+1) CloseTopSeam(Instances.Last(1), Instances.Last());
        Start = End;
    }
}
