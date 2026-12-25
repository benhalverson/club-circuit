#pragma once

#include "JumpGeometry.h"
#include "Widgets/SCompoundWidget.h"

class ACarpetEditor;
class SEditableTextBox;
class SVerticalBox;
class SScrollBox;

class SCarpetOverlay : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SCarpetOverlay) {}
        SLATE_ARGUMENT(ACarpetEditor*, Editor)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args);
    FVector2D EditorMargins() const;
    void SetDriving(bool bDriving);
    void ShowSummary();
    void SelectRails(int32 Index = INDEX_NONE);
    bool OpenJumpProfile(int32 Index);
    void CancelJumpProfile();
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
    friend class FPracticeReportTest;
    friend class FCarpetJumpTest;
    friend class FJumpEditorTest;
    enum class EBarrierMode { None, Rails, Dots };
    enum class EDialog { None, New, Open, Copy, Discard, Help, Profile, Summary };
    enum class EDrag { None, Pan, Handle, Heading, Approach, Section };
    TSharedRef<SWidget> Button(FString Label, TFunction<void()> Action,
        TAttribute<bool> Enabled = true, TAttribute<FSlateColor> Tint = FSlateColor(FLinearColor::White));
    void Show(EDialog Mode);
    float DialogScale() const;
    float DialogHeight() const;
    TSharedPtr<SWidget> TopBar, BottomBar;
    TSharedPtr<SVerticalBox> DialogActions;
    void RunHistory(FString First = {});
    void ShowReports(FString First, FString Second = {});
    void LapRangeEditor();
    TSharedPtr<SScrollBox> DialogScroll;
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
    bool bTiming = false;
    bool bSectors = false;
    bool bSection = false;
    bool bJumps = false;
    ECarpetJumpType JumpKind = ECarpetJumpType::Double;
    bool bRightCorner = true;
    bool bSettingApproach = false;
    int32 JumpAt(FVector2D P) const;
    bool JumpSelected() const;
    TSharedRef<SWidget> JumpTools();
    void ProfileEditor();
    FCarpetJump Draft;
    FJumpValidation DraftCheck;
    void RefreshDraft();
    void CommitProfileValue(double& Value, double Unit, double Number);
    EBarrierMode BarrierMode = EBarrierMode::None;
    EBarrierKind PieceKind = EBarrierKind::FourFeet;
    bool EditingBarriers() const { return BarrierMode != EBarrierMode::None; }
    void ChangeSelected(TOptional<EBarrierKind> Kind, TOptional<double> Yaw, bool bMirror);
    int32 Selected = INDEX_NONE;
    EDrag Drag = EDrag::None;
    bool bChanged = false;
    FVector2D Grab = FVector2D::ZeroVector;
    FVector2D Cursor = FVector2D::ZeroVector;
};
