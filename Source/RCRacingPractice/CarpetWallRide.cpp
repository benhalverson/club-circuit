#include "CarpetWallRide.h"
#include "ProceduralMeshComponent.h"

namespace CarpetWallRide
{
    // The only bank joins the back straight to the left side of the room.
    constexpr double Radius = 10.8 * CmPerFoot;
    constexpr double Arc = Radius * UE_DOUBLE_HALF_PI;
    constexpr double Rise = 3.25 * CmPerFoot;
    constexpr double Blend = 8 * CmPerFoot;

    static FVector2D Center(const FCarpetLayout& Layout)
    {
        return FVector2D(Radius, Radius) - Layout.Room * .5;
    }

    bool Blocks(const FCarpetLayout& Layout, const CarpetRail::FRectangle& Body)
    {
        if (!Layout.bNorCalWallRides) return false;
        const auto Origin = Center(Layout);
        const double Width = Layout.Lane;
        // A long jump can straddle a transition without any corners inside it.
        const double Mid = Radius - Width * .5;
        const FVector2D Back = Origin + FVector2D(Blend * .5, -Mid);
        const FVector2D Edge = Origin + FVector2D(-Mid, Blend * .5);
        if (Body.Intersects({Back, {1,0}, {Blend*.5, Width*.5}}) ||
            Body.Intersects({Edge, {0,1}, {Blend*.5, Width*.5}})) return true;
        const auto Delta = Body.Center - Origin;
        for (double X : {-Body.Half.X, Body.Half.X})
        for (double Y : {-Body.Half.Y, Body.Half.Y})
        {
            const FVector2D P = Delta + Body.Forward * X + Body.Side() * Y;
            if (P.GetMax() <= 0 && P.Size() >= Radius - Width) return true;
        }
        return false;
    }

    // S follows the crest from the back tangent. T spans the full lane from
    // the inside toe to the outer wall. Rendering and collision share this mesh.
    static FVector Sample(const FCarpetLayout& Layout, double S, double T)
    {
        const double Angle = FMath::Clamp(S, 0., Arc) / Radius;
        const FVector2D Out(-FMath::Sin(Angle), -FMath::Cos(Angle));
        const FVector2D Offset(FMath::Max(-S, 0.), FMath::Max(S - Arc, 0.));
        const double Weight = FMath::SmoothStep(-Blend, 0., FMath::Min(S, Arc - S));
        return FVector(Center(Layout) + Offset + Out * (Radius - Layout.Lane * (1 - T)),
            Rise * Weight * T * T * (1.6 - .6 * T));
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
        constexpr int32 Ends = 32, Bend = 64, Across = 32;
        auto Station = [&](int32 I) {
            if (I < 0) return Blend * I / Ends;
            if (I > Bend) return Arc + Blend * (I - Bend) / Ends;
            return Arc * I / Bend;
        };
        for (int32 I = -Ends; I < Bend + Ends; ++I)
        {
            const double A = Station(I+1);
            const double B = Station(I);
            for (int32 J = 0; J < Across; ++J)
            {
                const double T = double(J) / Across, U = double(J+1) / Across;
                Carpet.Quad(Sample(Layout,A,T), Sample(Layout,B,T), Sample(Layout,B,U), Sample(Layout,A,U));
            }
            // Continue the perimeter up the bank, including around the arc.
            const FVector P = Sample(Layout,A,1), Q = Sample(Layout,B,1);
            const FVector Lip(0,0,20);
            Carpet.Quad(P, Q, Q+Lip, P+Lip);
            // Match the invisible perimeter so a car cannot land behind the bank.
            const FVector High(0,0,500);
            Guard.Quad(P+Lip, Q+Lip, Q+High, P+High);
            const FVector L = Sample(Layout,A,0) + FVector(0,0,.15);
            const FVector R = Sample(Layout,B,0) + FVector(0,0,.15);
            Stripe.Quad(R, L, L + (L-P).GetSafeNormal2D()*4, R + (R-Q).GetSafeNormal2D()*4);
        }
        Mesh.CreateMeshSection(0, Carpet.Vertices, Carpet.Triangles, Carpet.Normals, Carpet.UV, {}, {}, true);
        Mesh.CreateMeshSection(1, Stripe.Vertices, Stripe.Triangles, Stripe.Normals, Stripe.UV, {}, {}, false);
        Mesh.CreateMeshSection(2, Guard.Vertices, Guard.Triangles, Guard.Normals, Guard.UV, {}, {}, true);
        Mesh.SetMeshSectionVisible(2, false);
    }
}
