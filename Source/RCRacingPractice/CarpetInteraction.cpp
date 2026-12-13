#include "CarpetOverlay.h"
#include "CarpetEditor.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"

namespace
{
    double HandleRadius(const FGeometry& View, double Width)
    {
        return 9 * Width / View.GetLocalSize().X;
    }

    int32 HandleAt(const FCarpetPathSamples& Curve, FVector2D Point, double Radius)
    {
        int32 Hit = INDEX_NONE;
        for (int32 I = 0; I < Curve.Handles.Num(); ++I)
        {
            const double D = FVector2D::Distance(Point, Curve.Handles[I]);
            if (D <= Radius) { Radius = D; Hit = I; }
        }
        return Hit;
    }
}

FVector2D SCarpetOverlay::World(const FGeometry& G, const FPointerEvent& E) const
{
    const FVector2D Size = G.GetLocalSize();
    return Editor->Pan + (FVector2D(G.AbsoluteToLocal(E.GetScreenSpacePosition())) - Size * .5) *
        (Editor->ViewWidth / Size.X);
}

FReply SCarpetOverlay::OnKeyChar(const FGeometry&, const FCharacterEvent& E)
{
    // Use the typed character so the shortcut follows the keyboard layout.
    if (E.GetCharacter() != TEXT('?') || !Editor.IsValid() || Editor->Stand || Drag != EDrag::None ||
        (Dialog != EDialog::None && Dialog != EDialog::Help)) return FReply::Unhandled();
    if (!E.IsRepeat()) Show(Dialog == EDialog::Help ? EDialog::None : EDialog::Help);
    return FReply::Handled();
}

FReply SCarpetOverlay::OnKeyDown(const FGeometry&, const FKeyEvent& E)
{
    if (!Editor.IsValid() || Editor->Stand || Dialog != EDialog::None || Drag != EDrag::None) return FReply::Unhandled();
    if (E.IsControlDown() && E.GetKey() == EKeys::Z) Editor->Undo();
    else if (E.IsControlDown() && E.GetKey() == EKeys::Y) Editor->Redo();
    else if (E.IsControlDown() && E.GetKey() == EKeys::S) Editor->SaveLayout(TEXT(""));
    else if (E.GetKey() == EKeys::Delete && Selected != INDEX_NONE)
    {
        if (BarrierMode && Editor->Layout.Barriers.IsValidIndex(Selected)) {
            Editor->BeginEdit(); Editor->Layout.Barriers.RemoveAt(Selected); Editor->RebuildBarriers();
        } else if (!BarrierMode) Editor->DeleteHandle(Path, Selected);
        ResetSelection();
    }
    else return FReply::Unhandled();
    return FReply::Handled();
}

FReply SCarpetOverlay::OnMouseButtonDown(const FGeometry& G, const FPointerEvent& E)
{
    if (!Editor.IsValid() || Editor->Stand) return FReply::Unhandled();
    if (Dialog != EDialog::None || Drag != EDrag::None) return FReply::Handled();
    Cursor = World(G, E);
    Grab = Cursor;
    bChanged = false;
    if (E.GetEffectingButton() == EKeys::MiddleMouseButton) Drag = EDrag::Pan;
    else if (E.GetEffectingButton() == EKeys::LeftMouseButton)
    {
        if (Editor->bRailPreview) return FReply::Handled();
        if (BarrierMode)
        {
            Selected=INDEX_NONE;
            double Best=HandleRadius(G,Editor->ViewWidth)+5;
            auto& Items=Editor->Layout.Barriers;
            for (int32 I=0;I<Items.Num();++I) {
                const auto& B=Items[I];
                if ((B.Kind==5)!=(BarrierMode==2)) continue;
                const auto P=B.Points();
                double D=B.Kind==5 ? FMath::Max(0.,(Cursor-B.Position).Size()-15) : DBL_MAX;
                for (int32 J=1;J<P.Num();++J) D=FMath::Min(D,double(FMath::PointDistToSegment(FVector(Cursor,0),FVector(P[J-1],0),FVector(P[J],0))));
                if (D<Best) { Best=D; Selected=I; }
            }
            if (Selected==INDEX_NONE) {
                Selected = Editor->PlaceBarrier(BarrierMode == 2 ? 5 : PieceKind, Cursor, 0, false);
                if (Selected == INDEX_NONE) return FReply::Handled();
                bChanged = true;
            }
            Grab=Items[Selected].Position-Cursor; Drag=EDrag::Handle;
            return FReply::Handled().SetUserFocus(AsShared()).CaptureMouse(AsShared());
        }
        const auto& Curve = Editor->Geometry.Path(Path);
        const double Radius = HandleRadius(G, Editor->ViewWidth);
        Selected = INDEX_NONE;
        if (bStart)
        {
            Editor->PlaceStart(Cursor, Editor->Layout.Sketch.Yaw);
            Drag = EDrag::Heading;
        }
        else
        {
            Selected = HandleAt(Curve, Cursor, Radius);
            if (Selected == INDEX_NONE)
            {
                if (Path == ECarpetPath::Center && Editor->Layout.Sketch.bClosed)
                    return FReply::Handled().SetUserFocus(AsShared());
                double Distance;
                Curve.NearestKey(Cursor, Distance);
                // Wait for the second click when pointing at an existing segment.
                if (Distance <= Radius) return FReply::Handled().SetUserFocus(AsShared());
                if (Path == ECarpetPath::Center) Editor->AddCenter(Cursor);
                else if (!Editor->Layout.Sketch.Center.IsEmpty()) Editor->InsertHandle(Path, Editor->Layout.Sketch.Edge(Path).Num(), Cursor);
                else return FReply::Handled();
                Selected = Curve.Handles.IndexOfByPredicate([this](FVector2D P) { return P.Equals(Cursor, .01); });
                if (Selected == INDEX_NONE) return FReply::Handled();
                bChanged = true;
            }
            Grab = Curve.Handles[Selected] - Cursor;
            Drag = EDrag::Handle;
        }
    }
    else return FReply::Unhandled();
    return FReply::Handled().SetUserFocus(AsShared()).CaptureMouse(AsShared());
}

FReply SCarpetOverlay::OnMouseButtonDoubleClick(const FGeometry& G, const FPointerEvent& E)
{
    if (!Editor.IsValid() || Editor->Stand || Dialog != EDialog::None || bStart || BarrierMode ||
        E.GetEffectingButton() != EKeys::LeftMouseButton) return OnMouseButtonDown(G, E);
    const auto& Curve = Editor->Geometry.Path(Path);
    const auto P = World(G, E);
    const double Radius = HandleRadius(G, Editor->ViewWidth);
    if (HandleAt(Curve, P, Radius) != INDEX_NONE) return OnMouseButtonDown(G, E);
    // A segment press clears selection. Keep a handle selected if the second
    // press drifted outside its radius during the same double-click.
    if (Curve.Handles.IsValidIndex(Selected)) return FReply::Handled().SetUserFocus(AsShared());
    double Distance;
    const double Key = Curve.NearestKey(P, Distance);
    if (Distance > Radius || FMath::IsNearlyEqual(Key, FMath::RoundToDouble(Key)))
        return OnMouseButtonDown(G, E);
    Editor->InsertHandle(Path, Key, P);
    Selected = FMath::FloorToInt(Key) + 1;
    return FReply::Handled().SetUserFocus(AsShared());
}

FReply SCarpetOverlay::OnMouseButtonUp(const FGeometry&, const FPointerEvent& E)
{
    if (Drag == EDrag::None || E.GetEffectingButton() !=
        (Drag == EDrag::Pan ? EKeys::MiddleMouseButton : EKeys::LeftMouseButton)) return FReply::Unhandled();
    Drag = EDrag::None;
    return FReply::Handled().ReleaseMouseCapture();
}

void SCarpetOverlay::OnMouseCaptureLost(const FCaptureLostEvent&)
{
    Drag = EDrag::None;
}

FReply SCarpetOverlay::OnMouseMove(const FGeometry& G, const FPointerEvent& E)
{
    if (!Editor.IsValid() || Editor->Stand || Dialog != EDialog::None) return FReply::Unhandled();
    Cursor = World(G, E);
    if (Drag == EDrag::Pan) Editor->Pan += Grab - Cursor;
    if (Drag == EDrag::Heading && !Cursor.Equals(Grab, .01))
    {
        Editor->Layout.Sketch.Yaw = FVector(Cursor - Grab, 0).Rotation().Yaw;
    }
    if (Drag == EDrag::Handle && BarrierMode && Editor->Layout.Barriers.IsValidIndex(Selected)) {
        auto& B=Editor->Layout.Barriers[Selected];
        if (!B.Position.Equals(Cursor+Grab,.01)) {
            if (!bChanged) Editor->BeginEdit();
            bChanged=true; B.Position=Cursor+Grab; Editor->RebuildBarriers();
        }
        return FReply::Handled();
    }
    if (Drag == EDrag::Handle && !Editor->Geometry.Path(Path).Handles[Selected].Equals(Cursor + Grab, .01))
    {
        if (!bChanged) Editor->BeginEdit();
        bChanged = true;
        Editor->MoveHandle(Path, Selected, Cursor + Grab);
    }
    return FReply::Handled();
}

FReply SCarpetOverlay::OnMouseWheel(const FGeometry& G, const FPointerEvent& E)
{
    if (!Editor.IsValid() || Editor->Stand || Dialog != EDialog::None || Drag != EDrag::None) return FReply::Unhandled();
    const FVector2D Before = World(G, E);
    Editor->Zoom = FMath::Clamp(Editor->Zoom * FMath::Pow(1.2, E.GetWheelDelta()), .25, 48.);
    Editor->UpdateCamera();
    Editor->Pan += Before - World(G, E);
    Editor->UpdateCamera();
    return FReply::Handled();
}

int32 SCarpetOverlay::OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Clip,
    FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const
{
    if (Editor.IsValid() && !Editor->Stand && Editor->ViewWidth > 0)
    {
        using V = FVector2D;
        const auto& Layout = Editor->Layout;
        const auto& Geometry = Editor->Geometry;
        const V Size = G.GetLocalSize();
        const double Scale = Size.X / Editor->ViewWidth;
        auto Screen = [&](V P) { return FVector2f((P - Editor->Pan) * Scale + Size * .5); };
        auto Line = [&](const TArray<V>& Points, FLinearColor Color, float Weight) {
            if (Points.Num() < 2) return;
            TArray<FVector2f> Vertices;
            for (auto P : Points) Vertices.Add(Screen(P));
            FSlateDrawElement::MakeLines(Out, Layer, G.ToPaintGeometry(), Vertices, ESlateDrawEffect::None, Color, true, Weight);
        };
        auto Dot = [&](V P, FLinearColor Color, float Radius) {
            const FVector2f R(Radius, Radius);
            FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(R * 2, FSlateLayoutTransform(Screen(P) - R)),
                FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, Color);
        };
        const V Half = Layout.Room * .5;
        double Step = CmPerFoot;
        while (Step * Scale < 7 && FMath::IsFinite(Step * 5)) Step *= 5;
        for (int32 Axis : {0, 1})
        {
            const double Min = FMath::Max(-Half[Axis], Editor->Pan[Axis] - Size[Axis] / (2 * Scale));
            const double Max = FMath::Min(Half[Axis], Editor->Pan[Axis] + Size[Axis] / (2 * Scale));
            for (int32 I = FMath::Max(0, FMath::FloorToInt((Min + Half[Axis]) / Step)); I * Step <= Max + Half[Axis]; ++I)
            {
                V A = -Half, B = Half;
                A[Axis] = B[Axis] = I * Step - Half[Axis];
                Line({A, B}, FLinearColor(.74f, .86f, 1, I % 5 ? .13f : .36f), I % 5 ? .65f : 1.f);
            }
        }
        const V Corner(Half.X, -Half.Y);
        Line({-Half, Corner, Half, -Corner, -Half}, FLinearColor::White, 1.6f);
        const FLinearColor Colors[] = {{.15f, .84f, 1}, {1, .48f, .10f}, {.34f, 1, .46f}};
        ++Layer;
        for (int32 K : {0, 1, 2})
        {
            const bool Active = !BarrierMode && !bStart && K == int32(Path);
            Line(Geometry.Paths[K].Points, Colors[K], Active ? 2.5f : 1.2f);
            for (int32 I = 0; I < Geometry.Paths[K].Handles.Num(); ++I)
            {
                const V P = Geometry.Paths[K].Handles[I];
                Dot(P, FLinearColor::Black, Active ? 6 : 4);
                Dot(P, Active && Selected == I ? FLinearColor::Yellow : Colors[K], Active ? 5 : 3);
            }
        }
        const auto& Items=Editor->bRailPreview?Editor->RailPreview:Layout.Barriers;
        TArray<TArray<FVector2D>> BarrierPaths;
        for (const auto& B:Items) BarrierPaths.Add(B.Points());
        for (int32 I=0;I<Items.Num();++I) {
            const auto& B=Items[I]; const auto& P=BarrierPaths[I];
            const FLinearColor Color=Editor->bRailPreview && Editor->PreviewConflicts.Contains(I) ? FLinearColor::Red :
                BarrierMode && Selected==I ? FLinearColor::Yellow :
                B.Kind==5 ? FLinearColor::Green : FLinearColor::White;
            if (B.Kind==5) Dot(B.Position,Color,15*Scale);
            else {
                Line(P,Color, FMath::Max(2.,10*Scale));
                for (auto End : {P[0],P.Last()}) {
                    bool Joined=false;
                    for (int32 J=0;J<Items.Num();++J) if (I!=J && Items[J].Kind!=5) {
                        const auto& Q=BarrierPaths[J];
                        if ((End-Q[0]).Size()<1 || (End-Q.Last()).Size()<1) Joined=true;
                    }
                    if (!Joined) Dot(End,FLinearColor::Red,3);
                }
            }
            const auto H=Layout.Room*.5;
            for (auto V:P) if (FMath::Abs(V.X)+5>H.X || FMath::Abs(V.Y)+5>H.Y)
                Dot(V,FLinearColor::Red,6);
        }
        double Distance;
        const auto Width = Geometry.Measure(Geometry.Paths[0].NearestKey(Cursor, Distance));
        if (Width && Distance < Layout.Lane) Line({Width->Left, Width->Right}, FLinearColor::White, 1.4f);
        ++Layer;
        if (Layout.Sketch.bHasStart)
        {
            const V P = Layout.Sketch.Start;
            const V Dir = V(1, 0).GetRotated(Layout.Sketch.Yaw), Side(-Dir.Y, Dir.X);
            const V A = Dir * 18 + Side * 12.5, B = Dir * 18 - Side * 12.5;
            Line({P-A, P-B, P+A, P+B, P-A}, FLinearColor::Yellow, 2);
            const V Tip = P + Dir * 38;
            Line({P, Tip, Tip - Dir*9 + Side*7, Tip, Tip - Dir*9 - Side*7}, FLinearColor::Yellow, 2);
        }
        ++Layer;
        for (V P : Geometry.Conflicts)
        {
            const V A = V(8, 8) / Scale, B = V(8, -8) / Scale;
            Line({P-A, P+A}, FLinearColor::Red, 3);
            Line({P-B, P+B}, FLinearColor::Red, 3);
        }
    }
    return SCompoundWidget::OnPaint(Args, G, Clip, Out, Layer + 1, Style, bEnabled);
}
