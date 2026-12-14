#include "JumpGeometry.h"
#include "ProceduralMeshComponent.h"

using namespace CarpetRail;

bool FJumpGeometry::CanDraw(const FJumpProfile& P)
{
    for (double Length : {P.TakeoffLength, P.TakeoffHeight, P.Gap, P.LandingHeight, P.LandingLength})
        if (!(Length >= 1 && Length <= 100000)) return false;
    for (double Angle : {P.BackDegrees, P.FrontDegrees, P.LipDegrees})
        if (!(Angle >= 1 && Angle <= 85)) return false;
    return true;
}

FString FJumpGeometry::ProfileError(const FCarpetJump& J)
{
    const auto& P = J.Profile;
    if (!CanDraw(P) || !(J.Width >= 1 && J.Width <= 100000))
        return TEXT("Use lengths from 1 cm to 1 km and angles from 1° to 85°.");
    for (double Curve : {P.Curvature, P.LandingCurvature})
        if (!(Curve >= 0 && Curve <= 1)) return TEXT("Curvature must be 0–100%.");
    if (P.BackRun() + P.FrontRun() >= P.Gap) return TEXT("Slopes intersect. Increase gap or steepen the inside faces.");
    return {};
}

FJumpGeometry::FJumpGeometry(const FCarpetJump& J)
{
    const auto& P = J.Profile;
    auto Box = [&](double A, double B) {
        return FRectangle{J.World({(A+B)*.5, 0}), FVector2D(1,0).GetRotated(J.Yaw), {(B-A)*.5, J.Width*.5}};
    };
    const double Back = P.BackRun(), Front = P.Gap - P.FrontRun();
    Ramps[0] = Box(-P.TakeoffLength, Back);
    Ramps[1] = Box(Front, P.Gap + P.LandingLength);
    Footprint = Box(-P.TakeoffLength, P.Gap + P.LandingLength);

    // Monotone Bezier controls keep the toe horizontal and the lip tangent
    // exact, even for a short, steep face. Curvature changes the toe handle.
    const double Slope = FMath::Tan(FMath::DegreesToRadians(P.LipDegrees));
    const double Reach = FMath::Min(P.TakeoffLength * .4, .8 * P.TakeoffHeight / Slope);
    const FVector2D A(-P.TakeoffLength, 0), B(A.X * (.9 - .45 * P.Curvature), 0);
    const FVector2D C(-Reach, P.TakeoffHeight - Reach * Slope), D(0, P.TakeoffHeight);
    constexpr int32 Steps = 48;
    for (int32 I = 0; I <= Steps; ++I)
    {
        const double T = double(I)/Steps, U = 1-T;
        Sections[0].Add(A*(U*U*U) + B*(3*T*U*U) + C*(3*T*T*U) + D*(T*T*T));
    }
    // Collision follows chords, not the analytic derivative. Put the last
    // facet on the requested tangent, within the previous sample's bounds.
    auto& LipStart = Sections[0][Steps-1];
    const double LipRun = FMath::Min(-LipStart.X, (P.TakeoffHeight-LipStart.Y)/Slope);
    LipStart = {-LipRun, P.TakeoffHeight - LipRun*Slope};

    // The inside slopes are specified by their average angle. Round the
    // bottom into the carpet without moving either peak or toe.
    for (int32 I = 1; I <= 16; ++I)
    {
        const double T = double(I)/16;
        Sections[0].Emplace(Back*T, P.TakeoffHeight*(1-T)*(1-T)*(1+T));
        const double U = 1-T;
        Sections[1].Emplace(P.Gap - U*P.FrontRun(), P.LandingHeight*T*T*(1+U));
    }
    Sections[1].Insert(FVector2D(Front, 0), 0);
    for (int32 I = 1; I <= Steps; ++I)
    {
        const double T = double(I)/Steps;
        Sections[1].Emplace(P.Gap + T*P.LandingLength,
            P.LandingHeight * FMath::Pow(1-T, 1.25 + 1.5*P.LandingCurvature));
    }
}

bool FJumpGeometry::Hits(const FRectangle& Body) const
{
    return Ramps[0].Intersects(Body) || Ramps[1].Intersects(Body);
}

bool FJumpGeometry::Hits(const FShape& Barrier) const
{
    return Barrier.Hits(Ramps[0]) || Barrier.Hits(Ramps[1]);
}

void FJumpGeometry::AppendMesh(UProceduralMeshComponent& Mesh, int32 Index, const FCarpetJump& J) const
{
    TArray<FVector> Vertices, Normals;
    TArray<int32> Triangles;
    TArray<FVector2D> UV;
    auto Vertex = [&](FVector2D Point, double Side) {
        return FVector(J.World({Point.X, Side * J.Width * .5}), Point.Y);
    };
    auto Face = [&](FVector A, FVector B, FVector C) {
        // Unreal front faces wind clockwise. Skip the zero-area end triangles.
        const FVector N = ((C-A) ^ (B-A)).GetSafeNormal();
        if (N.IsZero()) return;
        for (FVector P : {A, B, C})
        {
            Triangles.Add(Vertices.Add(P));
            Normals.Add(N);
            UV.Add(FVector2D(P)/100.);
        }
    };
    for (const auto& Strip : Sections)
    {
        for (int32 I = 1; I < Strip.Num(); ++I)
        {
            const auto A = Strip[I-1], B = Strip[I];
            Face(Vertex(A,-1), Vertex(A,1), Vertex(B,1));
            Face(Vertex(A,-1), Vertex(B,1), Vertex(B,-1));
            for (double Side : {-1., 1.})
            {
                const auto L = Side < 0 ? A : B, R = Side < 0 ? B : A;
                const auto BottomL = Vertex({L.X,0}, Side), BottomR = Vertex({R.X,0}, Side);
                Face(BottomL, Vertex(L,Side), Vertex(R,Side));
                Face(BottomL, Vertex(R,Side), BottomR);
            }
        }
        const auto A = Strip[0], B = Strip.Last();
        Face(Vertex(A,-1), Vertex(B,1), Vertex(A,1));
        Face(Vertex(A,-1), Vertex(B,-1), Vertex(B,1));
    }
    Mesh.CreateMeshSection(Index, Vertices, Triangles, Normals, UV, {}, {}, true);
}

namespace
{
    bool OnCarpet(const FRectangle& Box, FVector2D Room)
    {
        const auto Extent = Box.Center.GetAbs() + Box.Bounds().GetExtent();
        return Extent.X <= Room.X*.5 && Extent.Y <= Room.Y*.5;
    }

    bool WithinLane(const FRectangle& Box, const FCarpetGeometry& Lane, bool bClosed)
    {
        if (!Lane.InLane(Box.Center, bClosed)) return false;
        // An edge through the interior also catches bends between the corners.
        auto Crosses = [&](FVector2D A, FVector2D B) {
            double Near, Far;
            return Box.Clip(A, B-A, Near, Far) && Near < 1 && Far > 0;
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
    TArray<TOptional<FRectangle>> Previous;
    Previous.SetNum(L.Jumps.Num());
    for (int32 I = 0; I < L.Jumps.Num(); ++I)
    {
        const auto& J = L.Jumps[I];
        auto Flag = [&](const FString& Why) {
            Invalid.Add(I);
            if (Problem.IsEmpty()) Problem = Why;
        };
        const FString Error = FJumpGeometry::ProfileError(J);
        if (!Error.IsEmpty()) { Flag(Error); continue; }
        const FJumpGeometry G(J);
        if (!OnCarpet(G.Footprint, L.Room)) Flag(TEXT("Jump extends outside the carpet."));
        for (int32 K = 0; K < I; ++K)
        {
            if (Previous[K] && G.Footprint.Intersects(*Previous[K]))
            {
                Invalid.Add(K);
                Flag(TEXT("Jumps overlap."));
            }
        }
        Previous[I] = G.Footprint;
        for (int32 K = 0; K < L.Barriers.Num(); ++K)
        {
            const FShape Shape(L.Barriers[K]);
            if (G.Hits(Shape))
            {
                Barriers.Add(K);
                Flag(L.Barriers[K].IsDot() ? TEXT("Ramp intersects a dot.") : TEXT("Ramp intersects a rail."));
            }
        }
        if (L.Sketch.bHasStart && G.Hits(Buggy(L.Sketch))) bStartBlocked = true;
        auto Inset = G.Footprint;
        Inset.Half -= FVector2D(.01,.01);
        if (Lane.Paths[1].Points.Num() >= 2 && !WithinLane(Inset, Lane, L.Sketch.bClosed))
            Warning = TEXT("Jump extends beyond the drawn lane.");
    }
}

FString FJumpValidation::ApproachError(const FCarpetLayout& L, int32 Index)
{
    if (!L.Jumps.IsValidIndex(Index) || !L.Jumps[Index].Approach.bSet) return TEXT("Set an approach first.");
    return PoseError(L, L.Jumps[Index].Spawn());
}

bool FJumpValidation::InsideLane(const FRectangle& Box, const FCarpetGeometry& Lane, bool bClosed)
{
    return WithinLane(Box, Lane, bClosed);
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
    for (const auto& J : L.Jumps)
        if (FJumpGeometry(J).Hits(Body)) return TEXT("Approach intersects a ramp.");
    return {};
}
