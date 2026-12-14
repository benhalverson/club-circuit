#include "CarpetWallRide.h"
#include "CarpetLayout.h"
#include "Components/SplineComponent.h"

namespace
{
    using V = FVector2D;
    constexpr auto LocalSpace = ESplineCoordinateSpace::Local;

    V RightOf(V Direction) { return {-Direction.Y, Direction.X}; }

    void Sample(USplineComponent* Spline, FCarpetPathSamples& Path, double Scale, bool bLoop)
    {
        const auto& P = Path.Handles;
        const int32 Count = P.Num();
        bLoop &= Count >= 3;
        TArray<FVector> Positions;
        for (V Point : P) Positions.Emplace(Point, 0);
        Spline->SetClosedLoop(bLoop, false);
        Spline->SetSplinePoints(Positions, LocalSpace, false);
        for (int32 I = 0; I < Count; ++I)
        {
            const V In = I || bLoop ? P[I] - P[(I + Count - 1) % Count] : V::ZeroVector;
            const V Out = I + 1 < Count || bLoop ? P[(I + 1) % Count] - P[I] : V::ZeroVector;
            // Scale each side independently so a long straight cannot pull a
            // neighboring hairpin past its apex.
            V Dir = (In.GetSafeNormal() + Out.GetSafeNormal()).GetSafeNormal();
            if (Dir.IsZero()) Dir = Out.GetSafeNormal();
            Spline->SetTangentsAtSplinePoint(I, FVector(Dir * Scale * (In.IsZero() ? Out : In).Size(), 0),
                FVector(Dir * Scale * (Out.IsZero() ? In : Out).Size(), 0), LocalSpace, false);
        }
        Spline->UpdateSpline();
        Path.Points.Reset();
        Path.Keys.Reset();
        for (int32 I = 0; I < Count - !bLoop; ++I)
        {
            const double Distance = V::Distance(P[I], P[(I + 1) % Count]);
            const int32 Steps = FMath::Clamp(FMath::CeilToInt(Distance / 12.), 12, 512);
            for (int32 J = 0; J < Steps; ++J)
            {
                const double Key = I + double(J) / Steps;
                Path.Keys.Add(Key);
                Path.Points.Emplace(Spline->GetLocationAtSplineInputKey(Key, LocalSpace));
            }
        }
        if (Count)
        {
            Path.Points.Add(bLoop ? P[0] : P.Last());
            Path.Keys.Add(Count - !bLoop);
        }
    }

    bool Intersect(V A, V B, V C, V D, V& Hit)
    {
        if (FMath::Max(A.X, B.X) < FMath::Min(C.X, D.X) || FMath::Max(C.X, D.X) < FMath::Min(A.X, B.X) ||
            FMath::Max(A.Y, B.Y) < FMath::Min(C.Y, D.Y) || FMath::Max(C.Y, D.Y) < FMath::Min(A.Y, B.Y)) return false;
        const V AB = B - A, CD = D - C;
        const double Det = AB ^ CD;
        if (FMath::Abs(Det) < 1.e-8)
        {
            if (FMath::Abs((C - A) ^ AB) > 1.e-6) return false;
            Hit = FMath::ClosestPointOnSegment2D(C, A, B);
            return true;
        }
        const double T = ((C - A) ^ CD) / Det, U = ((C - A) ^ AB) / Det;
        Hit = A + AB * T;
        return T >= 0 && T <= 1 && U >= 0 && U <= 1;
    }

    using FSegmentBoundsIndex = TArray<FCarpetSegmentBounds>;

    FBox2D IndexSegments(const TArray<V>& Points, FSegmentBoundsIndex& Index, int32 First, int32 End)
    {
        const int32 Node = Index.AddDefaulted();
        FBox2D Box(ForceInit);
        if (End - First <= 8)
        {
            for (int32 I = First - 1; I < End; ++I) Box += Points[I];
        }
        else
        {
            const int32 Mid = First + (End - First) / 2;
            Box = IndexSegments(Points, Index, First, Mid);
            Box += IndexSegments(Points, Index, Mid, End);
        }
        Index[Node] = {Box, First, End, Index.Num()};
        return Box;
    }

    template<typename FTest, typename FVisit>
    void VisitCandidateSegments(const FSegmentBoundsIndex& Index, int32 End, FTest Overlaps, FVisit Visit)
    {
        if (Index.IsEmpty())
        {
            for (int32 I = 1; I < End; ++I) Visit(I);
            return;
        }
        for (int32 N = 0; N < Index.Num();)
        {
            const auto& Node = Index[N];
            if (Node.First >= End) break;
            if (!Overlaps(Node.Box)) { N = Node.Skip; continue; }
            ++N;
            if (N == Node.Skip)
                for (int32 I = Node.First; I < FMath::Min(End, Node.End); ++I) Visit(I);
        }
    }

    bool CrossesRight(V P, V A, V B)
    {
        if ((A.Y > P.Y) == (B.Y > P.Y) || P.X >= FMath::Max(A.X, B.X)) return false;
        // A ray through a vertex must use its exact X even if interpolation
        // back to that endpoint would round past the segment bounds.
        if (P.Y == B.Y) return P.X < B.X;
        return P.X < A.X + (B.X - A.X) * (P.Y - A.Y) / (B.Y - A.Y);
    }

    bool OddCrossings(V P, const FCarpetPathSamples& Path)
    {
        bool Odd = false;
        const auto& Points = Path.Points;
        VisitCandidateSegments(Path.Bounds, Points.Num(), [&](const FBox2D& Box) {
            return P.Y >= Box.Min.Y && P.Y < Box.Max.Y && P.X < Box.Max.X;
        }, [&](int32 I) { Odd ^= CrossesRight(P, Points[I], Points[I-1]); });
        return Odd;
    }
}

double FCarpetPathSamples::NearestKey(V Position, double& Distance) const
{
    Distance = MAX_dbl;
    double Key = 0;
    for (int32 I = 1; I < Points.Num(); ++I)
    {
        const V Delta = Points[I] - Points[I - 1];
        const double T = FMath::Clamp(((Position - Points[I - 1]) | Delta) / FMath::Max(Delta.SizeSquared(), 1.e-9), 0., 1.);
        const double D = V::Distance(Position, Points[I - 1] + T * Delta);
        if (D < Distance)
        {
            Distance = D;
            Key = FMath::Lerp(Keys[I - 1], Keys[I], T);
        }
    }
    return Key;
}

V FCarpetGeometry::Frame(double Key, V& Forward) const
{
    Forward = V(Spine->GetDirectionAtSplineInputKey(Key, LocalSpace)).GetSafeNormal();
    if (Forward.IsZero()) Forward = V(1, 0);
    return V(Spine->GetLocationAtSplineInputKey(Key, LocalSpace));
}

V FCarpetGeometry::ToLocal(double Key, V Position) const
{
    V Forward;
    const V Delta = Position - Frame(Key, Forward);
    return {Delta | Forward, Delta | RightOf(Forward)};
}

void FCarpetGeometry::InsertEdge(FCarpetSketch& Sketch, ECarpetPath Which, double EdgeKey, V Position) const
{
    auto& Side = Sketch.Edge(Which);
    const int32 I = FMath::FloorToInt(EdgeKey);
    FEdgeHandle Handle;
    if (Side.IsValidIndex(I))
    {
        const double Next = Side.IsValidIndex(I + 1) ? Side[I + 1].Key :
            (Sketch.bClosed ? Sketch.Center.Num() : Side[I].Key);
        Handle.Key = FMath::Lerp(Side[I].Key, Next, EdgeKey - I);
    }
    else
    {
        // A click away from the line may restore a missing endpoint or add a
        // point in the middle. Anchor it to the nearest centerline segment.
        double Distance;
        Handle.Key = Paths[0].NearestKey(Position, Distance);
        Handle.Local = ToLocal(Handle.Key, Position);
        const int32 After = Side.IndexOfByPredicate([&](const FEdgeHandle& H) { return H.Key > Handle.Key; });
        Side.Insert(Handle, After == INDEX_NONE ? Side.Num() : After);
        return;
    }
    Handle.Local = ToLocal(Handle.Key, Position);
    Side.Insert(Handle, FMath::Min(I + 1, Side.Num()));
}

void FCarpetGeometry::Build(const FCarpetLayout& Layout, USplineComponent* Center, USplineComponent* Left, USplineComponent* Right)
{
    Spine = Center;
    HalfRoom = Layout.Room*.5;
    BankWidth = Layout.bNorCalWallRides ? Layout.Lane : 0;
    const auto& S = Layout.Sketch;
    Paths[0].Handles = S.Center;
    Sample(Center, Paths[0], S.TangentScale.X, S.bClosed);
    for (int32 I : {1, 2})
    {
        auto& PathData = Paths[I];
        PathData.Handles.Reset();
        for (const FEdgeHandle& H : (I == 1 ? S.Left : S.Right))
        {
            // Keep controls inserted on the closing segment dormant while open.
            if (!S.bClosed && H.Key > S.Center.Num() - 1) break;
            V Forward;
            const V Origin = Frame(H.Key, Forward);
            PathData.Handles.Add(Origin + Forward * H.Local.X + RightOf(Forward) * H.Local.Y);
        }
        Sample(I == 1 ? Left : Right, PathData, S.TangentScale[I], S.bClosed);
    }
    for (auto& PathData : Paths)
    {
        const auto& Points = PathData.Points;
        PathData.Bounds.Reset();
        if (Points.Num() > 9) IndexSegments(Points, PathData.Bounds, 1, Points.Num());
    }
    Validate(Layout);
}

TOptional<FCarpetSection> FCarpetGeometry::Measure(double CenterKey) const
{
    if (Paths[0].Points.Num() < 2) return {};
    V Forward;
    const V Origin = Frame(CenterKey, Forward);
    FCarpetSection Section;
    for (int32 Side : {1, 2})
    {
        const auto& Points = Paths[Side].Points;
        const V Ray = RightOf(Forward) * (Side == 1 ? -1. : 1.);
        double Best = MAX_dbl;
        constexpr double Tolerance = .0001;
        VisitCandidateSegments(Paths[Side].Bounds, Points.Num(), [&](const FBox2D& Box) {
            // Project the corners directly. Reconstructing them from center
            // and extent can round a boundary hit outside the tolerance.
            const V A = Box.Min - Origin, B = Box.Max - Origin;
            const V X = A * Forward, Y = B * Forward;
            if (FMath::Min(X.X, Y.X) + FMath::Min(X.Y, Y.Y) > Tolerance ||
                FMath::Max(X.X, Y.X) + FMath::Max(X.Y, Y.Y) < -Tolerance) return false;
            const V U = A * Ray, W = B * Ray;
            return FMath::Max(U.X, W.X) + FMath::Max(U.Y, W.Y) >= -1.e-8 &&
                FMath::Min(U.X, W.X) + FMath::Min(U.Y, W.Y) <= Best + 1.e-8;
        }, [&](int32 I) {
            const V A = Points[I - 1] - Origin, B = Points[I] - Origin;
            const double X = A | Forward, Y = B | Forward;
            if ((X > Tolerance && Y > Tolerance) || (X < -Tolerance && Y < -Tolerance) || FMath::Abs(X - Y) < 1.e-9) return;
            const double D = FMath::Lerp(A, B, FMath::Clamp(X / (X - Y), 0., 1.)) | Ray;
            if (D >= 0) Best = FMath::Min(Best, D);
        });
        if (Best == MAX_dbl) return {};
        (Side == 1 ? Section.Left : Section.Right) = Origin + Ray * Best;
    }
    return Section;
}

bool FCarpetGeometry::OnCourse(FVector2D P) const
{
    return InLane(P,true) || CarpetWallRide::Contains(P,HalfRoom,BankWidth);
}

bool FCarpetGeometry::InLane(V P, bool bClosed) const
{
    const auto& Left = Paths[1].Points;
    const auto& Right = Paths[2].Points;
    if (Left.Num() < 2 || Right.Num() < 2) return false;
    bool Inside = OddCrossings(P, Paths[1]) != OddCrossings(P, Paths[2]);
    if (!bClosed)
    {
        Inside ^= CrossesRight(P, Left[0], Right[0]);
        Inside ^= CrossesRight(P, Right.Last(), Left.Last());
    }
    return Inside;
}

void FCarpetGeometry::Validate(const FCarpetLayout& Layout)
{
    Problem.Reset();
    Conflicts.Reset();
    bStartInside = false;
    const auto& S = Layout.Sketch;
    const V Half = Layout.Room * .5;
    auto Flag = [&](V P, const TCHAR* Message)
    {
        if (Problem.IsEmpty()) Problem = Message;
        if (Conflicts.IsEmpty() || V::Distance(Conflicts.Last(), P) > 4) Conflicts.Add(P);
    };
    for (int32 K = 0; K < 3; ++K)
    {
        const auto& P = Paths[K].Points;
        for (int32 I = 0; I < P.Num(); ++I)
        {
            if (FMath::Abs(P[I].X) > Half.X || FMath::Abs(P[I].Y) > Half.Y)
                Flag(P[I], TEXT("Outside room"));
            if (I == 0) continue;
            if (P[I].Equals(P[I-1], .0001)) Flag(P[I], TEXT("Collapsed segment"));
            const FBox2D Segment(P[I].ComponentMin(P[I-1]), P[I].ComponentMax(P[I-1]));
            for (int32 L = 0; L <= K; ++L)
            {
                const auto& Q = Paths[L].Points;
                VisitCandidateSegments(Paths[L].Bounds, K == L ? I - 1 : Q.Num(),
                    [&](const FBox2D& Box) { return Segment.Intersect(Box); }, [&](int32 J) {
                    if (K == L && S.bClosed && I == P.Num() - 1 && J == 1) return;
                    V Hit;
                    if (Intersect(P[I-1], P[I], Q[J-1], Q[J], Hit))
                        Flag(Hit, K == L ? TEXT("Self-intersection") : TEXT("Crossed lane"));
                });
            }
        }
    }
    if (S.Center.Num() < 2) { Problem = TEXT("Place two center points"); return; }
    const auto& Left = Paths[1].Points;
    const auto& Right = Paths[2].Points;
    if (FMath::Min(Paths[1].Handles.Num(), Paths[2].Handles.Num()) < (S.bClosed ? 3 : 2))
    {
        Problem = TEXT("Incomplete edges");
        return;
    }
    if (!S.bClosed)
    {
        // The open ends are virtual caps for containment only.
        for (int32 End : {0, 1})
        {
            const V A = End ? Left.Last() : Left[0], B = End ? Right.Last() : Right[0];
            for (const auto* Edge : { &Left, &Right })
                for (int32 I = 1; I < Edge->Num(); ++I)
                {
                    if (I == (End ? Edge->Num() - 1 : 1)) continue;
                    V Hit;
                    if (Intersect(A, B, (*Edge)[I-1], (*Edge)[I], Hit)) Flag(Hit, TEXT("Overlapping ends"));
                }
        }
    }
    auto Contains = [&](V P) { return InLane(P, S.bClosed); };
    for (int32 I = 0; I < Paths[0].Keys.Num(); ++I)
    {
        const V P = Paths[0].Points[I];
        const auto Width = Measure(Paths[0].Keys[I]);
        if (Width && Width->Width() < 1.) Flag(P, TEXT("Collapsed lane"));
        // Only containment is ambiguous on the cap. Both edges must reach
        // the perpendicular, even when the cap itself is diagonal.
        const bool bOnCap = !S.bClosed &&
            ((I == 0 && P.Equals(FMath::ClosestPointOnSegment2D(P, Left[0], Right[0]), .0001)) ||
             (I == Paths[0].Keys.Num() - 1 && P.Equals(FMath::ClosestPointOnSegment2D(P, Left.Last(), Right.Last()), .0001)));
        if (!Width || (!bOnCap && !Contains(P))) Flag(P, TEXT("Disconnected lane"));
    }
    // Reversed edges may never intersect each other, even on a straight.
    for (const auto* Side : { &S.Left, &S.Right })
        for (int32 I = 0; I < Paths[Side == &S.Left ? 1 : 2].Handles.Num(); ++I)
            if ((*Side)[I].Local.Y * (Side == &S.Left ? -1 : 1) <= 0)
                Flag(Paths[Side == &S.Left ? 1 : 2].Handles[I], TEXT("Edge across center"));
    bStartInside = S.bHasStart && Contains(S.Start);
    if (S.bHasStart && !bStartInside) Flag(S.Start, TEXT("Start outside lane"));
}
