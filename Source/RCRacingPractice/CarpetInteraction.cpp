#include "CarpetOverlay.h"
#include "CarpetEditor.h"
#include "PracticeUI.h"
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
    return Editor->ViewCenter() + (FVector2D(G.AbsoluteToLocal(E.GetScreenSpacePosition())) - Size * .5) *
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
    if (Editor.IsValid() && !Editor->Stand && (Dialog==EDialog::Help || Dialog==EDialog::Summary || Dialog==EDialog::Profile) && E.GetKey()==EKeys::Escape)
    {
        Show(EDialog::None);
        return FReply::Handled();
    }
    if (!Editor.IsValid() || Editor->Stand || Dialog != EDialog::None || Drag != EDrag::None) return FReply::Unhandled();
    if (E.IsControlDown() && E.GetKey() == EKeys::Z) Editor->Undo();
    else if (E.IsControlDown() && E.GetKey() == EKeys::Y) Editor->Redo();
    else if (E.IsControlDown() && E.GetKey() == EKeys::S) Editor->SaveLayout(TEXT(""));
    else if (bTiming && E.GetKey() == EKeys::Delete)
    {
        if (bSectors) Editor->DeleteSectorLine(Selected);
        else Editor->DeleteTimingLoop();
    }
    else if (bSection && E.GetKey() == EKeys::Delete && Editor->Layout.Sketch.bHasSection)
    {
        Editor->BeginEdit();
        Editor->Layout.Sketch.bHasSection=false;
        Editor->Layout.Sketch.SectionStart=FVector2D::ZeroVector;
        Editor->Layout.Sketch.SectionYaw=0.;
    }
    else if (bTiming && E.GetKey() == EKeys::R && Editor->TimingLoop)
    {
        if (!E.IsRepeat()) Editor->ReverseTimingLoop();
    }
    else if (E.GetKey() == EKeys::Delete && Selected != INDEX_NONE)
    {
        if (bJumps) Editor->DeleteJump(Selected);
        else if (EditingBarriers()) Editor->DeleteBarrier(Selected);
        else Editor->DeleteHandle(Path, Selected);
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
        if (bSection)
        {
            Editor->MarkSection(Cursor, Editor->Layout.Sketch.SectionYaw);
            Drag = EDrag::Section;
            return FReply::Handled().SetUserFocus(AsShared()).CaptureMouse(AsShared());
        }
        if (bSectors)
        {
            Selected = INDEX_NONE;
            double Best = HandleRadius(G, Editor->ViewWidth);
            if (Editor->TimingLoop)
                for (const auto& Split : Editor->TimingLoop->Sectors)
                {
                    const auto Closest = FMath::ClosestPointOnSegment2D(Cursor, Split.Line.Left, Split.Line.Right);
                    const double Distance = FVector2D::Distance(Cursor, Closest);
                    if (Distance < Best) { Best = Distance; Selected = Split.EditorIndex; }
                }
            if (Selected == INDEX_NONE)
            {
                Selected = Editor->PlaceSectorLine(Cursor);
                if (Selected == INDEX_NONE)
                {
                    Editor->Notice = TEXT("Place the loop first, then choose a clear part of the lane");
                    return FReply::Handled().SetUserFocus(AsShared());
                }
                bChanged = true;
            }
            Drag = EDrag::Handle;
            return FReply::Handled().SetUserFocus(AsShared()).CaptureMouse(AsShared());
        }
        if (bTiming)
        {
            if (!Editor->PlaceTimingLoop(Cursor, Editor->Layout.Sketch.bReverseLoop))
                Editor->Notice = TEXT("Choose a closed lane clear of other timing lines");
            return FReply::Handled().SetUserFocus(AsShared());
        }
        if (bJumps)
        {
            if (bSettingApproach && JumpSelected())
            {
                Editor->SetApproach(Selected, Cursor, Editor->Layout.Jumps[Selected].Yaw);
                bSettingApproach = false;
                Drag = EDrag::Approach;
            }
            else
            {
                Selected = JumpAt(Cursor);
                if (Selected == INDEX_NONE)
                {
                    Selected = Editor->PlaceJump(JumpKind, Cursor, bRightCorner);
                    bChanged = true;
                }
                if (!JumpSelected()) return FReply::Handled();
                Grab = Editor->Layout.Jumps[Selected].Position - Cursor;
                Drag = EDrag::Handle;
            }
            return FReply::Handled().SetUserFocus(AsShared()).CaptureMouse(AsShared());
        }
        if (EditingBarriers())
        {
            Selected = INDEX_NONE;
            double Best = HandleRadius(G, Editor->ViewWidth);
            const auto& Items = Editor->Pieces();
            for (int32 I = 0; I < Items.Num(); ++I)
            {
                if (Items[I].IsDot() != (BarrierMode == EBarrierMode::Dots)) continue;
                const double D = CarpetRail::FShape(Items[I]).Distance(Cursor);
                if (D < Best) { Best = D; Selected = I; }
            }
            if (Selected == INDEX_NONE)
            {
                const auto Type = BarrierMode == EBarrierMode::Dots ? EBarrierKind::Dot : PieceKind;
                Selected = Editor->PlaceBarrier(int32(Type), Cursor, 0, false);
                if (Selected == INDEX_NONE) return FReply::Handled();
                bChanged = true;
            }
            Grab = Items[Selected].Position - Cursor;
            Drag = EDrag::Handle;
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
    if (!Editor.IsValid() || Editor->Stand || Dialog != EDialog::None || bStart || bTiming || bSection || EditingBarriers() ||
        E.GetEffectingButton() != EKeys::LeftMouseButton) return OnMouseButtonDown(G, E);
    if (bJumps)
    {
        if (bSettingApproach) return OnMouseButtonDown(G, E);
        Selected = JumpAt(World(G, E));
        if (JumpSelected()) Show(EDialog::Profile);
        return FReply::Handled();
    }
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
    if (Drag == EDrag::Section && !Cursor.Equals(Grab,.01))
        Editor->Layout.Sketch.SectionYaw = FVector(Cursor-Grab,0).Rotation().Yaw;
    if (Drag == EDrag::Heading && !Cursor.Equals(Grab, .01))
    {
        Editor->AimStart(FVector(Cursor - Grab, 0).Rotation().Yaw);
    }
    if (Drag == EDrag::Approach && JumpSelected() && !Cursor.Equals(Grab, .01))
        Editor->AimApproach(Selected, FVector(Cursor - Grab, 0).Rotation().Yaw);
    if (Drag == EDrag::Handle && bSectors)
    {
        if (!Cursor.Equals(Grab,.01) && Editor->MoveSectorLine(Selected, Cursor, !bChanged))
        {
            Grab = Cursor;
            bChanged = true;
        }
        return FReply::Handled();
    }
    if (Drag == EDrag::Handle && bJumps)
    {
        if (JumpSelected() && !Editor->Layout.Jumps[Selected].Position.Equals(Cursor + Grab, .01))
        {
            Editor->MoveJump(Selected, Cursor + Grab, !bChanged);
            bChanged = true;
        }
        return FReply::Handled();
    }
    if (Drag == EDrag::Handle && EditingBarriers())
    {
        const auto& Items = Editor->Pieces();
        if (Items.IsValidIndex(Selected) && !Items[Selected].Position.Equals(Cursor + Grab, .01))
        {
            Editor->MoveBarrier(Selected, Cursor + Grab, !bChanged);
            bChanged = true;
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
        const auto& Layout = Editor->Preview ? Editor->Preview->Candidate : Editor->Layout;
        const auto& JumpCheck = Editor->Preview ? Editor->Preview->JumpCheck : Editor->JumpCheck;
        const auto& Geometry = Editor->Geometry;
        const FVector2D Size = G.GetLocalSize();
        const double Scale = Size.X / Editor->ViewWidth;
        const FVector2D Center = Editor->ViewCenter();
        auto Screen = [&](FVector2D P) { return FVector2f((P - Center) * Scale + Size * .5); };
        auto Line = [&](const TArray<FVector2D>& Points, FLinearColor Color, float Weight) {
            if (Points.Num() < 2) return;
            TArray<FVector2f> Vertices;
            for (auto P : Points) Vertices.Add(Screen(P));
            FSlateDrawElement::MakeLines(Out, Layer, G.ToPaintGeometry(), Vertices, ESlateDrawEffect::None, Color, true, Weight);
        };
        auto Dot = [&](FVector2D P, FLinearColor Color, float Radius) {
            const FVector2f R(Radius, Radius);
            FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(R * 2, FSlateLayoutTransform(Screen(P) - R)),
                FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, Color);
        };
        const FVector2D Half = Layout.Room * .5;
        double Step = CmPerFoot;
        while (Step * Scale < 7 && FMath::IsFinite(Step * 5)) Step *= 5;
        for (int32 Axis : {0, 1})
        {
            const double Min = FMath::Max(-Half[Axis], Center[Axis] - Size[Axis] / (2 * Scale));
            const double Max = FMath::Min(Half[Axis], Center[Axis] + Size[Axis] / (2 * Scale));
            for (int32 I = FMath::Max(0, FMath::FloorToInt((Min + Half[Axis]) / Step)); I * Step <= Max + Half[Axis]; ++I)
            {
                FVector2D A = -Half, B = Half;
                A[Axis] = B[Axis] = I * Step - Half[Axis];
                Line({A, B}, FLinearColor(.74f, .86f, 1, I % 5 ? .13f : .36f), I % 5 ? .65f : 1.f);
            }
        }
        const FVector2D Corner(Half.X, -Half.Y);
        Line({-Half, Corner, Half, -Corner, -Half}, FLinearColor::White, 1.6f);
        const FLinearColor Colors[] = {{.15f, .84f, 1}, {1, .48f, .10f}, {.34f, 1, .46f}};
        ++Layer;
        for (int32 K : {0, 1, 2})
        {
            const bool Active = !bTiming && !bSection && !bJumps && !EditingBarriers() && !bStart && K == int32(Path);
            Line(Geometry.Paths[K].Points, Colors[K], Active ? 2.5f : 1.2f);
            for (int32 I = 0; I < Geometry.Paths[K].Handles.Num(); ++I)
            {
                const FVector2D P = Geometry.Paths[K].Handles[I];
                Dot(P, FLinearColor::Black, Active ? 6 : 4);
                Dot(P, Active && Selected == I ? FLinearColor::Yellow : Colors[K], Active ? 5 : 3);
            }
        }
        auto DrawPiece = [&](const FCarpetBarrier& B, bool Invalid, bool Chosen) {
            const auto Color = Invalid ? FLinearColor::Red : Chosen ? FLinearColor::Yellow :
                B.IsDot() ? FLinearColor::Green : FLinearColor::White;
            if (B.IsDot())
            {
                TArray<FVector2D> Circle;
                for (int32 I = 0; I <= 24; ++I)
                    Circle.Add(B.Position + FVector2D(CarpetRail::DotRadius, 0).GetRotated(I * 15.));
                Line(Circle, Color, 2);
                Dot(B.Position, Color, 3);
            }
            else Line(B.Points(), Color, FMath::Max(2., CarpetRail::Width * Scale));
            if (Chosen) Dot(B.Point(.5), FLinearColor::Yellow, 4);
        };
        const auto& Items = Editor->Pieces();
        const auto& Invalid = Editor->Preview ? Editor->Preview->Validation.Invalid : Editor->DriveCheck.Invalid;
        for (int32 I = 0; I < Items.Num(); ++I)
            DrawPiece(Items[I], Invalid.Contains(I) || (!Editor->Preview && Editor->JumpCheck.Barriers.Contains(I)), EditingBarriers() && Selected == I);
        if (Editor->Preview)
        {
            for (int32 I = 0; I < Layout.Barriers.Num(); ++I)
                if (Layout.Barriers[I].IsDot() || Layout.Barriers[I].IsMounted())
                    DrawPiece(Layout.Barriers[I], JumpCheck.Barriers.Contains(I), false);
            for (const auto& Gap : Editor->Preview->Validation.Gaps)
            {
                Dot(Gap.From, FLinearColor::Red, 4);
                Dot(Gap.To, FLinearColor::Red, 4);
            }
        }
        double Distance;
        const auto Width = Geometry.Measure(Geometry.Paths[0].NearestKey(Cursor, Distance));
        if (Width && Distance < Layout.Lane) Line({Width->Left, Width->Right}, FLinearColor::White, 1.4f);
        ++Layer;
        for (int32 I = 0; I < Layout.Jumps.Num(); ++I)
        {
            const auto& J = Layout.Jumps[I];
            const FJumpGeometry Shape(J);
            const bool Chosen = bJumps && Selected == I;
            const auto Color = JumpCheck.Invalid.Contains(I) ? FLinearColor::Red :
                Chosen ? FLinearColor::Yellow : FLinearColor(.46f, .75f, 1.f);
            for (const auto& S : Shape.Surfaces) Line(S.Area.Outline(), Color, Chosen ? 3 : 2);
            if (J.Type == ECarpetJumpType::Double)
                for (const auto& S : Shape.Surfaces)
                {
                    const double Peak = S.Chords[0].X < 0 ? 0. : J.Profile.Gap;
                    const double U = (Peak-S.Chords[0].X)/(S.Chords.Last().X-S.Chords[0].X);
                    Line({S.Area.Point(U,0), S.Area.Point(U,1)}, Color, 2);
                }
            if (!Shape.InsideRail.IsEmpty())
                Line(Shape.InsideRail, FLinearColor::White, FMath::Max(2.,CarpetRail::Width*Scale));
            Dot(J.Position, J.Attachment.bAttached ? FLinearColor::Green : Color, 4);
            const auto Tip = Shape.Path.Last();
            const auto Dir = (Tip-Shape.Path.Last(1)).GetSafeNormal();
            Line(Shape.Path, Color, 2);
            Line({Tip-Dir.GetRotated(32)*18, Tip, Tip-Dir.GetRotated(-32)*18}, Color, 2);
            if (Chosen && J.Approach.bSet)
            {
                const auto Body = CarpetRail::Buggy(J.Spawn());
                const auto Ink = FJumpValidation::ApproachError(Layout, I).IsEmpty() ? FLinearColor::Green : FLinearColor::Red;
                const auto A = Body.Forward * Body.Half.X, B = Body.Side() * Body.Half.Y, P = Body.Center;
                Line({P-A-B,P+A-B,P+A+B,P-A+B,P-A-B}, Ink, 2);
                Line({P,P+A*2,P+A*1.5+B*.5,P+A*2,P+A*1.5-B*.5}, Ink, 2);
            }
        }
        if (Layout.Sketch.bHasSection)
        {
            const auto Pose = Editor->SectionPose();
            const auto Body = CarpetRail::Buggy(Pose);
            const FVector2D P=Body.Center, A=Body.Forward*Body.Half.X, B=Body.Side()*Body.Half.Y;
            const FLinearColor Ink = FJumpValidation::PoseError(Layout,Pose).IsEmpty() ?
                FLinearColor(.48f,.72f,1.f) : FLinearColor::Red;
            Line({P-A-B,P+A-B,P+A+B,P-A+B,P-A-B}, Ink, 2);
            Line({P,P+A*2.5,P+A*1.7+B,P+A*2.5,P+A*1.7-B}, Ink, 3);
        }
        if (Editor->TimingLoop)
        {
            const auto& Gate = Editor->TimingLoop.GetValue();
            const FVector2D Dir = Gate.Forward, Side(-Dir.Y, Dir.X), Tip = Gate.Center + Dir*60;
            const FLinearColor Ink(1.f,.36f,.86f);
            Line({Gate.Line.Left,Gate.Line.Right}, Ink, 4);
            Line({Gate.Center,Tip,Tip-Dir*18+Side*14,Tip,Tip-Dir*18-Side*14}, Ink, 3);
            for (int32 I=0; I<Gate.Sectors.Num(); ++I)
            {
                const auto& Split = Gate.Sectors[I];
                const FLinearColor Color = bSectors && Selected == Split.EditorIndex ?
                    FLinearColor::Yellow : FLinearColor(.38f,1.f,.84f);
                Line({Split.Line.Left,Split.Line.Right}, Color, 3);
                const auto Label = FString::Printf(TEXT("S%d"),I+1);
                const float TextScale = PracticeUI::ControlScale(G, 840);
                const FVector2f HalfLabel(5.f*Label.Len()*TextScale,10.f*TextScale), Padding(4,3);
                const auto TopLeft = Screen(Split.Center)-HalfLabel;
                // Slate can batch boxes before lines on a shared layer.
                FSlateDrawElement::MakeBox(Out, Layer+1, G.ToPaintGeometry((HalfLabel+Padding)*2.f,
                    FSlateLayoutTransform(TopLeft-Padding)), FCoreStyle::Get().GetBrush("WhiteBrush"),
                    ESlateDrawEffect::None, FLinearColor::Black);
                FSlateDrawElement::MakeText(Out, Layer+2, G.ToPaintGeometry(HalfLabel*2.f,
                    FSlateLayoutTransform(TopLeft)), Label, FCoreStyle::GetDefaultFontStyle("Bold",FMath::RoundToInt(12*TextScale)),
                    ESlateDrawEffect::None, Color);
            }
        }
        if (Layout.Sketch.bHasStart)
        {
            const FVector2D P = Layout.Sketch.Start;
            const auto Body = CarpetRail::Buggy(Layout.Sketch);
            const auto Dir = Body.Forward, Side = Body.Side();
            const auto A = Dir * Body.Half.X + Side * Body.Half.Y, B = Dir * Body.Half.X - Side * Body.Half.Y;
            const auto Color = (Editor->DriveCheck.bStartBlocked || Editor->JumpCheck.bStartBlocked) ? FLinearColor::Red : FLinearColor::Yellow;
            Line({P-A, P-B, P+A, P+B, P-A}, Color, 2);
            const FVector2D Tip = P + Dir * 38;
            Line({P, Tip, Tip - Dir*9 + Side*7, Tip, Tip - Dir*9 - Side*7}, Color, 2);
        }
        Layer += 3;
        for (FVector2D P : Geometry.Conflicts)
        {
            const FVector2D A = FVector2D(8, 8) / Scale, B = FVector2D(8, -8) / Scale;
            Line({P-A, P+A}, FLinearColor::Red, 3);
            Line({P-B, P+B}, FLinearColor::Red, 3);
        }
    }
    return SCompoundWidget::OnPaint(Args, G, Clip, Out, Layer + 1, Style, bEnabled);
}
