#include "CarpetWallRide.h"
#include "ProceduralMeshComponent.h"

namespace CarpetWallRide
{
    // Back corners of the Nor-Cal room. The high line runs along the wall,
    // with a flat inside line and eight feet of transition at either end.
    constexpr double Width = 4.35 * CmPerFoot;
    constexpr double Rise = 3.25 * CmPerFoot;
    constexpr double Blend = 8 * CmPerFoot;

    struct FCorner
    {
        double Side, Radius;
        FVector2D Center;

        FCorner(double Sign, FVector2D Room)
            : Side(Sign), Radius((Sign < 0 ? 10.8 : 8.05) * CmPerFoot),
              Center(Sign * (Room.X * .5 - Radius), Radius - Room.Y * .5) {}
    };

    bool Blocks(const FCarpetLayout& Layout, const CarpetRail::FRectangle& Body)
    {
        if (!Layout.bNorCalWallRides) return false;
        for (double Side : {-1., 1.})
        {
            const FCorner Corner(Side, Layout.Room);
            // Check the two straight transitions separately. A long jump can
            // straddle a transition without any of its corners lying inside.
            const double Mid = Corner.Radius - Width * .5;
            const FVector2D Back = Corner.Center + FVector2D(-Side * Blend * .5, -Mid);
            const FVector2D Edge = Corner.Center + FVector2D(Side * Mid, Blend * .5);
            if (Body.Intersects({Back, {1,0}, {Blend*.5, Width*.5}}) ||
                Body.Intersects({Edge, {0,1}, {Blend*.5, Width*.5}})) return true;
            const auto Delta = Body.Center - Corner.Center;
            for (double X : {-Body.Half.X, Body.Half.X})
            for (double Y : {-Body.Half.Y, Body.Half.Y})
            {
                const FVector2D P = (Delta + Body.Forward * X + Body.Side() * Y) * FVector2D(Side, -1);
                if (P.GetMin() >= 0 && P.Size() >= Corner.Radius - Width)
                    return true;
            }
        }
        return false;
    }

    // S is arc length along the crest, starting at the back tangent. T runs
    // from the toe to the crest. The same triangles carry tires and render.
    static FVector Sample(const FCorner& Corner, double S, double T)
    {
        const double Arc = Corner.Radius * UE_DOUBLE_HALF_PI;
        const double Angle = FMath::Clamp(S, 0., Arc) / Corner.Radius;
        const FVector2D Out(Corner.Side * FMath::Sin(Angle), -FMath::Cos(Angle));
        const FVector2D Offset(Corner.Side * FMath::Min(S, 0.), FMath::Max(S - Arc, 0.));
        const double Weight = FMath::SmoothStep(-Blend, 0., FMath::Min(S, Arc - S));
        return FVector(Corner.Center + Offset + Out * (Corner.Radius - Width * (1 - T)),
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

    void Build(UProceduralMeshComponent& Mesh, FVector2D Room)
    {
        FStrip Carpet, Stripe, Guard;
        constexpr int32 Ends = 32, Bend = 64, Across = 32;
        for (double Side : {-1., 1.})
        {
            const FCorner Corner(Side, Room);
            const double Arc = Corner.Radius * UE_DOUBLE_HALF_PI;
            auto Station = [&](int32 I) {
                if (I < 0) return Blend * I / Ends;
                if (I > Bend) return Arc + Blend * (I - Bend) / Ends;
                return Arc * I / Bend;
            };
            for (int32 I = -Ends; I < Bend + Ends; ++I)
            {
                const double A = Station(Side > 0 ? I : I+1);
                const double B = Station(Side > 0 ? I+1 : I);
                for (int32 J = 0; J < Across; ++J)
                {
                    const double T = double(J) / Across, U = double(J+1) / Across;
                    Carpet.Quad(Sample(Corner,A,T), Sample(Corner,B,T), Sample(Corner,B,U), Sample(Corner,A,U));
                }
                // Continue the perimeter up the bank, including around the arc.
                const FVector P = Sample(Corner,A,1), Q = Sample(Corner,B,1);
                const FVector Lip(0,0,20);
                Carpet.Quad(P, Q, Q+Lip, P+Lip);
                // Match the invisible perimeter so a car cannot land behind the bank.
                const FVector High(0,0,500);
                Guard.Quad(P+Lip, Q+Lip, Q+High, P+High);
                const FVector L = Sample(Corner,A,0) + FVector(0,0,.15);
                const FVector R = Sample(Corner,B,0) + FVector(0,0,.15);
                Stripe.Quad(R, L, L + (L-P).GetSafeNormal2D()*4, R + (R-Q).GetSafeNormal2D()*4);
            }
        }
        Mesh.CreateMeshSection(0, Carpet.Vertices, Carpet.Triangles, Carpet.Normals, Carpet.UV, {}, {}, true);
        Mesh.CreateMeshSection(1, Stripe.Vertices, Stripe.Triangles, Stripe.Normals, Stripe.UV, {}, {}, false);
        Mesh.CreateMeshSection(2, Guard.Vertices, Guard.Triangles, Guard.Normals, Guard.UV, {}, {}, true);
        Mesh.SetMeshSectionVisible(2, false);
    }
}
