#pragma once

#include "Styling/CoreStyle.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace PracticeHelp
{
    inline constexpr float Width = 840;
    inline constexpr float MaxHeight = 760;

    inline void AddSection(SVerticalBox& Column, const TCHAR* Heading, const FString& Body, FLinearColor Accent)
    {
        Column.AddSlot().AutoHeight().Padding(0, 14, 16, 4)
        [
            SNew(STextBlock).Text(FText::FromString(Heading)).ColorAndOpacity(Accent)
            .Font(FCoreStyle::GetDefaultFontStyle("Bold", 20)).AutoWrapText(true)
        ];
        Column.AddSlot().AutoHeight().Padding(0, 0, 16, 6)
        [
            SNew(STextBlock).Text(FText::FromString(Body)).ColorAndOpacity(FLinearColor::White)
            .Font(FCoreStyle::GetDefaultFontStyle("Regular", 18)).LineHeightPercentage(1.15f)
            .AutoWrapText(true).WrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping)
        ];
    }
}
