#include "CarpetOverlay.h"
#include "CarpetEditor.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
    using Point = FVector2D;

    struct FProfileView
    {
        Point Origin, Scale;
        double SideWidth = 0;
        Point PlanOrigin = Point::ZeroVector;
        double PlanScale = 1;

        FProfileView(Point Size, const FCarpetJump& J, const FJumpGeometry& G)
        {
            const bool bCorner = J.Type == ECarpetJumpType::CornerTabletop;
            SideWidth = bCorner ? Size.X*.67 : Size.X;
            const auto& First = G.Sections[0];
            const double Start = First[0].X;
            const double End = G.Sections[1].IsEmpty() ? First.Last().X : G.Sections[1].Last().X;
            double Height = 0;
            for (const auto& Section : G.Sections)
                for (auto P : Section) Height = FMath::Max(Height, P.Y);
            // Equal horizontal and vertical units. In particular a 5° drop
            // looks like 5° regardless of the available dialog height.
            const double Fit = FMath::Min(FMath::Max(1., SideWidth-48)/(End-Start),
                FMath::Max(1., Size.Y-72)/Height);
            Scale = {Fit, -Fit};
            Origin = {(SideWidth - (Start+End)*Fit)*.5, (Size.Y + Height*Fit)*.5};
            if (!bCorner) return;
            FBox2D Bounds(ForceInit);
            for (const auto& Area : G.Footprints)
                for (auto P : Area.Outline()) Bounds += Local(J, P);
            const auto Extent = Bounds.GetSize();
            PlanScale = FMath::Min(FMath::Max(1.,Size.X-SideWidth-36)/Extent.Y, FMath::Max(1.,Size.Y-70)/Extent.X);
            const auto Mid = Bounds.GetCenter();
            PlanOrigin = Point((SideWidth+Size.X)*.5, Size.Y*.5) - Point(Mid.Y,-Mid.X)*PlanScale;
        }

        static Point Local(const FCarpetJump& J, Point World) { return (World-J.Position).GetRotated(-J.Yaw); }
        Point Pixel(Point P) const { return Origin + P*Scale; }
        Point Plan(Point P) const { return PlanOrigin + Point(P.Y,-P.X)*PlanScale; }
        Point Unproject(Point P, bool bPlan) const
        {
            if (!bPlan) return (P-Origin)/Scale;
            const auto Q = (P-PlanOrigin)/PlanScale;
            return {-Q.Y,Q.X};
        }
    };

    class SJumpGraph : public SLeafWidget
    {
    public:
        SLATE_BEGIN_ARGS(SJumpGraph) {}
            SLATE_ARGUMENT(FCarpetJump*, Draft)
            SLATE_ARGUMENT(FJumpValidation*, Check)
            SLATE_ARGUMENT(TWeakObjectPtr<ACarpetEditor>, Editor)
            SLATE_EVENT(FSimpleDelegate, OnEdit)
        SLATE_END_ARGS()

        void Construct(const FArguments& Args)
        {
            Jump = Args._Draft;
            Check = Args._Check;
            Editor = Args._Editor;
            Edit = Args._OnEdit;
        }

        virtual FVector2D ComputeDesiredSize(float) const override { return {650, 200}; }

        enum class EHandle { None, Toe, Lip, Back, Front, Peak, Exit, Turn, RailBase, RailEnd };
        struct FHandle
        {
            EHandle Kind;
            Point Position;
            bool bPlan = false;
            Point Pixel(const FProfileView& View) const { return bPlan ? View.Plan(Position) : View.Pixel(Position); }
        };

        TArray<FHandle> Handles(const FJumpGeometry& G) const
        {
            if (Jump->Type == ECarpetJumpType::DropOff)
                return {{EHandle::Toe, {-Jump->Drop.Length,0}}, {EHandle::Lip, {0,Jump->Drop.Rise}}};
            if (Jump->Type == ECarpetJumpType::CornerTabletop)
            {
                const auto& C = Jump->Corner;
                TArray<FHandle> Points = {{EHandle::Toe, {-C.EntryLength,0}}, {EHandle::Lip, {0,C.Height}},
                    {EHandle::Peak, {G.DeckTravel,C.Height}}, {EHandle::Exit, {G.DeckTravel+C.ExitLength,0}},
                    {EHandle::Turn, FProfileView::Local(*Jump,G.Path.Last()), true}};
                if (!G.InsideRail.IsEmpty())
                {
                    Points.Add({EHandle::RailBase,FProfileView::Local(*Jump,G.InsideRail[0]),true});
                    Points.Add({EHandle::RailEnd,FProfileView::Local(*Jump,G.InsideRail.Last()),true});
                }
                return Points;
            }
            const auto& P = Jump->Profile;
            return {{EHandle::Toe, {-P.TakeoffLength,0}}, {EHandle::Lip, {0,P.TakeoffHeight}},
                {EHandle::Back, {P.BackRun(),0}}, {EHandle::Front, {P.Gap-P.FrontRun(),0}},
                {EHandle::Peak, {P.Gap,P.LandingHeight}}, {EHandle::Exit, {P.Gap+P.LandingLength,0}}};
        }

        virtual FReply OnMouseButtonDown(const FGeometry& G, const FPointerEvent& E) override
        {
            if (E.GetEffectingButton() != EKeys::LeftMouseButton || !FJumpGeometry::CanDraw(*Jump))
                return FReply::Handled();
            const FJumpGeometry Shape(*Jump);
            FProfileView View(G.GetLocalSize(), *Jump, Shape);
            const Point Mouse = G.AbsoluteToLocal(E.GetScreenSpacePosition());
            double GrabRadius = 12;
            for (const auto& Candidate : Handles(Shape))
            {
                const double D = Point::Distance(Candidate.Pixel(View), Mouse);
                if (D > GrabRadius) continue;
                Handle = Candidate.Kind;
                bPlan = Candidate.bPlan;
                Offset = Candidate.Position - View.Unproject(Mouse, bPlan);
                GrabRadius = D;
            }
            if (Handle == EHandle::None) return FReply::Handled();
            Frozen = View;
            Travel = Shape.DeckTravel;
            InsideAtGrab = Jump->EntryInsideFraction() - .5;
            DeckLengthAtGrab = Jump->Corner.DeckLength;
            return FReply::Handled().CaptureMouse(AsShared());
        }

        void DragCorner(Point Q)
        {
            auto& C = Jump->Corner;
            if (Handle == EHandle::Toe) C.EntryLength = FMath::Max(1., -Q.X);
            if (Handle == EHandle::Lip) C.Height = FMath::Max(1., Q.Y);
            if (Handle == EHandle::Exit) C.ExitLength = FMath::Max(1., Q.X-Travel);
            if (Handle == EHandle::Peak)
            {
                // Use the same unfolded, fitted path as the visible profile.
                // Do not perturb an exact length on a purely vertical drag.
                if (FMath::IsNearlyEqual(Q.X, Travel, 1.e-6))
                {
                    C.DeckLength = DeckLengthAtGrab;
                    return;
                }
                auto Trial = *Jump;
                double Low = FMath::Max(1., C.ExitWidth), High = 100000;
                Trial.Corner.DeckLength = Low;
                if (FJumpGeometry(Trial).DeckTravel >= Q.X)
                {
                    C.DeckLength = Low;
                    return;
                }
                for (int32 I = 0; I < 32; ++I)
                {
                    Trial.Corner.DeckLength = (Low+High)*.5;
                    if (FJumpGeometry(Trial).DeckTravel < Q.X) Low = Trial.Corner.DeckLength;
                    else High = Trial.Corner.DeckLength;
                }
                C.DeckLength = (Low+High)*.5;
            }
            if (Handle == EHandle::Turn)
            {
                // Leaving 90° drops the square deck's rail fit. Keep the
                // original pivot in the same frame as the captured pointer.
                const double Heading = FMath::Atan2(C.Side()*Q.Y-C.DeckWidth*InsideAtGrab, Q.X);
                const double OffsetAngle = FMath::Atan2(C.DeckLength*.5,C.ExitLength);
                C.TurnDegrees = FMath::Clamp(FMath::RadiansToDegrees(Heading+OffsetAngle),30.,150.);
            }
            if (Handle == EHandle::RailBase || Handle == EHandle::RailEnd)
            {
                C.RailInset = FMath::Clamp(C.EntryWidth*InsideAtGrab-C.Side()*Q.Y, CarpetRail::Width*.5,
                    FMath::Max(CarpetRail::Width*.5,C.EntryWidth-CarpetRail::Width*.5));
                if (Handle == EHandle::RailBase) C.RailStart = FMath::Clamp(C.EntryLength+Q.X, 0., C.EntryLength-1);
                else C.RailExtension = FMath::Max(0., Q.X);
            }
        }

        virtual FReply OnMouseMove(const FGeometry& G, const FPointerEvent& E) override
        {
            if (!Frozen) return FReply::Unhandled();
            const Point Mouse = G.AbsoluteToLocal(E.GetScreenSpacePosition());
            const Point Q = Frozen->Unproject(Mouse, bPlan) + Offset;
            if (Jump->Type == ECarpetJumpType::DropOff)
            {
                if (Handle == EHandle::Toe) Jump->Drop.Length = FMath::Max(1., -Q.X);
                if (Handle == EHandle::Lip) Jump->Drop.Rise = FMath::Max(1., Q.Y);
            }
            else if (Jump->Type == ECarpetJumpType::CornerTabletop) DragCorner(Q);
            else DragDouble(Q);
            Edit.ExecuteIfBound();
            return FReply::Handled();
        }

        void DragDouble(Point Q)
        {
            auto& P = Jump->Profile;
            auto Angle = [](double Height, double Run) {
                return FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(Height, Run)), 1., 85.);
            };
            switch (Handle)
            {
                case EHandle::Toe: P.TakeoffLength = FMath::Max(1., -Q.X); break;
                case EHandle::Lip: P.TakeoffHeight = FMath::Max(1., Q.Y); break;
                case EHandle::Back: P.BackDegrees = Angle(P.TakeoffHeight, Q.X); break;
                case EHandle::Front: P.FrontDegrees = Angle(P.LandingHeight, P.Gap-Q.X); break;
                case EHandle::Peak:
                    P.Gap = FMath::Max(1., Q.X);
                    P.LandingHeight = FMath::Max(1., Q.Y);
                    break;
                case EHandle::Exit: P.LandingLength = FMath::Max(1., Q.X-P.Gap); break;
                default: break;
            }
        }

        virtual FReply OnMouseButtonUp(const FGeometry&, const FPointerEvent& E) override
        {
            if (!Frozen || E.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();
            EndDrag();
            return FReply::Handled().ReleaseMouseCapture();
        }

        virtual void OnMouseCaptureLost(const FCaptureLostEvent&) override { EndDrag(); }

        virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&,
            FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const override
        {
            if (!FJumpGeometry::CanDraw(*Jump))
            {
                FSlateDrawElement::MakeText(Out, Layer, G.ToPaintGeometry(), Check->Problem,
                    FCoreStyle::GetDefaultFontStyle("Bold", 12), ESlateDrawEffect::None, FLinearColor::Red);
                return Layer;
            }
            const Point Size = G.GetLocalSize();
            auto Display = *Jump;
            auto Limit = [](double& Curve) { Curve = FMath::Clamp(Curve, 0., 1.); };
            Limit(Display.Profile.Curvature);
            Limit(Display.Profile.LandingCurvature);
            Limit(Display.Drop.Curvature);
            Limit(Display.Corner.EntryCurvature);
            Limit(Display.Corner.ExitCurvature);
            const FJumpGeometry Shape(Display);
            const auto View = Frozen.Get(FProfileView(Size, Display, Shape));
            auto Line = [&](TArray<FVector2f> Pixels, FLinearColor Ink, float Weight) {
                FSlateDrawElement::MakeLines(Out, Layer, G.ToPaintGeometry(), Pixels, ESlateDrawEffect::None, Ink, true, Weight);
            };
            auto Label = [&](Point At, FString Value) {
                FSlateDrawElement::MakeText(Out, Layer, G.ToPaintGeometry(FVector2f(260,16), FSlateLayoutTransform(FVector2f(At))),
                    Value, FCoreStyle::GetDefaultFontStyle("Regular", 10), ESlateDrawEffect::None, FLinearColor::White);
            };
            const FLinearColor Grid(.13f,.18f,.21f);
            const auto Color = Check->Problem.IsEmpty() ? FLinearColor(.24f,.92f,.62f) : FLinearColor(1,.25f,.17f);
            const double W = View.SideWidth;
            double Step = CmPerFoot;
            while (Step*View.Scale.X < 18) Step *= 2;
            const double Spacing = Step*View.Scale.X;
            for (double X = FMath::Fmod(View.Origin.X, Spacing); X < W; X += Spacing)
                Line({FVector2f(X,27),FVector2f(X,Size.Y-27)}, Grid, 1);
            for (double Y = FMath::Fmod(View.Origin.Y, Spacing); Y < Size.Y-27; Y += Spacing)
                if (Y >= 27) Line({FVector2f(0,Y),FVector2f(W,Y)}, Grid, 1);
            Label({2,Size.Y-21}, FString::Printf(TEXT("Equal scale   ·   %.0f ft grid   ·   Travel →"), Step/CmPerFoot));
            if (Jump->Type == ECarpetJumpType::CornerTabletop)
            {
                Label({2,3}, FString::Printf(TEXT("Unfolded path   /   %.2f ft on the level deck"), Shape.DeckTravel/CmPerFoot));
                Label({W+12,3}, FString::Printf(TEXT("Overhead   /   %.1f° %s"), Jump->Corner.TurnDegrees,
                    Jump->Corner.bRight ? TEXT("right") : TEXT("left")));
                Line({FVector2f(W,0),FVector2f(W,Size.Y)},Grid,2);
                auto PlanLine = [&](const TArray<Point>& Points, FLinearColor Ink, float Weight) {
                    TArray<FVector2f> Path;
                    for (auto Q : Points) Path.Add(FVector2f(View.Plan(FProfileView::Local(*Jump,Q))));
                    Line(MoveTemp(Path),Ink,Weight);
                };
                for (const auto& S : Shape.Surfaces) PlanLine(S.Area.Outline(),Color,1.7f);
                PlanLine(Shape.Path,FLinearColor(.36f,.72f,1.f),2.5f);
                if (Shape.InsideRail.Num())
                    PlanLine(Shape.InsideRail, FLinearColor::White, FMath::Max(3., CarpetRail::Width*View.PlanScale));
                if (Editor.IsValid())
                {
                    const auto& Barriers = Editor->Current().Barriers;
                    for (int32 I = 0; I < Barriers.Num(); ++I)
                    {
                        if (Barriers[I].Mount.JumpId != Jump->Id) continue;
                        auto Piece = Barriers[I];
                        Shape.Resolve(Piece);
                        const bool bInvalid = Check->Barriers.Contains(I);
                        if (!Piece.IsDot())
                        {
                            PlanLine(Piece.Points(), bInvalid ? FLinearColor::Red : FLinearColor::White,
                                FMath::Max(2., CarpetRail::Width*View.PlanScale));
                            continue;
                        }
                        TArray<Point> Circle;
                        for (int32 K = 0; K <= 24; ++K)
                            Circle.Add(Piece.Position+Point(CarpetRail::DotRadius,0).GetRotated(15.*K));
                        PlanLine(Circle, bInvalid ? FLinearColor::Red : FLinearColor(.35f,1.f,.12f), 2.f);
                    }
                }
                Label({W+12,Size.Y-21}, TEXT("Entry ↑   ·   Drag exit to turn"));
            }
            else if (Jump->Type == ECarpetJumpType::DropOff)
            {
                const auto& D = Jump->Drop;
                Label({2,3}, FString::Printf(TEXT("%.2f° incline   /   %.2f in rise over %.2f ft   /   Vertical drop"),
                    D.Incline(), D.Rise/2.54, D.Length/CmPerFoot));
            }
            else Label({2,3}, FString::Printf(TEXT("Peak gap   /   %.2f ft   ·   %s"), Jump->Profile.Gap/CmPerFoot,
                Jump->Profile.bRoundedLanding ? TEXT("Rounded bump") : TEXT("Landing ramp")));
            ++Layer;
            Line({FVector2f(0,View.Origin.Y), FVector2f(W,View.Origin.Y)}, FLinearColor::White, 1.5f);
            for (const auto& Section : Shape.Sections)
            {
                if (Section.IsEmpty()) continue;
                TArray<FVector2f> Path;
                for (auto Q : Section) Path.Add(FVector2f(View.Pixel(Q)));
                Line(MoveTemp(Path), Color, 3);
            }
            ++Layer;
            for (const auto& Q : Handles(Shape))
            {
                const bool bRail = Q.Kind == EHandle::RailBase || Q.Kind == EHandle::RailEnd;
                FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(FVector2f(10,10),
                    FSlateLayoutTransform(FVector2f(Q.Pixel(View))-FVector2f(5,5))),
                    FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None,
                    bRail ? FLinearColor::White : FLinearColor::Yellow);
            }
            return Layer;
        }

    private:
        void EndDrag() { Frozen.Reset(); Handle = EHandle::None; }
        FCarpetJump* Jump = nullptr;
        FJumpValidation* Check = nullptr;
        TWeakObjectPtr<ACarpetEditor> Editor;
        FSimpleDelegate Edit;
        TOptional<FProfileView> Frozen;
        EHandle Handle = EHandle::None;
        Point Offset;
        bool bPlan = false;
        double Travel = 0;
        double InsideAtGrab = .5;
        double DeckLengthAtGrab = 0;
    };
}

bool SCarpetOverlay::JumpSelected() const
{
    return bJumps && Editor.IsValid() && Editor->Layout.Jumps.IsValidIndex(Selected);
}

bool SCarpetOverlay::OpenJumpProfile(int32 Index)
{
    if (Dialog != EDialog::None || Drag != EDrag::None) return false;
    ResetSelection(true);
    bJumps = true;
    Selected = Index;
    Show(EDialog::Profile);
    return true;
}

void SCarpetOverlay::CancelJumpProfile()
{
    if (Dialog == EDialog::Profile) Show(EDialog::None);
}

int32 SCarpetOverlay::JumpAt(FVector2D P) const
{
    for (int32 I = Editor->Layout.Jumps.Num()-1; I >= 0; --I)
        if (FJumpGeometry(Editor->Layout.Jumps[I]).Contains(P)) return I;
    return INDEX_NONE;
}

TSharedRef<SWidget> SCarpetOverlay::JumpTools()
{
    auto Placement = SNew(SHorizontalBox);
    auto Choice = [&](const TCHAR* Name, ECarpetJumpType Type) {
        Placement->AddSlot().AutoWidth().Padding(2,0)
        [
            Button(Name, [this, Type] {
                ResetSelection();
                JumpKind = Type;
            }, true, TAttribute<FSlateColor>::CreateLambda([this,Type] {
                return FSlateColor(JumpKind == Type ? FLinearColor(.24f,.92f,.62f) : FLinearColor::White);
            }))
        ];
    };
    Choice(TEXT("Double"), ECarpetJumpType::Double);
    Choice(TEXT("Drop-off"), ECarpetJumpType::DropOff);
    Choice(TEXT("Corner tabletop"), ECarpetJumpType::CornerTabletop);
    auto Turn = SNew(SHorizontalBox).Visibility_Lambda([this] {
        return JumpKind == ECarpetJumpType::CornerTabletop ? EVisibility::Visible : EVisibility::Collapsed;
    });
    for (bool bRight : {false, true})
    {
        Turn->AddSlot().AutoWidth().Padding(2,0)
        [
            Button(bRight ? TEXT("90° right") : TEXT("90° left"), [this,bRight] {
                ResetSelection();
                bRightCorner = bRight;
            }, true, TAttribute<FSlateColor>::CreateLambda([this,bRight] {
                return FSlateColor(bRightCorner == bRight ? FLinearColor(.24f,.92f,.62f) : FLinearColor::White);
            }))
        ];
    }
    Placement->AddSlot().AutoWidth().Padding(10,0)[Turn];
    Placement->AddSlot().AutoWidth().Padding(2,0)[ Button(TEXT("Add rail"), [this] { SelectRails(); }) ];
    Placement->AddSlot().AutoWidth().Padding(2,0)[ Button(TEXT("Dots"), [this] {
        ResetSelection(true);
        BarrierMode = EBarrierMode::Dots;
    }) ];
    // The footer height drives the overhead camera. Reserve the selection
    // controls so a first click cannot move the target of the second click.
    auto Row = SNew(SHorizontalBox).Visibility_Lambda([this] {
        return JumpSelected() ? EVisibility::Visible : EVisibility::Hidden;
    });
    auto Tool = [&](TSharedRef<SWidget> Widget) { Row->AddSlot().AutoWidth().Padding(2,0).VAlign(VAlign_Center)[Widget]; };
    Tool(Button(TEXT("Profile"), [this] { Show(EDialog::Profile); }));
    Tool(Button(TEXT("Attach / detach"), [this] { Editor->ToggleAttachment(Selected); }));
    Tool(SNew(STextBlock).Text_Lambda([this] {
        return FText::FromString(JumpSelected() && Editor->Layout.Jumps[Selected].Attachment.bAttached ?
            TEXT("Offset °") : TEXT("Yaw °"));
    }));
    Tool(SNew(SNumericEntryBox<double>).MinDesiredValueWidth(52)
        .Value_Lambda([this]() -> TOptional<double> {
            if (!JumpSelected()) return {};
            const auto& J = Editor->Layout.Jumps[Selected];
            return J.Attachment.bAttached ? J.Attachment.RelativeYaw : J.Yaw;
        }).OnValueCommitted_Lambda([this](double Angle, ETextCommit::Type) {
            if (JumpSelected()) Editor->SetJumpYaw(Selected, Angle);
        }));
    Tool(Button(TEXT("Duplicate"), [this] {
        const auto& J = Editor->Layout.Jumps[Selected];
        const FJumpGeometry Shape(J);
        double Low = 0, High = 0;
        for (const auto& Area : Shape.Footprints)
            for (const auto& P : Area.Outline())
            {
                const double Y = FProfileView::Local(J,P).Y;
                Low = FMath::Min(Low,Y);
                High = FMath::Max(High,Y);
            }
        Selected = Editor->DuplicateJump(Selected,J.World({0,High-Low+15}));
    }));
    Tool(Button(TEXT("Delete"), [this] { Editor->DeleteJump(Selected); ResetSelection(); }));
    Tool(Button(TEXT("Set approach"), [this] { bSettingApproach = !bSettingApproach; }));
    Tool(Button(TEXT("Test jump"), [this] { Editor->TestJump(Selected); },
        TAttribute<bool>::CreateLambda([this] {
            return JumpSelected() && Editor->JumpCheck.Problem.IsEmpty() &&
                FJumpValidation::ApproachError(Editor->Layout, Selected).IsEmpty();
        })));
    return SNew(SVerticalBox).Visibility_Lambda([this] {
        return bJumps && Editor.IsValid() && !Editor->Preview ? EVisibility::Visible : EVisibility::Collapsed;
    })
    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0,3)[Placement]
    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Row];
}

void SCarpetOverlay::RefreshDraft()
{
    if (!Editor.IsValid()) return;
    DraftCheck = Editor->PrepareProfile(Selected, Draft);
}

void SCarpetOverlay::CommitProfileValue(double& Value, double Unit, double Number)
{
    // Slate commits the displayed five decimal places on focus loss. Preserve
    // exact metric dimensions when the displayed feet or inches did not change.
    if (FMath::IsNearlyEqual(Value/Unit, Number, .000005 + 1.e-12)) return;
    Value = Number*Unit;
    RefreshDraft();
}

void SCarpetOverlay::ProfileEditor()
{
    Draft = Editor->Layout.Jumps[Selected];
    RefreshDraft();
    const bool bCorner = Draft.Type == ECarpetJumpType::CornerTabletop;
    const bool bDrop = Draft.Type == ECarpetJumpType::DropOff;
    const TCHAR* Title = bCorner ? TEXT("Corner tabletop") : bDrop ? TEXT("Drop-off") : TEXT("Double");
    Form->AddSlot().AutoHeight()[ SNew(STextBlock).Text(FText::FromString(Title))
        .Font(FCoreStyle::GetDefaultFontStyle("Bold", 15)) ];
    Form->AddSlot().AutoHeight().Padding(0,3).MaxHeight(TAttribute<float>::CreateLambda([this] {
        return FMath::Clamp(DialogHeight() - 320.f, 135.f, 200.f);
    }))
    [ SNew(SJumpGraph).Tag(TEXT("JumpProfileGraph")).Draft(&Draft).Check(&DraftCheck).Editor(Editor).Clipping(EWidgetClipping::ClipToBounds)
        .OnEdit(FSimpleDelegate::CreateSP(this, &SCarpetOverlay::RefreshDraft)) ];
    Form->AddSlot().AutoHeight()
    [ SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(
        bCorner ? TEXT("Drag yellow handles to shape the ramps, deck and turn. Drag white endpoints to adjust the rail.") :
        bDrop ? TEXT("Drag the toe for horizontal run and the lip for rise. Set curvature to 0% for a straight wedge.") :
        TEXT("Drag yellow handles for lengths, heights and slopes. Move the landing peak to set the gap."))) ];

    auto Columns = SNew(SHorizontalBox);
    auto Left = SNew(SVerticalBox), Right = SNew(SVerticalBox);
    Columns->AddSlot().FillWidth(1).Padding(0,0,10,0)[Left];
    Columns->AddSlot().FillWidth(1).Padding(10,0,0,0)[Right];
    Form->AddSlot().AutoHeight().Padding(0,5)[Columns];
    auto FieldRow = [this](TSharedRef<SVerticalBox> Column, const TCHAR* Name, double& Store, double Unit) {
        double* Value = &Store;
        Column->AddSlot().AutoHeight().Padding(0,1)
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[ SNew(STextBlock).Text(FText::FromString(Name)) ]
            + SHorizontalBox::Slot().AutoWidth()
            [ SNew(SNumericEntryBox<double>).MinDesiredValueWidth(82).MinFractionalDigits(1).MaxFractionalDigits(5)
                .Value_Lambda([Value, Unit]() -> TOptional<double> { return *Value/Unit; })
                .OnValueCommitted_Lambda([this, Value, Unit](double N, ETextCommit::Type) {
                    CommitProfileValue(*Value, Unit, N);
                }) ]
            + SHorizontalBox::Slot().AutoWidth().Padding(6,0).VAlign(VAlign_Center)
            [ SNew(SBox).WidthOverride(92)[ SNew(STextBlock).Text_Lambda([Value, Unit] {
                return Unit > 1 ? FText::FromString(FString::Printf(TEXT("%.2f cm"), *Value)) : FText();
            }) ] ]
        ];
    };
    auto Toggle = [this](TSharedRef<SVerticalBox> Column, const TCHAR* Name, const TCHAR* Off, const TCHAR* On, bool& Storage) {
        auto* State = &Storage;
        auto Options = SNew(SHorizontalBox);
        Options->AddSlot().FillWidth(1).VAlign(VAlign_Center)[SNew(STextBlock).Text(FText::FromString(Name))];
        for (bool Value : {false,true})
        {
            Options->AddSlot().AutoWidth().Padding(2,0)
            [ Button(Value ? On : Off, [this, State, Value] {
                *State = Value;
                RefreshDraft();
            }, true, TAttribute<FSlateColor>::CreateLambda([State, Value] {
                return FSlateColor(*State == Value ? FLinearColor(.24f,.92f,.62f) : FLinearColor::White);
            })) ];
        }
        Column->AddSlot().AutoHeight().Padding(0,1)[Options];
    };
    Toggle(Right, TEXT("Width mode"), TEXT("Fixed"), TEXT("Fill to rails"), Draft.bFillLane);
    if (bCorner)
    {
        auto& C = Draft.Corner;
        Toggle(Left, TEXT("Direction"), TEXT("Left"), TEXT("Right"), C.bRight);
        FieldRow(Left, TEXT("Turn  (°)"), C.TurnDegrees, 1);
        FieldRow(Left, TEXT("Deck length  (ft)"), C.DeckLength, CmPerFoot);
        FieldRow(Left, TEXT("Deck width  (ft)"), C.DeckWidth, CmPerFoot);
        FieldRow(Left, TEXT("Deck height  (in)"), C.Height, 2.54);
        FieldRow(Left, TEXT("Entry length  (ft)"), C.EntryLength, CmPerFoot);
        FieldRow(Left, TEXT("Entry width  (ft)"), C.EntryWidth, CmPerFoot);
        FieldRow(Left, TEXT("Entry curve  (%)"), C.EntryCurvature, .01);
        FieldRow(Right, TEXT("Exit length  (ft)"), C.ExitLength, CmPerFoot);
        FieldRow(Right, TEXT("Exit width  (ft)"), C.ExitWidth, CmPerFoot);
        FieldRow(Right, TEXT("Exit curve  (%)"), C.ExitCurvature, .01);
        Toggle(Right, TEXT("Inside rail"), TEXT("Off"), TEXT("On"), C.bInsideRail);
        auto Rail = SNew(SVerticalBox).Visibility_Lambda([this] {
            return Draft.Corner.bInsideRail ? EVisibility::Visible : EVisibility::Collapsed;
        });
        Right->AddSlot().AutoHeight()[Rail];
        FieldRow(Rail, TEXT("Inset from edge  (in)"), C.RailInset, 2.54);
        FieldRow(Rail, TEXT("Start from toe  (in)"), C.RailStart, 2.54);
        FieldRow(Rail, TEXT("Onto deck  (in)"), C.RailExtension, 2.54);
    }
    else if (bDrop)
    {
        auto& D = Draft.Drop;
        FieldRow(Left, TEXT("Width  (ft)"), D.Width, CmPerFoot);
        FieldRow(Left, TEXT("Approach  (ft)"), D.Length, CmPerFoot);
        FieldRow(Right, TEXT("Rise  (in)"), D.Rise, 2.54);
        FieldRow(Right, TEXT("Curve  (%)"), D.Curvature, .01);
        Toggle(Left, TEXT("Face"), TEXT("Dark"), TEXT("Red"), D.bRedFace);
    }
    else
    {
        auto& P = Draft.Profile;
        FieldRow(Left, TEXT("Width  (ft)"), Draft.Width, CmPerFoot);
        FieldRow(Left, TEXT("Takeoff length  (ft)"), P.TakeoffLength, CmPerFoot);
        FieldRow(Left, TEXT("Takeoff height  (in)"), P.TakeoffHeight, 2.54);
        FieldRow(Left, TEXT("Takeoff curve  (%)"), P.Curvature, .01);
        FieldRow(Left, TEXT("Lip angle  (°)"), P.LipDegrees, 1);
        FieldRow(Left, TEXT("Back slope  (°)"), P.BackDegrees, 1);
        Toggle(Right, TEXT("Landing shape"), TEXT("Ramp"), TEXT("Bump"), P.bRoundedLanding);
        FieldRow(Right, TEXT("Peak gap  (ft)"), P.Gap, CmPerFoot);
        FieldRow(Right, TEXT("Landing height  (in)"), P.LandingHeight, 2.54);
        FieldRow(Right, TEXT("Front slope  (°)"), P.FrontDegrees, 1);
        FieldRow(Right, TEXT("Landing length  (ft)"), P.LandingLength, CmPerFoot);
        FieldRow(Right, TEXT("Landing curve  (%)"), P.LandingCurvature, .01);
    }
    Form->AddSlot().AutoHeight()
    [ SNew(STextBlock).AutoWrapText(true).Visibility_Lambda([this] {
        return Draft.bFillLane ? EVisibility::Visible : EVisibility::Collapsed;
    }).Text_Lambda([this] {
        if (Draft.FittedSides.IsEmpty())
            return FText::FromString(TEXT("Rail fill needs a 90° turn with the entry as wide as the deck."));
        const auto Widths = Draft.EndWidths();
        return FText::FromString(FString::Printf(TEXT("Widths are minimums. Fitted entry %.2f ft   ·   exit %.2f ft"),
            Widths.X/CmPerFoot,Widths.Y/CmPerFoot));
    }) ];
    DialogActions->AddSlot().AutoHeight().Padding(0,3)
    [ SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FLinearColor(1,.55f,.3f)).Text_Lambda([this] {
        return FText::FromString(DraftCheck.Problem.IsEmpty() ? DraftCheck.Warning : DraftCheck.Problem);
    }) ];
    DialogActions->AddSlot().AutoHeight()
    [
        SNew(SHorizontalBox)
        + SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Reset to defaults"), [this] {
            Draft.Profile = {};
            Draft.Drop = {};
            Draft.Corner = {};
            Draft.Width = FCarpetJump().Width;
            Draft.bFillLane = false;
            RefreshDraft();
        })]
        + SHorizontalBox::Slot().FillWidth(1).HAlign(HAlign_Right)[Button(TEXT("Cancel"), [this] { Show(EDialog::None); })]
        + SHorizontalBox::Slot().AutoWidth().Padding(6,0)[Button(TEXT("Apply"), [this] {
            if (Editor->ApplyProfile(Selected, Draft)) Show(EDialog::None);
        }, TAttribute<bool>::CreateLambda([this] { return DraftCheck.Problem.IsEmpty(); }))]
    ];
}
