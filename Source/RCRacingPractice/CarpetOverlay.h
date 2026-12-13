#pragma once

#include "CarpetLayout.h"
#include "Widgets/SCompoundWidget.h"

class ACarpetEditor;
class SEditableTextBox;
class SVerticalBox;

class SCarpetOverlay : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SCarpetOverlay) {}
        SLATE_ARGUMENT(ACarpetEditor*, Editor)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args);
    void SetDriving(bool bDriving);
    void ResetSelection(bool bResetTool = false);
    virtual bool SupportsKeyboardFocus() const override { return true; }
    virtual FReply OnKeyChar(const FGeometry&, const FCharacterEvent&) override;
    virtual FReply OnKeyDown(const FGeometry&, const FKeyEvent&) override;
    virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent&) override;
    virtual FReply OnMouseButtonDoubleClick(const FGeometry&, const FPointerEvent&) override;
    virtual FReply OnMouseButtonUp(const FGeometry&, const FPointerEvent&) override;
    virtual FReply OnMouseMove(const FGeometry&, const FPointerEvent&) override;
    virtual FReply OnMouseWheel(const FGeometry&, const FPointerEvent&) override;
    virtual void OnMouseCaptureLost(const FCaptureLostEvent&) override;
    virtual int32 OnPaint(const FPaintArgs&, const FGeometry&, const FSlateRect&, FSlateWindowElementList&,
        int32, const FWidgetStyle&, bool) const override;

private:
    friend class FCarpetInteractionTest;
    enum class EDialog { None, New, Open, Copy, Discard, Help };
    enum class EDrag { None, Pan, Handle, Heading };
    TSharedRef<SWidget> Button(FString Label, TFunction<void()> Action,
        TAttribute<bool> Enabled = true, TAttribute<FSlateColor> Tint = FSlateColor(FLinearColor::White));
    void Show(EDialog Mode);
    void DrawingGuide();
    FText ToolHint() const;
    void Confirm(TFunction<bool()> Action);
    void Field(int32 Index, const TCHAR* Label, FString Value);
    FText Status() const;
    FVector2D World(const FGeometry& G, const FPointerEvent& E) const;
    TWeakObjectPtr<ACarpetEditor> Editor;
    TSharedPtr<SVerticalBox> Form;
    TSharedPtr<SEditableTextBox> Values[4];
    FString Error;
    EDialog Dialog = EDialog::None;
    ECarpetPath Path = ECarpetPath::Center;
    bool bStart = false;
    int32 BarrierMode = 0; // 1 rails, 2 dots
    int32 PieceKind = 0;
    int32 Selected = INDEX_NONE;
    EDrag Drag = EDrag::None;
    bool bChanged = false;
    FVector2D Grab = FVector2D::ZeroVector;
    FVector2D Cursor = FVector2D::ZeroVector;
};
