#include "StandOverlay.h"
#include "DrivingHelp.h"
#include "PracticeHelp.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "BuggyDrive.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

bool SStandOverlay::HelpVisible() const
{
    return Stand.IsValid() && Stand->DriveControls.IsValid() && Stand->DriveControls->DrivingHelpVisible();
}

void SStandOverlay::Construct(const FArguments& Args)
{
    Stand = Args._Stand;
    SetVisibility(EVisibility::SelfHitTestInvisible);
    const FSlateBrush* Brush = FCoreStyle::Get().GetBrush("WhiteBrush");
    const FLinearColor Background(.018f, .024f, .031f, .92f);
    const FLinearColor HelpColor(.31f,.87f,.91f);
    auto Help=SNew(SVerticalBox);
    auto Section=[&](const TCHAR* Title,const FString& Body)
    {
        PracticeHelp::AddSection(*Help, Title, Body, HelpColor);
    };
    FString Driving=DrivingHelp::Driving;
    if (Stand.IsValid() && Stand->StoreLayoutSettings)
    {
        Driving+=TEXT("\nE   End Run / return to editor");
        if (Stand->bJumpPractice) Driving+=TEXT("     T   Retry section");
        else Driving+=TEXT("\nTimed practice   Marshal, then release controls. Timing continues.");
    }
    Section(TEXT("DRIVING AND CAMERA"),Driving);
    if (Stand.IsValid() && Stand->StoreLayoutSettings) Section(TEXT("SETUP BOARD"),TEXT("F3   Ride height and camber"));
    Section(TEXT("STEERING SETUP"),DrivingHelp::Steering);
    Section(TEXT("FLYSKY RADIO"),DrivingHelp::RadioKeys());
    Section(TEXT("CALIBRATION"),DrivingHelp::CalibrationGuide());
    ChildSlot
    [
        SNew(SOverlay)
        + SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(12)
        [
            SNew(SBorder).BorderImage(Brush).BorderBackgroundColor(Background).Padding(FMargin(11, 7))
            .Visibility(EVisibility::HitTestInvisible)
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight()
                [ SNew(STextBlock).Text_Lambda([this] {
                    return Stand.IsValid() ? Stand->SetupLabel : FText();
                }) ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 5, 0, 0)
                [ SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
                    .Text_Lambda([this] {
                        if (!Stand.IsValid() || !Stand->DriveControls.IsValid()) return FText();
                        return FText::FromString(Stand->DriveControls->IsReversing()
                            ? TEXT("REVERSE    S back up    W brake    R forward")
                            : TEXT("FORWARD    W drive    S brake    R reverse"));
                    }) ]
                + SVerticalBox::Slot().AutoHeight().Padding(0,5,0,0)
                [ SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold",10)).ColorAndOpacity(HelpColor)
                    .Text_Lambda([this] {
                        return Stand.IsValid() && Stand->DriveControls.IsValid()
                            ? FText::FromString(Stand->DriveControls->SourceLabel()) : FText();
                    }) ]
                + SVerticalBox::Slot().AutoHeight()
                [ SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular",14))
                    .Text(FText::FromString(DrivingHelp::Shortcut(DrivingHelp::Action::Panel).Label()+TEXT("    [F1 / ?] Help"))) ]
            ]
        ]
        + SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(12)
        [
            SNew(SBorder).BorderImage(Brush).BorderBackgroundColor(Background).Padding(12)
            .Visibility_Lambda([this] {
                return Stand.IsValid() && Stand->bEditing && !HelpVisible() ? EVisibility::Visible : EVisibility::Collapsed;
            })
            [
                SNew(SBox).WidthOverride(230)
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight()
                    [ SNew(STextBlock).Text(FText::FromString(TEXT("Stand settings"))).Font(FCoreStyle::GetDefaultFontStyle("Bold", 14)) ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 5)
                    [ SNew(STextBlock).Text_Lambda([this] {
                        if (!Stand.IsValid()) return FText();
                        const FStandSettings& S = Stand->Settings;
                        return FText::FromString(FString::Printf(TEXT("Arrows  ·  Right %.2f m   Forward %.2f m\nPgUp / PgDn  ·  Eye %.2f m"),
                            S.Offset.X / 100, S.Offset.Y / 100, S.EyeHeight / 100));
                    }) ]
                    + SVerticalBox::Slot().AutoHeight()[ Slider(TEXT("Horizontal FOV"), &FStandSettings::HorizontalFOV, 35, 105, 1, TEXT("°")) ]
                    + SVerticalBox::Slot().AutoHeight()[ Slider(TEXT("Region width"), &FStandSettings::RegionWidth, .05f, .9f, 100, TEXT("%")) ]
                    + SVerticalBox::Slot().AutoHeight()[ Slider(TEXT("Region height"), &FStandSettings::RegionHeight, .05f, .9f, 100, TEXT("%")) ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
                    [
                        SNew(SButton).IsFocusable(false).Text(FText::FromString(TEXT("Reset to level defaults")))
                        .OnClicked_Lambda([this] {
                            if (Stand.IsValid()) Stand->ResetSettings();
                            return FReply::Handled();
                        })
                    ]
                ]
            ]
        ]
        + SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(12,12,12,76)
        [
            SNew(SBorder).BorderImage(Brush).BorderBackgroundColor(FLinearColor(.012f,.019f,.027f,.98f)).Padding(18)
            .Visibility_Lambda([this] { return HelpVisible() ? EVisibility::Visible : EVisibility::Collapsed; })
            [
                SNew(SBox).WidthOverride(PracticeHelp::Width).MaxDesiredHeight(PracticeHelp::MaxHeight)
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().Padding(0,0,0,8)
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().AutoWidth()
                        [ SNew(STextBlock).Text(FText::FromString(TEXT("Controls")))
                            .Font(FCoreStyle::GetDefaultFontStyle("Bold",24)) ]
                        + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(14,0,0,0)
                        [ SNew(STextBlock).Text(FText::FromString(TEXT("F1 / ? / Esc to close")))
                            .Font(FCoreStyle::GetDefaultFontStyle("Regular",16))
                            .Justification(ETextJustify::Right).AutoWrapText(true) ]
                    ]
                    + SVerticalBox::Slot().FillHeight(1)
                    [ SNew(SScrollBox).ConsumeMouseWheel(EConsumeMouseWheel::Always) + SScrollBox::Slot()[ Help ] ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0,8,0,0)
                    [ SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold",16)).ColorAndOpacity(HelpColor)
                        .AutoWrapText(true).Text_Lambda([this] {
                            return HelpVisible() ? FText::FromString(Stand->DriveControls->SourceLabel()) : FText();
                        }) ]
                ]
            ]
        ]
        + SOverlay::Slot().Padding(12,12,12,58)
        [
            SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly)
            .HAlign(HAlign_Right).VAlign(VAlign_Top)
            .Visibility_Lambda([this] {
                if (!Stand.IsValid() || !Stand->DriveControls.IsValid()) return EVisibility::Collapsed;
                return !HelpVisible() && !Stand->bEditing && Stand->DriveControls->RadioPanelOpen()
                    ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
            })
            [
                SNew(SBorder).BorderImage(Brush).BorderBackgroundColor(FLinearColor(.012f,.019f,.027f,.97f)).Padding(18)
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight()
                    [ SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold",14))
                        .Text(FText::FromString(TEXT("Flysky   /   USB radio"))) ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0,8,0,0)
                    [ SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular",11))
                        .Text_Lambda([this] {
                            if (!Stand.IsValid() || !Stand->DriveControls.IsValid()) return FText();
                            return FText::FromString(Stand->DriveControls->RadioPanel());
                        }).ColorAndOpacity(HelpColor) ]
                ]
            ]
        ]
    ];
}

TSharedRef<SWidget> SStandOverlay::Slider(const TCHAR* Label, float FStandSettings::* Field,
    float Min, float Max, float DisplayScale, const TCHAR* Unit)
{
    return SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)
        [ SNew(STextBlock).Text_Lambda([=, this] {
            return Stand.IsValid() ? FText::FromString(FString::Printf(TEXT("%s   %.0f%s"),
                Label, (Stand->Settings.*Field) * DisplayScale, Unit)) : FText();
        }) ]
        + SVerticalBox::Slot().AutoHeight()
        [
            SNew(SSlider).IsFocusable(false).MinValue(Min).MaxValue(Max)
            .Value_Lambda([this, Field] { return Stand.IsValid() ? Stand->Settings.*Field : 0.f; })
            .OnValueChanged_Lambda([this, Field](float Value) {
                if (Stand.IsValid())
                {
                    Stand->Settings.*Field = Value;
                    Stand->bDirty = true;
                }
            })
            .OnMouseCaptureEnd_Lambda([this] { if (Stand.IsValid()) Stand->SaveSettings(); })
        ];
}

int32 SStandOverlay::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry,
    const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
    const FWidgetStyle& Style, bool bEnabled) const
{
    if (Stand.IsValid() && Stand->bEditing)
    {
        const FVector2f Center = FVector2f(Geometry.GetLocalSize()) * .5f;
        const FVector2f Half = Center * FVector2f(Stand->Settings.RegionWidth, Stand->Settings.RegionHeight);
        const FVector2f A = Center - Half, B = Center + Half;
        const TArray<FVector2f> Corners = {A, {B.X, A.Y}, B, {A.X, B.Y}, A};
        FSlateDrawElement::MakeLines(Out, Layer++, Geometry.ToPaintGeometry(), Corners,
            ESlateDrawEffect::None, FLinearColor(.45f, .95f, .60f, .9f), true, 1.5f);
    }
    return SCompoundWidget::OnPaint(Args, Geometry, Culling, Out, Layer, Style, bEnabled);
}
