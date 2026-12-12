#include "StandOverlay.h"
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

void SStandOverlay::Construct(const FArguments& Args)
{
    Stand = Args._Stand;
    SetVisibility(EVisibility::SelfHitTestInvisible);
    const FSlateBrush* Brush = FCoreStyle::Get().GetBrush("WhiteBrush");
    const FLinearColor Background(.018f, .024f, .031f, .92f);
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
            ]
        ]
        + SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(12)
        [
            SNew(SBorder).BorderImage(Brush).BorderBackgroundColor(Background).Padding(12)
            .Visibility_Lambda([this] {
                return Stand.IsValid() && Stand->bEditing ? EVisibility::Visible : EVisibility::Collapsed;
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
