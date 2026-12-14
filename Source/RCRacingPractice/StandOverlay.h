#pragma once

#include "DriverStand.h"
#include "Widgets/SCompoundWidget.h"

class SStandOverlay : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SStandOverlay) {}
        SLATE_ARGUMENT(ADriverStand*, Stand)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args);
    virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry,
        const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer,
        const FWidgetStyle& Style, bool bEnabled) const override;

private:
    TSharedRef<SWidget> Slider(const TCHAR* Label, float FStandSettings::* Field,
        float Min, float Max, float DisplayScale, const TCHAR* Unit);
    bool HelpVisible() const;
    TWeakObjectPtr<ADriverStand> Stand;
};
