#include "CarpetEditor.h"
#include "CarpetOverlay.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Misc/SecureHash.h"
#include "ProceduralMeshComponent.h"

namespace
{
    FString Signature(const TArray<FCarpetBarrier>& Items)
    {
        FString S;
        for (const auto& B : Items) S += FString::Printf(TEXT("%s/%d/%.6f/%.6f/%.6f/%d/%s;"),
            *B.Id.ToString(), int32(B.Type()), B.Position.X, B.Position.Y, B.Yaw, B.bMirror, *B.Mount.JumpId.ToString());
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

void ACarpetEditor::RebuildBarriers(bool bSurfaceChanged)
{
    DriveCheck.Validate(Layout);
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
                if (Vertical)
                {
                    // The wall ride's rim encloses the entire left side.
                    if (Side < 0 && Layout.bNorCalWallRides) continue;
                    A = {Side*(H.X+5), -H.Y-10};
                    B = {A.X,H.Y+10};
                }
                else { A = {-H.X-10,Side*(H.Y+5)}; B = {H.X+10,A.Y}; }
                Walls->AddInstance(CarpetRail::Segment(A, B).Transform(20));
                Containment->AddInstance(CarpetRail::Segment(A, B).Transform(500));
            }
        }
    }
    const FString Key = Signature(Layout.Barriers);
    if (!bSurfaceChanged && Key == BuiltBarriers) return;
    BuiltBarriers = Key;
    Rails->ClearInstances(); Dots->ClearInstances();
    TArray<FTransform> Raised;
    TMap<FGuid, FJumpGeometry> Surfaces;
    for (const auto& J : Layout.Jumps)
    {
        const auto& Shape = Surfaces.Emplace(J.Id, FJumpGeometry(J));
        if (!Shape.InsideRail.IsEmpty())
            Shape.AppendRail(Shape.InsideRail[0], Shape.InsideRail.Last(), Raised);
    }
    for (const auto& B : Layout.Barriers)
    {
        if (const auto* G = Surfaces.Find(B.Mount.JumpId))
        {
            if (B.IsDot()) Dots->AddInstance(G->DotTransform(B.Position));
            else
            {
                const auto Points = B.Points();
                for (int32 I = 1; I < Points.Num(); ++I) G->AppendRail(Points[I-1], Points[I], Raised);
            }
        }
        else if (B.IsDot())
        {
            constexpr double Diameter = 2 * CarpetRail::DotRadius, Height = CarpetRail::DotHeight;
            Dots->AddInstance(FTransform(FRotator::ZeroRotator, FVector(B.Position, Height * .5),
                FVector(Diameter, Diameter, Height) / 100.));
        }
        else
        {
            const CarpetRail::FShape Shape(B);
            for (const auto& Box : Shape.Boxes) Rails->AddInstance(Box.Transform(CarpetRail::Width));
        }
    }
    Rails->AddInstances(Raised, false, false, false);
}

void ACarpetEditor::BarrierChanged()
{
    if (Preview) ValidatePreview();
    else if (Layout.Jumps.ContainsByPredicate([](const FCarpetJump& J) { return J.bFillLane; }))
        RebuildJumps();
    else
    {
        RebuildBarriers();
        JumpCheck.Validate(Layout, Geometry);
    }
}

int32 ACarpetEditor::PlaceBarrier(int32 Kind, FVector2D Position, double Yaw, bool bMirror)
{
    FCarpetBarrier Piece;
    if (Stand || !Piece.Configure(Kind, Position, Yaw, bMirror) || (Preview && Piece.IsDot())) return INDEX_NONE;
    if (!Preview) FJumpGeometry::Attach(Piece, Layout.Jumps);
    BeginEdit();
    const int32 Index = Preview ? InsertRail(Piece) : Layout.Barriers.Add(Piece);
    BarrierChanged();
    return Index;
}

bool ACarpetEditor::EditBarrier(int32 Index, int32 Kind, FVector2D Position, double Yaw, bool bMirror)
{
    if (Stand || !Pieces().IsValidIndex(Index)) return false;
    auto Updated = Pieces()[Index];
    if (!Updated.Configure(Kind, Position, Yaw, bMirror) || Updated.IsDot() != Pieces()[Index].IsDot()) return false;
    if (!Preview) FJumpGeometry::Attach(Updated, Layout.Jumps);
    BeginEdit();
    Pieces()[Index] = Updated;
    BarrierChanged();
    return true;
}

void ACarpetEditor::ChangeBarrier(int32 Index, TOptional<EBarrierKind> Type, TOptional<double> Yaw, bool bMirror)
{
    if (!Pieces().IsValidIndex(Index)) return;
    const auto& B = Pieces()[Index];
    if (bMirror && !B.IsBend()) return;
    EditBarrier(Index, int32(Type.Get(B.Type())), B.Position, Yaw.Get(B.Yaw), B.bMirror != bMirror);
}

void ACarpetEditor::MoveBarrier(int32 Index, FVector2D Position, bool bBeginDrag)
{
    if (Stand || !Pieces().IsValidIndex(Index) || Position.ContainsNaN()) return;
    if (bBeginDrag) BeginEdit();
    auto& Piece = Pieces()[Index];
    Piece.Position = Position;
    if (!Preview) FJumpGeometry::Attach(Piece, Layout.Jumps);
    if (Preview)
    {
        const auto Run = CarpetRail::FRun::ForSide(Index < Preview->LeftCount, Preview->LeftCount, Preview->Rails.Num(), Layout.Sketch.bClosed);
        TArray<FVector2D, TInlineAllocator<2>> Snaps;
        auto Candidate = [&](int32 Other, double Fraction) {
            if (Other == INDEX_NONE || Other == Index) return;
            const auto Shift = Preview->Rails[Other].Point(1 - Fraction) - Piece.Point(Fraction);
            if (Shift.Size() < 3) Snaps.Add(Shift);
        };
        Candidate(Run.Previous(Index), 0);
        Candidate(Run.Next(Index), 1);
        if (Snaps.Num() == 2 && CarpetRail::Connected((Snaps[0] - Snaps[1]).Size() * .5))
            Piece.Position += (Snaps[0] + Snaps[1]) * .5;
        else if (!Snaps.IsEmpty())
            Piece.Position += Snaps.Num() == 2 && Snaps[1].Size() < Snaps[0].Size() ? Snaps[1] : Snaps[0];
    }
    BarrierChanged();
}

void ACarpetEditor::DeleteBarrier(int32 Index)
{
    if (Stand || !Pieces().IsValidIndex(Index)) return;
    BeginEdit();
    Pieces().RemoveAt(Index);
    if (Preview && Index < Preview->LeftCount) --Preview->LeftCount;
    if (Overlay) Overlay->ResetSelection();
    BarrierChanged();
}

int32 ACarpetEditor::InsertRail(const FCarpetBarrier& Piece)
{
    // Preserve the two ordered chains, including an empty side after deletion.
    int32 At = 0;
    bool bLeft = true;
    double Best = DBL_MAX;
    for (int32 Side : {1, 2})
    {
        const auto Run = CarpetRail::FRun::ForSide(Side == 1, Preview->LeftCount, Preview->Rails.Num(), Layout.Sketch.bClosed);
        auto Consider = [&](int32 I, double Distance)
        {
            if (Distance < Best) { Best = Distance; At = I; bLeft = Side == 1; }
        };
        if (Run.Begin == Run.End)
        {
            double Distance;
            Geometry.Paths[Side].NearestKey(Piece.Position, Distance);
            Consider(Run.Begin, Distance);
        }
        else
        {
            for (int32 I = Run.Begin; I <= Run.End; ++I)
            {
                if (I == Run.End && Run.bClosed) break;
                // The user can rotate after placement. Score the opening
                // independently of the new rail's initial heading.
                const int32 Previous = Run.Previous(I);
                const double Chord = (Piece.Point(1) - Piece.Point(0)).Size();
                if (Previous != INDEX_NONE && I < Run.End)
                {
                    const auto A = Preview->Rails[Previous].Point(1), B = Preview->Rails[I].Point(0);
                    const auto Anchor = Piece.IsBend() ? A : (A + B) * .5;
                    Consider(I, (Anchor - Piece.Position).Size() + FMath::Abs((B - A).Size() - Chord));
                }
                else
                {
                    const auto End = Previous == INDEX_NONE ? Preview->Rails[I].Point(0) : Preview->Rails[Previous].Point(1);
                    const double Reach = Piece.IsBend() ? (Previous == INDEX_NONE ? Chord : 0.) : Chord * .5;
                    Consider(I, FMath::Abs((End - Piece.Position).Size() - Reach));
                }
            }
        }
    }
    Preview->Rails.Insert(Piece, At);
    if (bLeft) ++Preview->LeftCount;
    return At;
}

void ACarpetEditor::ValidatePreview()
{
    // Fit and validate against the proposed rails. The installed jump mesh
    // stays untouched until Apply, including during preview undo and cancel.
    auto& Candidate = Preview->Candidate;
    Candidate = Layout;
    Candidate.Barriers.RemoveAll([](const FCarpetBarrier& B) { return !B.IsDot() && !B.IsMounted(); });
    const int32 Kept = Candidate.Barriers.Num();
    Candidate.Barriers.Append(Preview->Rails);
    for (auto& Jump : Candidate.Jumps)
        FJumpGeometry::FitToRails(Jump,Preview->Rails,Layout.Room);
    FJumpGeometry::ResolveMounts(Candidate);
    auto& V = Preview->Validation;
    V.Validate(Preview->Rails, Preview->LeftCount, Candidate, Geometry);
    auto& Check = Preview->JumpCheck;
    Check.Validate(Candidate, Geometry);
    for (const int32 K : Check.Barriers)
    {
        const int32 I = K < Kept ? INDEX_NONE : K-Kept;
        if (I != INDEX_NONE) V.Invalid.Add(I);
        ++V.RampHits;
        V.Conflicts.Add({I,Candidate.Barriers[K].Position});
    }
    if (Check.Barriers.IsEmpty()) for (const int32 K : Check.Invalid)
    {
        ++V.RampHits;
        V.Conflicts.Add({INDEX_NONE,Candidate.Jumps[K].Position});
    }
    Preview->ConflictIndex = INDEX_NONE;
}

void ACarpetEditor::PreviewRails()
{
    if (Stand || Preview || Geometry.Paths[1].Points.Num() < 2 || Geometry.Paths[2].Points.Num() < 2) return;
    Preview.Emplace();
    Preview->SavedPan = Pan;
    Preview->SavedZoom = Zoom;
    if (Overlay) Overlay->SelectRails();
    Rails->SetVisibility(false);
    if (Layout.Jumps.ContainsByPredicate([](const FCarpetJump& J) { return J.bFillLane; }))
    {
        Ramps->SetVisibility(false);
        JumpTape->SetVisibility(false);
        RedFaces->SetVisibility(false);
        Dots->SetVisibility(false);
    }
    CarpetRail::Fit(Geometry.Paths[1].Points, -CarpetRail::Width * .5, Layout.Sketch.bClosed, Preview->Rails);
    Preview->LeftCount = Preview->Rails.Num();
    CarpetRail::Fit(Geometry.Paths[2].Points, CarpetRail::Width * .5, Layout.Sketch.bClosed, Preview->Rails);
    ConnectEdges();
}

void ACarpetEditor::ConnectEdges()
{
    auto Items = MakeArrayView(Preview->Rails);
    CarpetRail::Connect(Items.Left(Preview->LeftCount), Layout.Sketch.bClosed, Layout.Room);
    CarpetRail::Connect(Items.RightChop(Preview->LeftCount), Layout.Sketch.bClosed, Layout.Room);
    ValidatePreview();
}

void ACarpetEditor::ConnectRails()
{
    if (!Preview || Stand) return;
    BeginEdit();
    ConnectEdges();
    for (int32 I = 0; I < 20 && !Preview->Validation.Overlaps.IsEmpty(); ++I)
    {
        CarpetRail::Separate(Preview->Rails, Preview->LeftCount, Layout.Sketch.bClosed, Preview->Validation.Overlaps);
        ConnectEdges();
    }
}

void ACarpetEditor::NextConflict()
{
    if (!Preview || Preview->Validation.IsValid()) return;
    Preview->ConflictIndex = (Preview->ConflictIndex + 1) % Preview->Validation.Conflicts.Num();
    const auto& Conflict = Preview->Validation.Conflicts[Preview->ConflictIndex];
    if (Overlay) Overlay->SelectRails(Conflict.Piece);
    Pan = Conflict.Focus;
    Zoom = FMath::Clamp(Layout.Room.GetMax() / 550., 1., 12.);
}

void ACarpetEditor::FinishPreview()
{
    Rails->SetVisibility(true);
    Ramps->SetVisibility(true);
    JumpTape->SetVisibility(true);
    RedFaces->SetVisibility(true);
    Dots->SetVisibility(true);
    Pan = Preview->SavedPan;
    Zoom = Preview->SavedZoom;
    Preview.Reset();
    if (Overlay) Overlay->ResetSelection();
}

void ACarpetEditor::CancelPreview()
{
    if (Preview) FinishPreview();
}

bool ACarpetEditor::CanApplyRails() const
{
    return !Stand && Preview && !Preview->Rails.IsEmpty() && Preview->Validation.IsValid();
}

void ACarpetEditor::ApplyRails()
{
    if (!Preview || Stand) return;
    ValidatePreview();
    if (!CanApplyRails()) return;
    auto Replacement = MoveTemp(Preview->Candidate.Barriers);
    FinishPreview();
    BeginEdit();
    Layout.Barriers = MoveTemp(Replacement);
    Layout.FittedEdges = EdgeSignature();
    BarrierChanged();
}

TOptional<double> ACarpetEditor::RailClearance(FVector2D Position) const
{
    double Distance;
    const auto Section = Geometry.Measure(Geometry.Paths[0].NearestKey(Position, Distance));
    if (!Section) return {};
    const auto Mid = (Section->Left + Section->Right) * .5;
    const auto Axis = (Section->Right - Section->Left).GetSafeNormal();
    double Negative = DBL_MAX, Positive = DBL_MAX;
    auto Measure = [&](const CarpetRail::FRectangle& Box) {
        double Near, Far;
        if (!Box.Clip(Mid, Axis, Near, Far)) return false;
        if (Near <= 0 && Far >= 0) return true;
        if (Far < 0) Negative = FMath::Min(Negative, -Far);
        else Positive = FMath::Min(Positive, Near);
        return false;
    };
    const auto& Course = Preview ? Preview->Candidate : Layout;
    if (Course.AnyInsideRail([&](FVector2D A, FVector2D B) { return Measure(CarpetRail::Segment(A,B)); }))
        return 0.;
    for (const auto& B : Course.Barriers)
    {
        if (B.IsDot()) continue;
        const CarpetRail::FShape Shape(B);
        if (Shape.Boxes.ContainsByPredicate(Measure)) return 0.;
    }
    if (Negative == DBL_MAX || Positive == DBL_MAX) return {};
    return Negative + Positive;
}
