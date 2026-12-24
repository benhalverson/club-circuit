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

bool FJumpGeometry::CanDraw(const FCarpetJump& J)
{
    auto Length = [](double N) { return N >= 1 && N <= 100000; };
    if (J.Type == ECarpetJumpType::DropOff)
        return Length(J.Drop.Width) && Length(J.Drop.Length) && Length(J.Drop.Rise);
    if (J.Type == ECarpetJumpType::CornerTabletop)
    {
        const auto& C = J.Corner;
        return C.TurnDegrees >= 30 && C.TurnDegrees <= 150 && Length(C.DeckWidth) && Length(C.DeckLength) &&
            Length(C.EntryWidth) && Length(C.EntryLength) && Length(C.ExitWidth) && Length(C.ExitLength) && Length(C.Height);
    }
    return J.Type == ECarpetJumpType::Double && CanDraw(J.Profile) && Length(J.Width);
}

FString FJumpGeometry::ProfileError(const FCarpetJump& J)
{
    if (J.Type == ECarpetJumpType::CornerTabletop && !(J.Corner.TurnDegrees >= 30 && J.Corner.TurnDegrees <= 150))
        return TEXT("Set the turn between 30° and 150°.");
    if (!CanDraw(J)) return TEXT("Use lengths from 1 cm to 1 km and double angles from 1° to 85°.");
    auto Curve = [](double N) { return N >= 0 && N <= 1; };
    if (J.Type == ECarpetJumpType::DropOff)
    {
        if (!Curve(J.Drop.Curvature)) return TEXT("Curvature must be 0–100%.");
        return {};
    }
    if (J.Type == ECarpetJumpType::CornerTabletop)
    {
        const auto& C = J.Corner;
        if (!Curve(C.EntryCurvature) || !Curve(C.ExitCurvature)) return TEXT("Curvature must be 0–100%.");
        if (C.EntryWidth > C.DeckWidth || C.ExitWidth > C.DeckLength)
            return TEXT("Entry width must fit the deck width and exit width must fit the deck length.");
        for (double Dimension : {C.RailInset, C.RailStart, C.RailExtension})
            if (!(Dimension >= 0 && Dimension <= 100000)) return TEXT("Rail distances must be nonnegative.");
        if (C.bInsideRail)
        {
            if (C.RailStart >= C.EntryLength || C.RailInset < Width*.5 || C.RailInset > C.EntryWidth-Width*.5)
                return TEXT("Keep the inside rail on the entry ramp.");
            const FJumpGeometry G(J);
            if (!G.SupportsRail(G.InsideRail[0], G.InsideRail.Last()))
                return TEXT("The rail extends off the deck. Shorten it or move it inward.");
        }
        return {};
    }
    const auto& P = J.Profile;
    if (!Curve(P.Curvature) || !Curve(P.LandingCurvature)) return TEXT("Curvature must be 0–100%.");
    if (P.BackRun() + P.FrontRun() >= P.Gap) return TEXT("Slopes intersect. Increase gap or steepen the inside faces.");
    return {};
}

namespace
{
    FJumpFootprint RampArea(FVector2D Start, double Yaw, double Length, double SignedWidth)
    {
        const auto Across = FVector2D(0, SignedWidth).GetRotated(Yaw);
        return {Start - Across*.5, FVector2D(Length,0).GetRotated(Yaw), Across};
    }

    // Blend a wedge with an eased slope. Both have exactly the requested
    // run and rise. The slope never turns back up at the drop.
    TArray<FVector2D> Ramp(double Start, double Length, double A, double B, double Curve)
    {
        TArray<FVector2D> Points;
        const int32 Steps = Curve == 0 ? 1 : 48;
        for (int32 I = 0; I <= Steps; ++I)
        {
            const double T = double(I)/Steps;
            Points.Emplace(Start+Length*T, FMath::Lerp(A, B, FMath::Lerp(T, T*T*(3.-2.*T), Curve)));
        }
        return Points;
    }
}

FJumpGeometry::FJumpGeometry(const FCarpetJump& J)
{
    if (!CanDraw(J)) return;
    if (J.Type == ECarpetJumpType::DropOff) BuildDrop(J);
    else if (J.Type == ECarpetJumpType::CornerTabletop) BuildCorner(J);
    else BuildDouble(J);

    if (J.bFillLane && J.FittedSides.Num() == Surfaces.Num())
    {
        Footprints.Reset();
        for (int32 I = 0; I < Surfaces.Num(); ++I)
        {
            auto& S = Surfaces[I];
            S.Area.Rows = J.FittedSides[I].Rows;
            if (J.Type == ECarpetJumpType::CornerTabletop && I == 1)
                S.Area.U *= 1.-J.FittedSides[2].Rows[0].Y;
            Footprints.Add(S.Area);
            // Split an existing chord wherever the rail turns. Interpolate
            // height on that chord so the suspension sees the same profile.
            for (int32 K = 1; K+1 < S.Area.Rows.Num(); ++K)
            {
                const double T = S.Area.Rows[K].X;
                const double X = FMath::Lerp(S.Chords[0].X, S.Chords.Last().X, T);
                const int32 Next = S.Chords.IndexOfByPredicate([X](FVector2D P) { return P.X >= X; });
                if (Next > 0 && S.Chords[Next].X-X > 1.e-6 && X-S.Chords[Next-1].X > 1.e-6)
                    S.Chords.Insert({X, S.HeightAt(T)},Next);
            }
        }
        if (J.Type == ECarpetJumpType::Double)
        {
            // Keep the gap selectable without building collision across it.
            const auto& A = Surfaces[0].Area;
            const auto& B = Surfaces[1].Area;
            FJumpFootprint Gap{A.Origin+A.U,B.Origin-A.Origin-A.U,A.V};
            const auto From = A.Limits(1), To = B.Limits(0);
            Gap.Rows = {{0,From.X,From.Y},{1,To.X,To.Y}};
            Footprints.Add(MoveTemp(Gap));
        }
    }

    // Wind every exposed edge the same way. A shared seam is not a wall.
    for (int32 I = 0; I < Surfaces.Num(); ++I)
    {
        const auto& S = Surfaces[I];
        const bool bFlip = (S.Area.U ^ S.Area.V) < 0;
        auto Edge = [&](FVector A, FVector B) {
            if (!A.Equals(B, 1.e-7)) Edges.Add(bFlip ? FJumpEdge{B,A} : FJumpEdge{A,B});
        };
        const int32 Last = S.Chords.Num()-1;
        if (J.Type == ECarpetJumpType::CornerTabletop && I == 1)
        {
            const double Entry = .5*(1.-J.Corner.EntryWidth/J.Corner.DeckWidth);
            const double Exit = .5*(1.-J.Corner.ExitWidth/J.Corner.DeckLength);
            auto Deck = [&](double X, double Y) { return FVector(S.Area.Point(X,Y), J.Corner.Height); };
            for (int32 K = 1; K <= Last; ++K) Edge(S.Vertex(K-1,0), S.Vertex(K,0));
            Edge(Deck(1,0), Deck(1,1));
            Edge(Deck(1,1), Deck(1-Exit,1));
            Edge(Deck(Exit,1), Deck(0,1));
            Edge(Deck(0,1), Deck(0,1-Entry));
            Edge(Deck(0,Entry), Deck(0,0));
            continue;
        }
        for (int32 K = 1; K <= Last; ++K)
        {
            Edge(S.Vertex(K-1,0), S.Vertex(K,0));
            Edge(S.Vertex(K,1), S.Vertex(K-1,1));
        }
        if (I == 0 || J.Type == ECarpetJumpType::Double) Edge(S.Vertex(0,1), S.Vertex(0,0));
        if (I == Surfaces.Num()-1 || J.Type == ECarpetJumpType::Double) Edge(S.Vertex(Last,0), S.Vertex(Last,1));
    }
}

void FJumpGeometry::BuildDrop(const FCarpetJump& J)
{
    const auto& D = J.Drop;
    const auto Toe = J.World({-D.Length, 0});
    Sections[0] = Ramp(-D.Length, D.Length, 0, D.Rise, D.Curvature);
    Surfaces.Add({RampArea(Toe, J.Yaw, D.Length, D.Width), Sections[0]});
    Footprints.Add(Surfaces[0].Area);
    Sections[0].Emplace(0,0); // Exposed vertical end, never a drivable chord.
    Path = {Toe, J.Position};
}

void FJumpGeometry::BuildCorner(const FCarpetJump& J)
{
    const auto& C = J.Corner;
    const auto Toe = J.World({-C.EntryLength, 0});
    const auto Forward = FVector2D(1,0).GetRotated(J.Yaw);
    const auto Out = FVector2D(1,0).GetRotated(J.Yaw+C.Turn());
    const auto Across = FVector2D(0,C.Side()*C.DeckWidth).GetRotated(J.Yaw);
    const auto Along = FVector2D(0,-C.Side()*C.DeckLength).GetRotated(J.Yaw+C.Turn());
    const FJumpFootprint Deck{J.Position-Across*.5, Along, Across};
    const double Limit = J.bFillLane && J.FittedSides.Num() == 3 ? J.FittedSides[0].Rows[0].Z : 1.;
    const auto Exit = Deck.Point(.5, Limit);
    // Tangent handles stay in the level deck, even on an obtuse turn.
    const double Angle = FMath::DegreesToRadians(C.TurnDegrees);
    const double Reach = FMath::Min(C.DeckLength, C.DeckWidth)*.5 *
        FMath::Min(4./3.*FMath::Tan(Angle*.25), .95*FMath::Sin(Angle));
    const auto B = J.Position + Forward*Reach, D = Exit - Out*Reach;
    Path = {Toe, J.Position};
    for (int32 I = 1; I <= 32; ++I)
    {
        const double T = double(I)/32, U = 1.-T;
        const auto P = J.Position*(U*U*U) + B*(3*T*U*U) + D*(3*T*T*U) + Exit*(T*T*T);
        DeckTravel += FVector2D::Distance(Path.Last(), P);
        Path.Add(P);
    }
    Path.Add(Exit + Out*C.ExitLength);
    Surfaces.Add({RampArea(Toe, J.Yaw, C.EntryLength, C.Side()*C.EntryWidth),
        Ramp(-C.EntryLength, C.EntryLength, 0, C.Height, C.EntryCurvature)});
    Surfaces.Add({Deck, {{0,C.Height}, {DeckTravel,C.Height}}});
    Surfaces.Add({RampArea(Exit, J.Yaw+C.Turn(), C.ExitLength, C.Side()*C.ExitWidth),
        Ramp(DeckTravel, C.ExitLength, C.Height, 0, C.ExitCurvature)});
    for (const auto& S : Surfaces)
    {
        Footprints.Add(S.Area);
        for (const auto& P : S.Chords)
            if (Sections[0].IsEmpty() || P.X > Sections[0].Last().X) Sections[0].Add(P);
    }
    if (C.bInsideRail)
    {
        const double Side = C.Side()*(C.EntryWidth*(Limit-.5)-C.RailInset);
        InsideRail = {J.World({C.RailStart-C.EntryLength,Side}), J.World({C.RailExtension,Side})};
    }
}

void FJumpGeometry::BuildDouble(const FCarpetJump& J)
{
    const auto& P = J.Profile;
    const double Back = P.BackRun(), Front = P.Gap - P.FrontRun();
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

    // The inside slopes are specified by their average angle.
    for (int32 I = 1; I <= 16; ++I)
    {
        const double T = double(I)/16;
        Sections[0].Emplace(Back*T, P.TakeoffHeight*(1-T)*(1-T)*(1+T));
    }
    auto& Landing = Sections[1];
    if (P.bRoundedLanding)
    {
        // Measure each flank from its own toe to the crown. The adjustment
        // widens or narrows both shoulders without adding a lip or flattening
        // the top. Value and slope agree at the crest and at both toes.
        for (int32 I = -Steps; I <= Steps; ++I)
        {
            const double T = 1.-double(FMath::Abs(I))/Steps;
            const double Shape = T*T*(3.-2.*T) + (4.*P.LandingCurvature-2.)*FMath::Square(T*(1.-T));
            const double Run = I < 0 ? P.FrontRun() : P.LandingLength;
            Landing.Emplace(P.Gap + double(I)*Run/Steps, P.LandingHeight*Shape);
        }
    }
    else
    {
        Landing.Emplace(Front, 0);
        for (int32 I = 1; I <= 16; ++I)
        {
            const double T = double(I)/16;
            const double U = 1-T;
            Landing.Emplace(P.Gap - U*P.FrontRun(), P.LandingHeight*T*T*(1+U));
        }
        for (int32 I = 1; I <= Steps; ++I)
        {
            const double T = double(I)/Steps;
            Landing.Emplace(P.Gap + T*P.LandingLength,
                P.LandingHeight * FMath::Pow(1-T, 1.25 + 1.5*P.LandingCurvature));
        }
    }
    for (const auto& Chords : Sections)
    {
        const auto Area = RampArea(J.World({Chords[0].X,0}), J.Yaw, Chords.Last().X-Chords[0].X, J.Width);
        Surfaces.Add({Area, Chords});
    }
    Footprints.Add(RampArea(J.World({-P.TakeoffLength,0}), J.Yaw, P.TakeoffLength+P.Gap+P.LandingLength, J.Width));
    Path = {J.Position, J.World({P.Gap,0})};
}

void FJumpGeometry::AppendMesh(UProceduralMeshComponent& Mesh, int32 Index) const
{
    TArray<FVector> Vertices, Normals;
    TArray<int32> Triangles;
    TArray<FVector2D> UV;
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
    for (const auto& S : Surfaces)
    {
        const bool bFlip = (S.Area.U ^ S.Area.V) < 0;
        const double L = bFlip ? 1 : 0, R = 1-L;
        for (int32 I = 1; I < S.Chords.Num(); ++I)
        {
            Face(S.Vertex(I-1,L), S.Vertex(I-1,R), S.Vertex(I,R));
            Face(S.Vertex(I-1,L), S.Vertex(I,R), S.Vertex(I,L));
        }
        auto Base = [&](double X, double Y) { return FVector(S.Area.Point(X,Y), 0); };
        const auto& Rows = S.Area.Rows;
        for (int32 I = 1; I < FMath::Max(2,Rows.Num()); ++I)
        {
            const double A = Rows.IsEmpty() ? 0 : Rows[I-1].X, B = Rows.IsEmpty() ? 1 : Rows[I].X;
            Face(Base(A,L), Base(B,R), Base(A,R));
            Face(Base(A,L), Base(B,L), Base(B,R));
        }
    }
    // Keep the blue tabletop supports on the actual exposed triangles.
    // Both sections use the exact same points along their seam.
    if (Surfaces.Num() == 3)
    {
        Mesh.CreateMeshSection(Index++, Vertices, Triangles, Normals, UV, {}, {}, true);
        Vertices.Reset();
        Triangles.Reset();
        Normals.Reset();
        UV.Reset();
    }
    for (const auto& Edge : Edges)
    {
        const FVector A(Edge.A.X,Edge.A.Y,0), B(Edge.B.X,Edge.B.Y,0);
        Face(A, Edge.A, Edge.B);
        Face(A, Edge.B, B);
    }
    Mesh.CreateMeshSection(Index, Vertices, Triangles, Normals, UV, {}, {}, true);
}
