#include "CarpetEditor.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Misc/SecureHash.h"

namespace
{
    FTransform Segment(FVector2D A, FVector2D B, double Width, double Height)
    {
        const FVector D(B - A, 0);
        return FTransform(D.Rotation(), FVector((A+B)*.5, Height*.5),
            FVector((D.Size()+.2)/100, Width/100, Height/100));
    }
    FString Signature(const TArray<FCarpetBarrier>& Items)
    {
        FString S;
        for (const auto& B : Items) S += FString::Printf(TEXT("%s/%d/%.6f/%.6f/%.6f/%d;"),
            *B.Id.ToString(), B.Kind, B.Position.X, B.Position.Y, B.Yaw, B.bMirror);
        return S;
    }
}

FString ACarpetEditor::EdgeSignature() const
{
    return EdgeFingerprint;
}

void ACarpetEditor::UpdateEdgeSignature()
{
    FString S;
    for (int32 K : {1,2}) for (auto P : Geometry.Paths[K].Points)
        S += FString::Printf(TEXT("%.4f,%.4f;"), P.X, P.Y);
    EdgeFingerprint = FMD5::HashAnsiString(*S);
}

void ACarpetEditor::RebuildBarriers()
{
    if (!BuiltRoom.Equals(Layout.Room))
    {
        BuiltRoom = Layout.Room;
        Walls->ClearInstances();
        Containment->ClearInstances();
        const auto H = Layout.Room * .5;
        for (int32 Side : {-1,1})
        {
            for (bool Vertical : {false,true})
            {
                FVector2D A, B;
                if (Vertical) { A = {Side*(H.X+5), -H.Y-10}; B = {A.X,H.Y+10}; }
                else { A = {-H.X-10,Side*(H.Y+5)}; B = {H.X+10,A.Y}; }
                Walls->AddInstance(Segment(A,B,10,20));
                Containment->AddInstance(Segment(A,B,10,500));
            }
        }
    }
    const FString Key = Signature(Layout.Barriers);
    if (Key == BuiltBarriers) return;
    BuiltBarriers = Key;
    Rails->ClearInstances(); Dots->ClearInstances();
    for (const auto& B : Layout.Barriers)
    {
        const auto P = B.Points();
        if (B.Kind == 5)
            Dots->AddInstance(FTransform(FRotator::ZeroRotator,FVector(B.Position,1.5),FVector(.3,.3,.03)));
        else for (int32 I=1; I<P.Num(); ++I) Rails->AddInstance(Segment(P[I-1],P[I],10,10));
    }
}

int32 ACarpetEditor::PlaceBarrier(int32 Kind, FVector2D Position, double Yaw, bool bMirror)
{
    if (Stand || Kind < 0 || Kind > 5 || Position.ContainsNaN() || !FMath::IsFinite(Yaw)) return INDEX_NONE;
    BeginEdit();
    auto& Piece = Layout.Barriers.AddDefaulted_GetRef();
    Piece.Kind = Kind;
    Piece.Position = Position;
    Piece.Yaw = Yaw;
    Piece.bMirror = bMirror;
    RebuildBarriers();
    return Layout.Barriers.Num() - 1;
}

void ACarpetEditor::PreviewRails()
{
    if (Stand || Geometry.Paths[1].Points.Num() < 2 || Geometry.Paths[2].Points.Num() < 2) return;
    RailPreview.Reset();
    // Least-squares rigid fits preserve catalog dimensions. Sample each candidate
    // against an equal-length portion of the edge, including the outward offset.
    for (int32 Side : {1, 2})
    {
        const auto& Edge = Geometry.Paths[Side].Points;
        if (Edge.Num() < 2) continue;
        TArray<double> Lengths{0.};
        for (int32 I = 1; I < Edge.Num(); ++I)
            Lengths.Add(Lengths.Last() + (Edge[I] - Edge[I-1]).Size());
        auto Sample = [&](double Distance) {
            int32 I = 1;
            while (I < Lengths.Num()-1 && Lengths[I] < Distance) ++I;
            const auto Tangent = (Edge[I] - Edge[I-1]).GetSafeNormal();
            const double T = FMath::Clamp((Distance - Lengths[I-1]) /
                FMath::Max(.001, Lengths[I] - Lengths[I-1]), 0., 1.);
            return FMath::Lerp(Edge[I-1], Edge[I], T) +
                FVector2D(-Tangent.Y, Tangent.X) * (Side == 1 ? -5 : 5);
        };
        double Cursor = 0;
        while (Cursor + 23.56 <= Lengths.Last() && RailPreview.Num() < 4096)
        {
            FCarpetBarrier Best;
            double BestScore = DBL_MAX, BestLength = 0;
            for (int32 Kind = 0; Kind < 5; ++Kind)
            for (int32 Mirror = 0; Mirror < (Kind < 2 ? 1 : 2); ++Mirror)
            {
                const double Length = Kind < 2 ? (Kind == 0 ? 4 : 8) * CmPerFoot :
                    30 * FMath::DegreesToRadians(45. * (Kind - 1));
                if (Cursor + Length > Lengths.Last() + .01) continue;
                TArray<FVector2D> Source, Target;
                FVector2D SourceMean(0,0), TargetMean(0,0);
                for (int32 I = 0; I <= 16; ++I)
                {
                    const double Travel = Length * I / 16;
                    const double Angle = Travel / 30;
                    const FVector2D P = Kind < 2 ? FVector2D(Travel - Length*.5, 0) :
                        FVector2D(30*FMath::Sin(Angle), (Mirror ? -1 : 1)*30*(1-FMath::Cos(Angle)));
                    Source.Add(P); Target.Add(Sample(Cursor + Travel));
                    SourceMean += P; TargetMean += Target.Last();
                }
                SourceMean /= 17; TargetMean /= 17;
                double Dot = 0, Cross = 0;
                for (int32 I=0; I<Source.Num(); ++I)
                {
                    const auto A = Source[I]-SourceMean, B = Target[I]-TargetMean;
                    Dot += A | B; Cross += A.X*B.Y-A.Y*B.X;
                }
                const double Yaw = FMath::RadiansToDegrees(FMath::Atan2(Cross, Dot));
                const auto Position = TargetMean-SourceMean.GetRotated(Yaw);
                double Error = 0;
                for (int32 I=0; I<Source.Num(); ++I)
                    Error += (Position+Source[I].GetRotated(Yaw)-Target[I]).SizeSquared()/17;
                // A small preference for fewer pieces on equally good fits.
                const double Score = Error + 20 / Length;
                if (Score < BestScore)
                {
                    BestScore = Score; BestLength = Length;
                    Best.Kind = Kind; Best.bMirror = Mirror != 0;
                    Best.Position = Position; Best.Yaw = Yaw;
                }
            }
            if (BestLength == 0) break;
            RailPreview.Add(Best);
            Cursor += BestLength;
        }
    }
    PreviewConflicts.Reset();
    TArray<TArray<FVector2D>> Paths;
    for (const auto& B : RailPreview) Paths.Add(B.Points());
    for (int32 I=0; I<Paths.Num(); ++I)
    for (int32 J=I+1; J<Paths.Num(); ++J)
    {
        bool Overlap = false;
        for (int32 A=1; A<Paths[I].Num() && !Overlap; ++A)
        for (int32 B=1; B<Paths[J].Num() && !Overlap; ++B)
        {
            const auto P=Paths[I][A-1], Q=Paths[I][A], R=Paths[J][B-1], S=Paths[J][B];
            // Endpoint-to-endpoint contact is an intentional catalog joint.
            if ((P-R).Size()<1 || (P-S).Size()<1 || (Q-R).Size()<1 || (Q-S).Size()<1) continue;
            const auto U=Q-P, V=S-R, W=R-P;
            const double Cross=U.X*V.Y-U.Y*V.X;
            if (FMath::Abs(Cross)>.001)
            {
                const double T=(W.X*V.Y-W.Y*V.X)/Cross;
                const double F=(W.X*U.Y-W.Y*U.X)/Cross;
                Overlap = T>=0 && T<=1 && F>=0 && F<=1;
            }
            auto Distance=[](FVector2D Point,FVector2D Start,FVector2D End) {
                return FMath::PointDistToSegment(FVector(Point,0),FVector(Start,0),FVector(End,0));
            };
            Overlap |= FMath::Min(FMath::Min(Distance(P,R,S),Distance(Q,R,S)),
                FMath::Min(Distance(R,P,Q),Distance(S,P,Q))) < 9.8;
        }
        if (Overlap) { PreviewConflicts.Add(I); PreviewConflicts.Add(J); }
    }
    bRailPreview = true;
    Notice = TEXT("Preview: inspect red endpoints for gaps/overlaps. Apply replaces rails; dots stay.");
}

void ACarpetEditor::ApplyRails()
{
    if (Stand || !bRailPreview || RailPreview.IsEmpty()) return;
    BeginEdit();
    Layout.Barriers.RemoveAll([](const FCarpetBarrier& B){ return B.Kind!=5; });
    Layout.Barriers.Append(RailPreview);
    Layout.FittedEdges = EdgeSignature();
    bRailPreview = false; RailPreview.Reset(); RebuildBarriers();
}

FString ACarpetEditor::BarrierProblem() const
{
    const auto H = Layout.Room*.5;
    for (const auto& B : Layout.Barriers)
    {
        const auto P = B.Points();
        const double Radius = B.Kind==5?15:5;
        for (auto V : P) if (FMath::Abs(V.X)+Radius>H.X || FMath::Abs(V.Y)+Radius>H.Y)
            return TEXT("A barrier is outside the floor; move or delete it.");
        if (!Layout.Sketch.bHasStart) continue;
        // Conservative footprint includes the full body, not only the wheelbase.
        const auto S = Layout.Sketch.Start;
        if (B.Kind==5 && (P[0]-S).Size()<Radius+25)
            return TEXT("Move the start pose clear of the dot.");
        for (int32 I=1; I<P.Num(); ++I)
            if (FMath::PointDistToSegment(FVector(S,0),FVector(P[I-1],0),FVector(P[I],0))<30)
                return TEXT("Move the start pose clear of the rail.");
    }
    return FString();
}

TOptional<double> ACarpetEditor::RailClearance(FVector2D Position) const
{
    double Distance;
    const auto Section=Geometry.Measure(Geometry.Paths[0].NearestKey(Position,Distance));
    if (!Section) return {};
    const auto Mid=(Section->Left+Section->Right)*.5;
    const auto Axis=(Section->Right-Section->Left).GetSafeNormal();
    double Negative=DBL_MAX, Positive=DBL_MAX;
    for (const auto& B:Layout.Barriers)
    {
        if (B.Kind==5) continue;
        const auto P=B.Points();
        for (int32 I=1;I<P.Num();++I)
        {
            const auto D=P[I]-P[I-1];
            const double Cross=Axis.X*D.Y-Axis.Y*D.X;
            if (FMath::Abs(Cross)<.001) continue;
            const auto Q=P[I-1]-Mid;
            const double T=(Q.X*D.Y-Q.Y*D.X)/Cross;
            const double U=(Q.X*Axis.Y-Q.Y*Axis.X)/Cross;
            if (U<0 || U>1) continue;
            const double Face=FMath::Max(0.,FMath::Abs(T)-5*D.Size()/FMath::Abs(Cross));
            if (T<0) Negative=FMath::Min(Negative,Face); else Positive=FMath::Min(Positive,Face);
        }
    }
    if (Negative==DBL_MAX || Positive==DBL_MAX) return {};
    return Negative+Positive;
}
