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

        FProfileView(Point Size, const FJumpProfile& P)
        {
            const double Length = P.TakeoffLength + P.Gap + P.LandingLength;
            Scale = {FMath::Max(1., Size.X-48)/Length, -FMath::Max(1., Size.Y-56)/FMath::Max(P.TakeoffHeight, P.LandingHeight)};
            Origin = {24 + P.TakeoffLength*Scale.X, Size.Y-24};
        }

        Point Pixel(Point P) const { return Origin + P*Scale; }
    };

    class SJumpGraph : public SLeafWidget
    {
    public:
        SLATE_BEGIN_ARGS(SJumpGraph) {}
            SLATE_ARGUMENT(FCarpetJump*, Draft)
            SLATE_ARGUMENT(FJumpValidation*, Check)
            SLATE_EVENT(FSimpleDelegate, OnEdit)
        SLATE_END_ARGS()

        void Construct(const FArguments& Args)
        {
            Jump = Args._Draft;
            Check = Args._Check;
            Edit = Args._OnEdit;
        }

        virtual FVector2D ComputeDesiredSize(float) const override { return {650, 200}; }

        enum class EHandle { None, Toe, Lip, Back, Front, Peak, Exit };
        struct FHandle { EHandle Kind; Point Position; };

        TArray<FHandle> Handles() const
        {
            const auto& P = Jump->Profile;
            return {{EHandle::Toe, {-P.TakeoffLength,0}}, {EHandle::Lip, {0,P.TakeoffHeight}},
                {EHandle::Back, {P.BackRun(),0}}, {EHandle::Front, {P.Gap-P.FrontRun(),0}},
                {EHandle::Peak, {P.Gap,P.LandingHeight}}, {EHandle::Exit, {P.Gap+P.LandingLength,0}}};
        }

        virtual FReply OnMouseButtonDown(const FGeometry& G, const FPointerEvent& E) override
        {
            if (E.GetEffectingButton() != EKeys::LeftMouseButton || !FJumpGeometry::CanDraw(Jump->Profile))
                return FReply::Handled();
            FProfileView View(G.GetLocalSize(), Jump->Profile);
            const Point Mouse = G.AbsoluteToLocal(E.GetScreenSpacePosition());
            double GrabRadius = 12;
            for (const auto& Candidate : Handles())
            {
                const double D = Point::Distance(View.Pixel(Candidate.Position), Mouse);
                if (D > GrabRadius) continue;
                Handle = Candidate.Kind;
                Offset = Candidate.Position - (Mouse - View.Origin)/View.Scale;
                GrabRadius = D;
            }
            if (Handle == EHandle::None) return FReply::Handled();
            Frozen = View;
            return FReply::Handled().CaptureMouse(AsShared());
        }

        virtual FReply OnMouseMove(const FGeometry& G, const FPointerEvent& E) override
        {
            if (!Frozen) return FReply::Unhandled();
            const Point Mouse = G.AbsoluteToLocal(E.GetScreenSpacePosition());
            const Point Q = (Mouse - Frozen->Origin)/Frozen->Scale + Offset;
            auto& P = Jump->Profile;
            auto Angle = [](double Height, double Run) {
                return FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(Height, Run)), 1., 85.);
            };
            switch (Handle)
            {
                case EHandle::None: return FReply::Unhandled();
                case EHandle::Toe: P.TakeoffLength = FMath::Max(1., -Q.X); break;
                case EHandle::Lip: P.TakeoffHeight = FMath::Max(1., Q.Y); break;
                case EHandle::Back: P.BackDegrees = Angle(P.TakeoffHeight, Q.X); break;
                case EHandle::Front: P.FrontDegrees = Angle(P.LandingHeight, P.Gap-Q.X); break;
                case EHandle::Peak:
                    P.Gap = FMath::Max(1., Q.X);
                    P.LandingHeight = FMath::Max(1., Q.Y);
                    break;
                case EHandle::Exit: P.LandingLength = FMath::Max(1., Q.X-P.Gap); break;
            }
            Edit.ExecuteIfBound();
            return FReply::Handled();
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
            if (!FJumpGeometry::CanDraw(Jump->Profile))
            {
                FSlateDrawElement::MakeText(Out, Layer, G.ToPaintGeometry(), Check->Problem,
                    FCoreStyle::GetDefaultFontStyle("Bold", 12), ESlateDrawEffect::None, FLinearColor::Red);
                return Layer;
            }
            const auto& P = Jump->Profile;
            const Point Size = G.GetLocalSize();
            const auto View = Frozen.Get(FProfileView(Size, P));
            auto Line = [&](TArray<FVector2f> Pixels, FLinearColor Color, float Weight) {
                FSlateDrawElement::MakeLines(Out, Layer, G.ToPaintGeometry(), Pixels, ESlateDrawEffect::None, Color, true, Weight);
            };
            const FLinearColor Grid(.22f,.29f,.34f);
            double StepX = CmPerFoot, StepY = 2.54;
            while (StepX * View.Scale.X < 12) StepX *= 2;
            while (-StepY * View.Scale.Y < 9) StepY *= 2;
            for (double X = FMath::Fmod(View.Origin.X, StepX*View.Scale.X); X < Size.X; X += StepX*View.Scale.X)
                Line({FVector2f(X,10),FVector2f(X, View.Origin.Y)}, Grid, 1);
            for (double Y = View.Origin.Y; Y >= 10; Y += StepY*View.Scale.Y)
                Line({FVector2f(0,Y), FVector2f(Size.X,Y)}, Grid, 1);
            auto Label = [&](Point At, FString Value) {
                FSlateDrawElement::MakeText(Out, Layer, G.ToPaintGeometry(FVector2f(240,16), FSlateLayoutTransform(FVector2f(At))),
                    Value, FCoreStyle::GetDefaultFontStyle("Regular", 9), ESlateDrawEffect::None, FLinearColor::White);
            };
            Label({4,Size.Y-19}, FString::Printf(TEXT("Grid   %.0f ft × %.0f in     •     Travel →"), StepX/CmPerFoot, StepY/2.54));
            Label({View.Origin.X+P.Gap*View.Scale.X*.5-46, 2}, FString::Printf(TEXT("Gap   %.2f ft"), P.Gap/CmPerFoot));
            ++Layer;
            auto Display = *Jump;
            Display.Profile.Curvature = FMath::Clamp(P.Curvature, 0., 1.);
            Display.Profile.LandingCurvature = FMath::Clamp(P.LandingCurvature, 0., 1.);
            const FJumpGeometry Shape(Display);
            const auto Color = Check->Problem.IsEmpty() ? FLinearColor(.24f,.92f,.62f) : FLinearColor::Red;
            Line({FVector2f(0,View.Origin.Y), FVector2f(Size.X,View.Origin.Y)}, FLinearColor::White, 1.5f);
            for (const auto& Section : Shape.Sections)
            {
                TArray<FVector2f> Path;
                for (auto Q : Section) Path.Add(FVector2f(View.Pixel(Q)));
                Line(MoveTemp(Path), Color, 3);
            }
            ++Layer;
            for (const auto& Q : Handles())
                FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(FVector2f(10,10),
                    FSlateLayoutTransform(FVector2f(View.Pixel(Q.Position))-FVector2f(5,5))),
                    FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, FLinearColor::Yellow);
            return Layer;
        }

    private:
        void EndDrag() { Frozen.Reset(); Handle = EHandle::None; }
        FCarpetJump* Jump = nullptr;
        FJumpValidation* Check = nullptr;
        FSimpleDelegate Edit;
        TOptional<FProfileView> Frozen;
        EHandle Handle = EHandle::None;
        Point Offset;
    };
}

bool SCarpetOverlay::JumpSelected() const
{
    return bJumps && Editor.IsValid() && Editor->Layout.Jumps.IsValidIndex(Selected);
}

int32 SCarpetOverlay::JumpAt(FVector2D P) const
{
    for (int32 I = Editor->Layout.Jumps.Num()-1; I >= 0; --I)
        if (FJumpGeometry(Editor->Layout.Jumps[I]).Footprint.Distance(P) <= .01) return I;
    return INDEX_NONE;
}

TSharedRef<SWidget> SCarpetOverlay::JumpTools()
{
    auto Row = SNew(SHorizontalBox).Visibility_Lambda([this] {
        return JumpSelected() ? EVisibility::Visible : EVisibility::Collapsed;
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
        Selected = Editor->AddJump(J.World({0,J.Width + 15}), Selected);
    }));
    Tool(Button(TEXT("Delete"), [this] { Editor->DeleteJump(Selected); ResetSelection(); }));
    Tool(Button(TEXT("Set approach"), [this] { bSettingApproach = !bSettingApproach; }));
    Tool(Button(TEXT("Test jump"), [this] { Editor->TestJump(Selected); },
        TAttribute<bool>::CreateLambda([this] {
            return JumpSelected() && Editor->JumpCheck.Problem.IsEmpty() &&
                FJumpValidation::ApproachError(Editor->Layout, Selected).IsEmpty();
        })));
    return Row;
}

void SCarpetOverlay::RefreshDraft()
{
    if (Editor.IsValid()) DraftCheck = Editor->CheckProfile(Selected, Draft);
}

void SCarpetOverlay::ProfileEditor()
{
    Draft = Editor->Layout.Jumps[Selected];
    RefreshDraft();
    Form->AddSlot().AutoHeight()[ SNew(STextBlock).Text(FText::FromString(TEXT("Double  /  Side profile")))
        .Font(FCoreStyle::GetDefaultFontStyle("Bold", 15)) ];
    Form->AddSlot().AutoHeight().Padding(0,6)
    [ SNew(SJumpGraph).Tag(TEXT("JumpProfileGraph")).Draft(&Draft).Check(&DraftCheck).Clipping(EWidgetClipping::ClipToBounds)
        .OnEdit(FSimpleDelegate::CreateSP(this, &SCarpetOverlay::RefreshDraft)) ];
    Form->AddSlot().AutoHeight()
    [ SNew(STextBlock).Text(FText::FromString(TEXT("Drag yellow handles for lengths, heights and slopes. Move the landing peak to set the gap."))) ];

    auto Columns = SNew(SHorizontalBox);
    auto Left = SNew(SVerticalBox), Right = SNew(SVerticalBox);
    Columns->AddSlot().FillWidth(1).Padding(0,0,10,0)[Left];
    Columns->AddSlot().FillWidth(1).Padding(10,0,0,0)[Right];
    Form->AddSlot().AutoHeight().Padding(0,10)[Columns];
    auto FieldRow = [this](TSharedRef<SVerticalBox> Column, const TCHAR* Name, double& Store, double Unit) {
        double* Value = &Store;
        Column->AddSlot().AutoHeight().Padding(0,3)
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[ SNew(STextBlock).Text(FText::FromString(Name)) ]
            + SHorizontalBox::Slot().AutoWidth()
            [ SNew(SNumericEntryBox<double>).MinDesiredValueWidth(72)
                .Value_Lambda([Value, Unit]() -> TOptional<double> { return *Value/Unit; })
                .OnValueCommitted_Lambda([this, Value, Unit](double N, ETextCommit::Type) {
                    *Value = N*Unit;
                    RefreshDraft();
                }) ]
            + SHorizontalBox::Slot().AutoWidth().Padding(6,0).VAlign(VAlign_Center)
            [ SNew(SBox).WidthOverride(92)[ SNew(STextBlock).Text_Lambda([Value, Unit] {
                return Unit > 1 ? FText::FromString(FString::Printf(TEXT("%.2f cm"), *Value)) : FText();
            }) ] ]
        ];
    };
    auto& P = Draft.Profile;
    FieldRow(Left, TEXT("Width  (ft)"), Draft.Width, CmPerFoot);
    FieldRow(Left, TEXT("Takeoff length  (ft)"), P.TakeoffLength, CmPerFoot);
    FieldRow(Left, TEXT("Takeoff height  (in)"), P.TakeoffHeight, 2.54);
    FieldRow(Left, TEXT("Takeoff curve  (%)"), P.Curvature, .01);
    FieldRow(Left, TEXT("Lip angle  (°)"), P.LipDegrees, 1);
    FieldRow(Left, TEXT("Back slope  (°)"), P.BackDegrees, 1);
    FieldRow(Right, TEXT("Peak gap  (ft)"), P.Gap, CmPerFoot);
    FieldRow(Right, TEXT("Landing height  (in)"), P.LandingHeight, 2.54);
    FieldRow(Right, TEXT("Front slope  (°)"), P.FrontDegrees, 1);
    FieldRow(Right, TEXT("Landing length  (ft)"), P.LandingLength, CmPerFoot);
    FieldRow(Right, TEXT("Landing curve  (%)"), P.LandingCurvature, .01);
    Form->AddSlot().AutoHeight().Padding(0,4)
    [ SNew(STextBlock).ColorAndOpacity(FLinearColor(1,.55f,.3f)).Text_Lambda([this] {
        return FText::FromString(DraftCheck.Problem.IsEmpty() ? DraftCheck.Warning : DraftCheck.Problem);
    }) ];
    Form->AddSlot().AutoHeight()
    [
        SNew(SHorizontalBox)
        + SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Reset to defaults"), [this] {
            Draft.Profile = {};
            Draft.Width = FCarpetJump().Width;
            RefreshDraft();
        })]
        + SHorizontalBox::Slot().FillWidth(1).HAlign(HAlign_Right)[Button(TEXT("Cancel"), [this] { Show(EDialog::None); })]
        + SHorizontalBox::Slot().AutoWidth().Padding(6,0)[Button(TEXT("Apply"), [this] {
            if (Editor->ApplyProfile(Selected, Draft)) Show(EDialog::None);
        }, TAttribute<bool>::CreateLambda([this] { return DraftCheck.Problem.IsEmpty(); }))]
    ];
}
