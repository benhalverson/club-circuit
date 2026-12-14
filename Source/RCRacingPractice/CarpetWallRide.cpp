#include "CarpetWallRide.h"
#include "ProceduralMeshComponent.h"

namespace CarpetWallRide
{
    // The flat lane extends all the way to the left edge of the carpet.
    // Outside it the wall rises across one lane, with rounded entry and exit.
    constexpr double Rise = 3.25 * CmPerFoot;
    constexpr double BackRadius = 8 * CmPerFoot;
    constexpr double FrontRadius = 5 * CmPerFoot;

    bool Contains(FVector2D P, FVector2D HalfRoom, double Width)
    {
        if (Width <= 0 || P.X < -HalfRoom.X-Width) return false;
        // The photo spline stops short of the wall. The uninterrupted
        // apron from the edge to the left straight also carries both arcs.
        if (P.X >= -HalfRoom.X)
            return P.X <= -HalfRoom.X+4.1*CmPerFoot && FMath::Abs(P.Y)<=HalfRoom.Y;
        // Same quarter ellipses as the rendered bank lip.
        const double T = (-HalfRoom.X-P.X)/Width;
        const double Offset = 1.-FMath::Sqrt(FMath::Max(0.,1.-T*T));
        return P.Y >= -HalfRoom.Y+BackRadius*Offset && P.Y <= HalfRoom.Y-FrontRadius*Offset;
    }

    struct FStrip
    {
        TArray<FVector> Vertices, Normals;
        TArray<int32> Triangles;
        TArray<FVector2D> UV;

        void Quad(FVector A, FVector B, FVector C, FVector D)
        {
            const int32 Base = Vertices.Num();
            const FVector N = ((D - A) ^ (B - A)).GetSafeNormal();
            for (const FVector& P : {A, B, C, D})
            {
                Vertices.Add(P);
                Normals.Add(N);
                UV.Add(FVector2D(P) / 100.);
            }
            Triangles.Append({Base, Base+1, Base+2, Base, Base+2, Base+3});
        }
    };

    void Build(UProceduralMeshComponent& Mesh, const FCarpetLayout& Layout)
    {
        FStrip Carpet, Stripe, Guard;
        const FVector Origin(-Layout.Room * .5, 0);
        const FVector Lip(0,0,20), High(0,0,500);
        auto Rim = [&](FVector A, FVector B) {
            Carpet.Quad(A, B, B+Lip, A+Lip);
            Guard.Quad(A+Lip, B+Lip, B+High, A+High);
        };

        // Each strip runs along the left wall. Its ends trace quarter ellipses
        // so the high line flows from the back straight around the green tip.
        constexpr int32 Steps = 64;
        FVector Back = Origin, Front = Origin + FVector(0, Layout.Room.Y, 0);
        const FVector Mark(0,0,.15), Inset(4,0,0);
        Stripe.Quad(Back+Mark, Front+Mark, Front+Mark+Inset, Back+Mark+Inset);
        for (int32 I = 1; I <= Steps; ++I)
        {
            const double Angle = UE_DOUBLE_HALF_PI * I / Steps;
            const double T = FMath::Sin(Angle);
            const double Offset = 1 - FMath::Cos(Angle);
            const double Height = Rise * T * T * (1.6 - .6 * T);
            const FVector A = Origin + FVector(-Layout.Lane*T, BackRadius*Offset, Height);
            const FVector B = Origin + FVector(-Layout.Lane*T, Layout.Room.Y-FrontRadius*Offset, Height);
            Carpet.Quad(Front, Back, A, B);
            Rim(A, Back);
            Rim(Front, B);
            Back = A;
            Front = B;
        }
        Rim(Front, Back);
        Mesh.CreateMeshSection(0, Carpet.Vertices, Carpet.Triangles, Carpet.Normals, Carpet.UV, {}, {}, true);
        Mesh.CreateMeshSection(1, Stripe.Vertices, Stripe.Triangles, Stripe.Normals, Stripe.UV, {}, {}, false);
        Mesh.CreateMeshSection(2, Guard.Vertices, Guard.Triangles, Guard.Normals, Guard.UV, {}, {}, true);
        Mesh.SetMeshSectionVisible(2, false);
    }
}
