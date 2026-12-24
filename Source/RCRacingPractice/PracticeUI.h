#pragma once

#include "Layout/Geometry.h"

namespace PracticeUI
{
    // Editor controls use Slate's 10 pt body font. Preserve a readable pixel
    // size in a docked Play viewport while still following DPI on large screens.
    inline float ControlScale(const FGeometry& View, float RequiredWidth)
    {
        const float Width = View.GetLocalSize().X;
        const float DPI = View.GetAccumulatedLayoutTransform().GetScale();
        if (Width <= 0 || DPI <= 0) return 1.f;
        return FMath::Min(FMath::Max(1.7f, 1.28f / DPI), Width / RequiredWidth);
    }
}
