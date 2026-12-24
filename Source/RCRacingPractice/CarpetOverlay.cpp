#include "CarpetOverlay.h"
#include "DrivingHelp.h"
#include "PracticeHelp.h"
#include "PracticeUI.h"
#include "CarpetEditor.h"
#include "Framework/Application/SlateApplication.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
    class SCarpetPanel : public SBorder
    {
    public:
        virtual FReply OnMouseMove(const FGeometry&, const FPointerEvent&) override { return FReply::Handled(); }
        virtual FReply OnMouseWheel(const FGeometry&, const FPointerEvent&) override { return FReply::Handled(); }
        virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent&) override { return FReply::Handled(); }
        virtual FReply OnMouseButtonDoubleClick(const FGeometry&, const FPointerEvent&) override { return FReply::Handled(); }
    };

    const FLinearColor PanelColor(.013f, .022f, .034f, .96f);
    const FLinearColor Mint(.24f, .92f, .62f);

    FText Text(const FString& Value) { return FText::FromString(Value); }

    TSharedRef<SButton> PracticeButton(TAttribute<FText> Label, TFunction<void()> Action,
        TAttribute<bool> Enabled = true)
    {
        return SNew(SButton).IsFocusable(false).ContentPadding(FMargin(14, 8))
            .IsEnabled(Enabled).HAlign(HAlign_Center)
            .OnClicked_Lambda([Action] { Action(); return FReply::Handled(); })
            [ SNew(STextBlock).Text(Label).Font(FCoreStyle::GetDefaultFontStyle("Bold", 16)) ];
    }

    FString Dimensions(const FCarpetLayout& Layout)
    {
        return FString::Printf(TEXT("%.2f × %.2f ft    %s"), Layout.Room.X / CmPerFoot,
            Layout.Room.Y / CmPerFoot, Layout.Sketch.bClosed ? TEXT("Closed") : TEXT("Open"));
    }
}

TSharedRef<SWidget> SCarpetOverlay::Button(FString Label, TFunction<void()> Action,
    TAttribute<bool> Enabled, TAttribute<FSlateColor> Tint)
{
    const bool bListItem = Dialog == EDialog::Open || Dialog == EDialog::Summary;
    return SNew(SButton).ContentPadding(bListItem ? FMargin(8, 6) : FMargin(2, 3)).IsFocusable(false)
        .ButtonColorAndOpacity(Tint).IsEnabled(Enabled)
        .OnClicked_Lambda([this, Action] {
            if (Editor.IsValid()) Action();
            return FReply::Handled();
        })
        [ SNew(STextBlock).Text(Text(Label)).AutoWrapText(bListItem)
            .WrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping) ];
}

FVector2D SCarpetOverlay::EditorMargins() const
{
    const float DPI = GetCachedGeometry().GetAccumulatedLayoutTransform().GetScale();
    return FVector2D(TopBar->GetDesiredSize().Y, BottomBar->GetDesiredSize().Y) * DPI;
}

float SCarpetOverlay::DialogScale() const
{
    if (Dialog == EDialog::Help || Dialog == EDialog::Summary) return 1.f;
    return PracticeUI::ControlScale(GetCachedGeometry(), Dialog == EDialog::Profile ? 844 : 620);
}

float SCarpetOverlay::DialogHeight() const
{
    const float Height = GetCachedGeometry().GetLocalSize().Y;
    return Height > 0 ? FMath::Max(100.f, Height / DialogScale() - 36.f) : 640.f;
}

void SCarpetOverlay::Construct(const FArguments& Args)
{
    Editor = Args._Editor;
    const auto* Brush = FCoreStyle::Get().GetBrush("WhiteBrush");
    auto Tools = SNew(SHorizontalBox);
    auto Add = [&](TSharedRef<SWidget> W, FName WidgetTag = NAME_None) {
        W->SetTag(WidgetTag);
        Tools->AddSlot().AutoWidth().Padding(2, 0)[ W ];
    };
    const auto LayoutEnabled = TAttribute<bool>::CreateLambda([this] { return Editor.IsValid() && !Editor->Preview; });
    Add(Button(TEXT("New"), [this] { Show(EDialog::New); }, LayoutEnabled));
    Add(Button(TEXT("Open"), [this] { Show(EDialog::Open); }, LayoutEnabled));
    Add(Button(TEXT("Save"), [this] { Editor->SaveLayout(TEXT("")); }, LayoutEnabled));
    Add(Button(TEXT("Save As"), [this] { Show(EDialog::Copy); }, LayoutEnabled));
    Add(Button(TEXT("Undo"), [this] { Editor->Undo(); },
        TAttribute<bool>::CreateLambda([this] { return Editor.IsValid() && !Editor->History().Past.IsEmpty(); })));
    Add(Button(TEXT("Redo"), [this] { Editor->Redo(); },
        TAttribute<bool>::CreateLambda([this] { return Editor.IsValid() && !Editor->History().Future.IsEmpty(); })), TEXT("CarpetRedo"));
    Tools->AddSlot().FillWidth(1).VAlign(VAlign_Center).HAlign(HAlign_Center)
    [
        SNew(STextBlock).Text_Lambda([this] {
            return Editor.IsValid() ? Text(Editor->Layout.Name + (Editor->bDirty ? TEXT(" *") : TEXT(""))) : FText();
        }).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
    ];
    Add(Button(TEXT("Reports"), [this] { RunHistory(); }, LayoutEnabled));
    Add(Button(TEXT("Setup board"), [this] { Editor->OpenBoard(); }, LayoutEnabled));
    Add(Button(TEXT("Help  (?)"), [this] { Show(EDialog::Help); }), TEXT("CarpetHelp"));
    Add(Button(TEXT("Drive"), [this] { Editor->Drive(); },
        TAttribute<bool>::CreateLambda([this] { return Editor.IsValid() && Editor->CanDrive(); }), FSlateColor(Mint)), TEXT("CarpetDrive"));

    auto Modes = SNew(SHorizontalBox);
    const TCHAR* Labels[] = {TEXT("Centerline"), TEXT("Left edge"), TEXT("Right edge"), TEXT("Start pose")};
    for (int32 I = 0; I < 4; ++I)
    {
        Modes->AddSlot().AutoWidth().Padding(2, 0)
        [
            Button(Labels[I], [this, I] {
                ResetSelection(true);
                bStart = I == 3;
                if (!bStart) Path = ECarpetPath(I);
            }, true, TAttribute<FSlateColor>::CreateLambda([this, I] {
                return FSlateColor(!bSection && !bTiming && !bJumps && !EditingBarriers() && (bStart ? 3 : int32(Path)) == I ? Mint : FLinearColor::White);
            }))
        ];
    }
    Modes->AddSlot().AutoWidth().Padding(2, 0)
    [
        Button(TEXT("Jumps"), [this] {
            ResetSelection(true);
            bJumps = true;
        }, true, TAttribute<FSlateColor>::CreateLambda([this] { return FSlateColor(bJumps ? Mint : FLinearColor::White); }))
    ];
    Modes->AddSlot().AutoWidth().Padding(8, 0)
    [
        SNew(SButton).IsFocusable(false).ContentPadding(FMargin(2, 3))
        .IsEnabled_Lambda([this] { return Editor.IsValid() && Editor->Layout.Sketch.Center.Num() >= 3; })
        .OnClicked_Lambda([this] { Editor->ToggleLoop(); return FReply::Handled(); })
        [
            SNew(STextBlock).Text_Lambda([this] {
                return Text(Editor.IsValid() && Editor->Layout.Sketch.bClosed ? TEXT("Open loop") : TEXT("Close loop"));
            })
        ]
    ];
    Modes->AddSlot().AutoWidth()[ Button(TEXT("Timing loop"), [this] {
        ResetSelection(true);
        bTiming = true;
    }, true, TAttribute<FSlateColor>::CreateLambda([this] { return FSlateColor(bTiming ? Mint : FLinearColor::White); })) ];
    Modes->AddSlot().AutoWidth()[ Button(TEXT("Section"), [this] {
        ResetSelection(true);
        bSection = true;
    }, true, TAttribute<FSlateColor>::CreateLambda([this] { return FSlateColor(bSection ? Mint : FLinearColor::White); })) ];
    Modes->AddSlot().AutoWidth()
    [
        SNew(SBox).Visibility_Lambda([this] { return bSection ? EVisibility::Visible : EVisibility::Collapsed; })
        [ Button(TEXT("Test section"), [this] { Editor->TestSection(); },
            TAttribute<bool>::CreateLambda([this] { return Editor.IsValid() && Editor->Layout.Sketch.bHasSection; })) ]
    ];
    Modes->AddSlot().AutoWidth()[ Button(TEXT("Fit"), [this] { Editor->FitView(); }) ];

    Modes->SetVisibility(TAttribute<EVisibility>::CreateLambda([this] {
        return Editor.IsValid() && Editor->Preview ? EVisibility::Collapsed : EVisibility::Visible;
    }));
    auto PreviewTools = SNew(SHorizontalBox).Visibility_Lambda([this] {
        return Editor.IsValid() && Editor->Preview ? EVisibility::Visible : EVisibility::Collapsed;
    });
    const auto Conflicts = TAttribute<bool>::CreateLambda([this] {
        return Editor.IsValid() && Editor->Preview && !Editor->Preview->Validation.IsValid();
    });
    PreviewTools->AddSlot().AutoWidth()[ Button(TEXT("Next conflict"), [this] { Editor->NextConflict(); }, Conflicts) ];
    PreviewTools->AddSlot().AutoWidth()[ Button(TEXT("Connect joints"), [this] { Editor->ConnectRails(); }, Conflicts) ];
    PreviewTools->AddSlot().AutoWidth()[ Button(TEXT("Cancel preview"), [this] { Editor->CancelPreview(); }) ];
    auto Apply = Button(TEXT("Apply / replace rails"), [this] { Editor->ApplyRails(); },
        TAttribute<bool>::CreateLambda([this] { return Editor.IsValid() && Editor->CanApplyRails(); }), FSlateColor(Mint));
    Apply->SetTag(TEXT("CarpetApply"));
    PreviewTools->AddSlot().AutoWidth()[ Apply ];

    auto BarrierTools = SNew(SHorizontalBox).Visibility_Lambda([this] {
        return bJumps && Editor.IsValid() && !Editor->Preview ? EVisibility::Collapsed : EVisibility::Visible;
    });
    auto AddBarrierTool = [&](TSharedRef<SWidget> W) { BarrierTools->AddSlot().AutoWidth().Padding(2, 0)[W]; };
    AddBarrierTool(Button(TEXT("Add rail"), [this] { SelectRails(); }));
    AddBarrierTool(Button(TEXT("Dots"), [this] {
        ResetSelection(true);
        BarrierMode = EBarrierMode::Dots;
    }, LayoutEnabled));
    const TCHAR* Pieces[] = {TEXT("4 ft"), TEXT("8 ft"), TEXT("45°"), TEXT("90°"), TEXT("135°")};
    for (auto Kind : {EBarrierKind::FourFeet, EBarrierKind::EightFeet, EBarrierKind::Bend45,
        EBarrierKind::Bend90, EBarrierKind::Bend135})
    {
        AddBarrierTool(Button(Pieces[int32(Kind)], [this, Kind] {
            PieceKind = Kind;
            if (BarrierMode != EBarrierMode::Rails) SelectRails();
            ChangeSelected(Kind, {}, false);
        }));
    }
    AddBarrierTool(SNew(SEditableTextBox).MinDesiredWidth(65).HintText(Text(TEXT("Yaw °")))
        .SelectAllTextWhenFocused(true)
        .OnTextCommitted_Lambda([this](const FText& Value, ETextCommit::Type Commit) {
            const auto V = Value.ToString();
            if (Commit == ETextCommit::OnEnter && V.IsNumeric()) ChangeSelected({}, FCString::Atod(*V), false);
        }));
    AddBarrierTool(Button(TEXT("Mirror bend"), [this] { ChangeSelected({}, {}, true); }));
    AddBarrierTool(Button(TEXT("Fit from edges"), [this] { Editor->PreviewRails(); }, LayoutEnabled));

    // Child buttons receive clicks first. Stop unhandled panel clicks here
    // before they bubble up to the drawing surface.
    auto EditorPanel = [this, Brush](FName WidgetTag) {
        return SNew(SCarpetPanel).Tag(WidgetTag).BorderImage(Brush).BorderBackgroundColor(PanelColor).Padding(4)
            .Visibility_Lambda([this] { return Editor.IsValid() && !Editor->Stand ? EVisibility::Visible : EVisibility::Collapsed; });
    };
    auto Toolbar = EditorPanel(TEXT("CarpetToolbar"));
    Toolbar->SetContent(Tools);
    auto Footer = EditorPanel(TEXT("CarpetFooter"));
    Footer->SetContent(
        SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[ Modes ]
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
        [
            SNew(SHorizontalBox).Visibility_Lambda([this] {
                return Editor.IsValid() && !Editor->Preview && bTiming ? EVisibility::Visible : EVisibility::Collapsed;
            })
            + SHorizontalBox::Slot().AutoWidth().Padding(12,0)[ Button(TEXT("Sector lines"), [this] {
                ResetSelection();
                bSectors = !bSectors;
            }, TAttribute<bool>::CreateLambda([this] { return Editor.IsValid() && (bSectors || Editor->HasTimingLoop()); }),
                TAttribute<FSlateColor>::CreateLambda([this] { return FSlateColor(bSectors ? Mint : FLinearColor::White); })) ]
            + SHorizontalBox::Slot().AutoWidth()[ Button(TEXT("− 0.5 s"), [this] { Editor->SetMarshalDelay(Editor->Delay-.5); }) ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10,0)
            [ SNew(STextBlock).Text_Lambda([this] { return Editor.IsValid() ?
                Text(FString::Printf(TEXT("Marshal delay   %.1f s"),Editor->Delay)) : FText(); }) ]
            + SHorizontalBox::Slot().AutoWidth()[ Button(TEXT("+ 0.5 s"), [this] { Editor->SetMarshalDelay(Editor->Delay+.5); }) ]
            + SHorizontalBox::Slot().AutoWidth().Padding(12,0)[ Button(TEXT("Valid lap range"), [this] { LapRangeEditor(); }) ]
        ]
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[ PreviewTools ]
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[ BarrierTools ]
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[ JumpTools() ]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)
        [ SNew(STextBlock).Text(this, &SCarpetOverlay::ToolHint).ColorAndOpacity(Mint)
            .Justification(ETextJustify::Center).AutoWrapText(true) ]
        + SVerticalBox::Slot().AutoHeight()
        [ SNew(STextBlock).Text(this, &SCarpetOverlay::Status).Justification(ETextJustify::Center).AutoWrapText(true) ]);

    auto BarScale = [this] { return PracticeUI::ControlScale(GetCachedGeometry(), bSection ? 910 : 840); };
    TopBar = SNew(SDPIScaler).DPIScale_Lambda(BarScale)[ Toolbar ];
    BottomBar = SNew(SDPIScaler).DPIScale_Lambda(BarScale)[ Footer ];

    auto PracticeControls = SNew(SHorizontalBox);
    PracticeControls->AddSlot().AutoWidth()
    [
        SNew(SBox).Padding(0, 0, 8, 0).Visibility_Lambda([this] {
            return Editor.IsValid() && Editor->Practice != INDEX_NONE ? EVisibility::Visible : EVisibility::Collapsed;
        })
        [ PracticeButton(Text(TEXT("Retry   [T]")), [this] { if (Editor.IsValid()) Editor->RetryJump(); }) ]
    ];
    PracticeControls->AddSlot().AutoWidth()
    [
        SNew(SBox).Padding(0, 0, 8, 0).Visibility_Lambda([this] {
            return Editor.IsValid() && Editor->ActiveRun ? EVisibility::Visible : EVisibility::Collapsed;
        })
        [ PracticeButton(Text(TEXT("Marshal")), [this] { if (Editor.IsValid()) Editor->Marshal(); },
            TAttribute<bool>::CreateLambda([this] { return Editor.IsValid() && !Editor->IsMarshalling(); })) ]
    ];
    PracticeControls->AddSlot().AutoWidth()
    [
        PracticeButton(TAttribute<FText>::CreateLambda([this] {
            return Text(Editor.IsValid() && Editor->ActiveRun ? TEXT("End Run   [E]") : TEXT("Return to editor   [E]"));
        }), [this] { if (Editor.IsValid()) Editor->ReturnToEditor(); })
    ];

    ChildSlot
    [
        SNew(SOverlay)
        + SOverlay::Slot().VAlign(VAlign_Top)[ TopBar.ToSharedRef() ]
        + SOverlay::Slot().VAlign(VAlign_Bottom)[ BottomBar.ToSharedRef() ]
        + SOverlay::Slot().VAlign(VAlign_Bottom).HAlign(HAlign_Right).Padding(16)
        [
            SNew(SVerticalBox).Visibility_Lambda([this] {
                return Editor.IsValid() && Editor->Stand ? EVisibility::Visible : EVisibility::Collapsed;
            })
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)
            [
                SNew(SBorder).BorderImage(Brush).BorderBackgroundColor(PanelColor).Padding(14, 8)
                .Visibility_Lambda([this] {
                    return Editor.IsValid() && (Editor->ActiveRun || Editor->Straight || Editor->Practice != INDEX_NONE)
                        ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
                })
                [
                    SNew(STextBlock).Text_Lambda([this] { return Editor.IsValid() ? Text(Editor->PracticeStatus()) : FText(); })
                    .Font(FCoreStyle::GetDefaultFontStyle("Bold", 24)).ColorAndOpacity(FLinearColor::White)
                    .Justification(ETextJustify::Right).WrapTextAt(520).AutoWrapText(true)
                ]
            ]
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0, 6, 0, 0)
            [
                SNew(SDPIScaler).DPIScale_Lambda([this] {
                    // Practice buttons already have 16 pt labels.
                    return PracticeUI::ControlScale(GetCachedGeometry(), 600) * (10.f / 16.f);
                })[ PracticeControls ]
            ]
        ]
        + SOverlay::Slot()
        [
            SNew(SBorder).BorderImage(Brush).BorderBackgroundColor(FLinearColor(0, 0, 0, .6f))
            .Visibility_Lambda([this] { return Dialog == EDialog::None ? EVisibility::Collapsed : EVisibility::Visible; })
            .HAlign(HAlign_Center).VAlign(VAlign_Center)
            [
                SNew(SDPIScaler).DPIScale(this, &SCarpetOverlay::DialogScale)
                [
                    SNew(SBorder).BorderImage(Brush).BorderBackgroundColor(PanelColor).Padding(12)
                    [
                        SNew(SBox).WidthOverride_Lambda([this] {
                            if (Dialog == EDialog::Help) return FOptionalSize(PracticeHelp::Width);
                            return FOptionalSize(Dialog == EDialog::Summary ? 980 : Dialog == EDialog::Profile ? 808 : 580);
                        })
                        .MaxDesiredHeight_Lambda([this] {
                            if (Dialog == EDialog::Help) return FOptionalSize(PracticeHelp::MaxHeight);
                            return FOptionalSize(Dialog == EDialog::Summary ? 680.f : FMath::Min(DialogHeight(), 660.f));
                        })
                        [
                            SNew(SVerticalBox)
                            + SVerticalBox::Slot().AutoHeight()
                            [
                                SNew(SHorizontalBox).Visibility_Lambda([this] {
                                    return Dialog == EDialog::Summary || Dialog == EDialog::Help
                                        ? EVisibility::Visible : EVisibility::Collapsed;
                                })
                                + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                                [ SNew(STextBlock).Text_Lambda([this] {
                                    return Text(Dialog == EDialog::Help ? TEXT("Track editor and driving help") : TEXT("Practice reports"));
                                }).ColorAndOpacity(Mint)
                                    .Font(FCoreStyle::GetDefaultFontStyle("Bold", 24)).AutoWrapText(true) ]
                                + SHorizontalBox::Slot().AutoWidth()
                                [ PracticeButton(TAttribute<FText>::CreateLambda([this] {
                                    return Text(Dialog == EDialog::Help ? TEXT("Close  (?)") : TEXT("Close"));
                                }), [this] { Show(EDialog::None); }) ]
                            ]
                            + SVerticalBox::Slot().FillHeight(1)
                            [ SAssignNew(DialogScroll, SScrollBox) + SScrollBox::Slot()[ SAssignNew(Form, SVerticalBox) ] ]
                            + SVerticalBox::Slot().AutoHeight()[ SAssignNew(DialogActions, SVerticalBox) ]
                        ]
                    ]
                ]
            ]
        ]
    ];
}

FText SCarpetOverlay::ToolHint() const
{
    if (!Editor.IsValid() || Editor->Stand) return FText();
    if (Editor->Preview) return Text(Editor->CanApplyRails() ?
        TEXT("Apply replaces rails and keeps dots. Cancel discards preview edits.") :
        TEXT("Drag to snap, swap a piece or try Connect joints. If the catalog cannot fit, cancel and revise the edges."));
    if (bSection) return Text(TEXT("Click to mark the approach and drag to aim. Test section starts untimed practice. Delete removes the mark."));
    if (bSectors) return Text(TEXT("Click in the lane to add a split. Drag a line to move it. Delete removes the selected split. R reverses the order."));
    if (bTiming) return Text(TEXT("Click in a closed lane to place or move the loop. R reverses direction. Delete removes the loop and splits."));
    if (bSettingApproach) return Text(TEXT("Click the saved start for this jump and drag to aim the buggy."));
    if (bJumps) return Text(TEXT("Click to place the lip or deck entry. Drag to move. Double-click to edit. Delete removes the jump."));
    if (EditingBarriers()) return Text(TEXT("Click to add, drag to move or press Delete to remove. Choose a type to swap. Enter yaw and press Enter to rotate."));
    const auto& Sketch = Editor->Layout.Sketch;
    if (Sketch.Center.Num() < 2)
    {
        if (bStart || Path != ECarpetPath::Center)
            return Text(TEXT("Choose Centerline and click two spots on the carpet to draw a lane."));
        return Text(Sketch.Center.IsEmpty() ? TEXT("Click the carpet to place your first centerline point.") :
            TEXT("Click another spot to draw the first section. Both edges appear automatically."));
    }
    if (bStart) return Text(TEXT("Click inside the lane and drag in the direction the buggy should face. Then choose Drive."));
    if (Path == ECarpetPath::Left) return Text(TEXT("Drag an orange point to reshape the left edge. Double-click the edge to insert a point."));
    if (Path == ECarpetPath::Right) return Text(TEXT("Drag a green point to reshape the right edge. Double-click the edge to insert a point."));
    return Text(Sketch.bClosed ? TEXT("Drag a cyan point to reshape the loop. Double-click a segment to insert a point.") :
        TEXT("Click to extend the centerline. Drag a cyan point to move it. Press Delete to remove it."));
}

void SCarpetOverlay::DrawingGuide()
{
    auto Section = [this](const TCHAR* Heading, const FString& Instructions)
    {
        PracticeHelp::AddSection(*Form, Heading, Instructions, Mint);
    };
    Section(TEXT("Driving and camera  ·  F1 or ? while driving"),DrivingHelp::Driving);
    Section(TEXT("Steering setup"),DrivingHelp::Steering);
    Section(TEXT("Flysky radio  ·  while driving"),DrivingHelp::RadioKeys());
    Section(TEXT("Calibration"),DrivingHelp::CalibrationGuide());
    Section(TEXT("Track editor  ·  Draw the centerline"),
        TEXT("Select Centerline and left-click two spots on the carpet. Keep clicking to extend the cyan line. ")
        TEXT("Both edges follow automatically. After three points, choose Close loop to connect the ends."));
    Section(TEXT("Shape a turn"),
        TEXT("Select Left edge (orange) or Right edge (green). Drag a point to move just that edge. ")
        TEXT("For a hairpin, double-click the line to add points at the entrance, middle and exit."));
    Section(TEXT("Edit points"),
        TEXT("Click a point to select it, then press Delete to remove it. Ctrl+Z undoes an edit. Ctrl+Y redoes it."));
    Section(TEXT("Move around"),
        TEXT("Hold the middle mouse button and drag to pan. Scroll to zoom at the pointer. Fit shows the whole room."));
    Section(TEXT("Fit rails"),
        TEXT("Fit from edges proposes fixed catalog pieces. Dots stay in place. Save and Drive resume after Apply or Cancel. ")
        TEXT("Red endpoints mark gaps over 1 mm. Red rails overlap or extend outside the carpet. Open runs may have free ends."));
    Section(TEXT("Resolve conflicts"),
        TEXT("Next conflict selects a problem. Drag a piece close to a joint to snap it. Enter yaw in degrees and press Enter, ")
        TEXT("mirror a bend, choose a replacement size or press Delete. To insert, choose Add rail, a size and an empty spot. ")
        TEXT("Connect joints adjusts both runs. Undo and Redo affect only the preview. If pieces cannot fit, cancel and reshape the edges."));
    Section(TEXT("Keep or discard"),
        TEXT("Apply / replace rails requires continuous runs without overlaps or outside pieces. Undo restores the previous rails. ")
        TEXT("Cancel preview discards the proposal. Place independent green dots with Dots after leaving preview."));
    Section(TEXT("Jumps"),
        TEXT("Choose Double, Drop-off or Corner tabletop and click at the lip or deck entry. Drag to move. Attach snaps to the centerline and follows edits. ")
        TEXT("Enter absolute yaw when free or an offset when attached. Detach keeps the current pose. Duplicate creates a free copy. ")
        TEXT("Double-click for the side view. Drag handles or type dimensions. Apply commits one edit. Cancel discards it."));
    Section(TEXT("Raised barriers"),
        TEXT("Place rails and dots fully on a ramp or deck to attach them. They move and copy with the jump and stay in place during rail fitting. ")
        TEXT("In the tabletop profile, drag the exit to set the turn and the white handles to move the inside rail."));
    Section(TEXT("Setup board"),
        TEXT("Select a spring collar or upper link, or enter ride height and camber targets. ")
        TEXT("Save Setup works before you load a track. Save & Drive starts at a clear start pose. F3 opens the board while driving."));
    Section(TEXT("Practice a jump"),
        TEXT("Select a jump, choose Set approach and drag from the buggy position toward the jump. Test jump starts manual driving. ")
        TEXT("W adds throttle, S brakes. In flight these pitch up and down. T retries, Tab changes camera, F2 adjusts the stand and E returns."));
    Section(TEXT("Try the track"),
        TEXT("Fix any red crosses. Select Start pose, then click inside the lane and drag to aim the buggy. ")
        TEXT("Choose Drive for the driver’s stand, even on an open section. Press E to return and Ctrl+S to save."));
    Section(TEXT("Time a practice run"),
        TEXT("Close the circuit. Select Timing loop and click inside the lane. Choose Sector lines to add splits. ")
        TEXT("Cross the numbered lines in order. Missing a split invalidates the lap. R reverses direction. ")
        TEXT("Drive the out-lap, then cross the stripe in the arrow direction to start lap one. E ends the run and saves completed laps."));
    Section(TEXT("Recover or retry"),
        TEXT("Set the marshal delay under Timing loop. During a timed run choose Marshal, then release the controls. Timing continues. ")
        TEXT("For untimed practice choose Section, click and drag to mark an approach, then Test section. T retries. ")
        TEXT("In radio setup press H or G and tap a different transmitter button for each action. Delete clears that binding."));
}

void SCarpetOverlay::ShowSummary()
{
    ShowReports(Editor->LastRunSlot());
}

FText SCarpetOverlay::Status() const
{
    if (!Editor.IsValid() || Editor->Stand) return FText();
    if (Editor->Preview)
    {
        const auto& V = Editor->Preview->Validation;
        const auto Summary = Editor->CanApplyRails() ? FString(TEXT("All connections valid")) :
            FString::Printf(TEXT("%d gaps | %d overlaps | %d outside floor | %d ramp hits"), V.Gaps.Num(), V.Overlaps.Num(), V.Outside, V.RampHits);
        return Text(FString::Printf(TEXT("Rail preview | %d pieces | %s"), Editor->Preview->Rails.Num(), *Summary));
    }
    const auto& Check = Editor->JumpCheck;
    if (!Check.Problem.IsEmpty()) return Text(Check.Problem + TEXT("  ") + Editor->Notice);
    if (Check.bStartBlocked && !JumpSelected()) return Text(TEXT("Move the start clear of the ramp."));
    if (JumpSelected() && !bSettingApproach)
    {
        const auto& J = Editor->Layout.Jumps[Selected];
        const auto Widths = J.EndWidths();
        const auto WidthText = J.FittedSides.IsEmpty() ?
            FString::Printf(TEXT("Width %.2f ft / %.1f cm"),Widths.X/CmPerFoot,Widths.X) :
            FString::Printf(TEXT("Entry %.2f ft · Exit %.2f ft"),Widths.X/CmPerFoot,Widths.Y/CmPerFoot);
        return Text(FString::Printf(TEXT("%s  %.1f°     %s     %s   %s   %s"),
            J.Attachment.bAttached ? TEXT("Attached · offset") : TEXT("Free · yaw"),
            J.Attachment.bAttached ? J.Attachment.RelativeYaw : J.Yaw, *WidthText,
            *FJumpValidation::ApproachError(Editor->Layout, Selected), *Check.Warning,
            Check.bStartBlocked ? TEXT("Start blocked by ramp.") : *Editor->Notice));
    }
    const auto& L = Editor->Layout;
    const auto& Geometry = Editor->Geometry;
    double Distance;
    const auto Section = Geometry.Measure(Geometry.Paths[0].NearestKey(Cursor, Distance));
    const double Width = Section ? Section->Width() : L.Lane;
    const FString Hint = !Editor->DriveCheck.Problem.IsEmpty() ? Editor->DriveCheck.Problem :
        !Geometry.Problem.IsEmpty() ? Geometry.Problem :
        Editor->TimingLoop && Editor->TimingLoop->OverlapCount ? TEXT("Timing lines overlap. Move or delete a sector line.") :
        !L.Sketch.bHasStart ? TEXT("Place a start pose") :
        Editor->TimingLoop ? TEXT("Ready · Timed practice") :
        L.Sketch.bTimingLoop && L.Sketch.bClosed ? TEXT("Move the timing loop") : TEXT("Ready to drive");
    const auto Clearance=Editor->RailClearance(Cursor);
    const FString RailWidth=Clearance ? FString::Printf(TEXT("Rail clearance %.2f ft"),Clearance.GetValue()/CmPerFoot) : TEXT("Rail clearance unavailable");
    const FString Stale=!L.FittedEdges.IsEmpty() && L.FittedEdges!=Editor->EdgeSignature() ? TEXT(" — edges changed; refit available") : TEXT("");
    return Text(Check.Warning+TEXT("  ")+RailWidth+Stale+TEXT("    ")+FString::Printf(TEXT("%s     %s %.2f ft / %.4f m     %s    %s"), *Dimensions(L),
        Section ? TEXT("Drawn width") : TEXT("Default"), Width / CmPerFoot, Width / 100, *Hint, *Editor->Notice));
}

void SCarpetOverlay::Field(int32 Index, const TCHAR* Label, FString Value)
{
    auto Row = SNew(SHorizontalBox);
    Row->AddSlot().FillWidth(1).VAlign(VAlign_Center)[ SNew(STextBlock).Text(Text(Label)) ];
    Row->AddSlot().FillWidth(2)[ SAssignNew(Values[Index], SEditableTextBox).Text(Text(Value)).SelectAllTextWhenFocused(true) ];
    if (Index)
        Row->AddSlot().FillWidth(1.5).VAlign(VAlign_Center).Padding(6, 0)
        [
            SNew(STextBlock).Text_Lambda([this, Index] {
                const FString Feet = Values[Index]->GetText().ToString();
                return Feet.IsNumeric() ? Text(FString::Printf(TEXT("ft   %.4f m"), FCString::Atod(*Feet) * .3048)) : Text(TEXT("ft"));
            })
        ];
    Form->AddSlot().AutoHeight().Padding(0, 4)[ Row ];
}

void SCarpetOverlay::Confirm(TFunction<bool()> Action)
{
    if (!Editor->bDirty)
    {
        if (Action()) Show(EDialog::None);
        else Error = TEXT("Could not open layout. Your current layout is unchanged.");
        return;
    }
    Show(EDialog::Discard);
    Form->AddSlot().AutoHeight().Padding(0, 5)
    [
        Button(TEXT("Discard changes"), [this, Action] {
            if (Action()) Show(EDialog::None);
            else Error = TEXT("Open failed. Your current layout is unchanged.");
        })
    ];
}

void SCarpetOverlay::Show(EDialog Mode)
{
    Dialog = Mode;
    Error.Reset();
    Form->ClearChildren();
    DialogActions->ClearChildren();
    DialogScroll->ScrollToStart();
    if (Mode == EDialog::Summary) return;
    if (Mode == EDialog::None)
    {
        FSlateApplication::Get().SetKeyboardFocus(AsShared());
        return;
    }
    if (Mode == EDialog::Profile)
    {
        ProfileEditor();
        return;
    }
    if (Mode == EDialog::Help)
    {
        DrawingGuide();
        return;
    }
    const TCHAR* Title = Mode == EDialog::New ? TEXT("New carpet layout") :
        Mode == EDialog::Copy ? TEXT("Save a copy") : Mode == EDialog::Open ? TEXT("Open layout") :
        TEXT("Discard unsaved changes?");
    Form->AddSlot().AutoHeight().Padding(0, 0, 0, 12)
    [ SNew(STextBlock).Text(Text(Title)).Font(FCoreStyle::GetDefaultFontStyle("Bold", 15)) ];
    if (Mode == EDialog::Open)
    {
        Form->AddSlot().AutoHeight().Padding(0, 3)
        [ Button(TEXT("Demo    ·    Carpet club    ·    85 × 40 ft    Closed"), [this] {
            Confirm([this] { Editor->LoadDemo(); return true; });
        }) ];
        const auto& Room = FCarpetLayout::NorCalRoomFeet;
        Form->AddSlot().AutoHeight().Padding(0, 3)
        [ Button(FString::Printf(TEXT("Preset    ·    Nor-Cal Hobbies CCW    ·    %g × %g ft    Closed"), Room.X, Room.Y), [this] {
            Confirm([this] { Editor->LoadNorCalCCW(); return true; });
        }) ];
        Form->AddSlot().AutoHeight().Padding(0, 3)
        [ Button(TEXT("Demo    ·    Double practice    ·    85 × 40 ft    Open"), [this] {
            Confirm([this] { Editor->LoadDoublePractice(); return true; });
        }) ];
        const auto* Library = UCarpetLibrary::Read(Editor->LibrarySlot());
        if (!Library) Error = TEXT("Could not read saved layouts.");
        else for (const auto& Item : Library->Layouts)
        {
            Form->AddSlot().AutoHeight().Padding(0, 3)
            [ Button(Item.Name + TEXT("    ·    ") + Dimensions(Item), [this, Id = Item.Id] {
                Confirm([this, Id] { return Editor->OpenLayout(Id); });
            }) ];
        }
    }
    if (Mode == EDialog::New || Mode == EDialog::Copy)
    {
        Field(0, TEXT("Layout name"), Mode == EDialog::New ? FString() : Editor->Layout.Name + TEXT(" copy"));
        if (Mode == EDialog::New)
        {
            Field(1, TEXT("Length"), TEXT("85.00"));
            Field(2, TEXT("Width"), TEXT("40.00"));
            Field(3, TEXT("Lane width"), TEXT("8.00"));
        }
        Form->AddSlot().AutoHeight().Padding(0, 10, 0, 2)
        [
            Button(Mode == EDialog::New ? TEXT("Create layout") : TEXT("Save As"), [this, Mode] {
                const FString Name = Values[0]->GetText().ToString().TrimStartAndEnd();
                if (Name.IsEmpty()) { Error = TEXT("Enter a layout name."); return; }
                if (Mode == EDialog::Copy)
                {
                    if (Editor->SaveLayout(Name)) Show(EDialog::None);
                    else Error = TEXT("Could not save copy.");
                    return;
                }
                double Feet[3];
                for (int32 I = 0; I < 3; ++I)
                {
                    const FString Input = Values[I+1]->GetText().ToString().TrimStartAndEnd();
                    Feet[I] = FCString::Atod(*Input);
                    if (!Input.IsNumeric() || Feet[I] <= 0 || !FMath::IsFinite(Feet[I] * CmPerFoot))
                    {
                        Error = TEXT("Enter positive dimensions in feet.");
                        return;
                    }
                }
                Confirm([this, Name, Feet] { return Editor->NewLayout(Name, {Feet[0], Feet[1]}, Feet[2]); });
            })
        ];
    }
    DialogActions->AddSlot().AutoHeight().Padding(0, 4)[ Button(TEXT("Cancel"), [this] { Show(EDialog::None); }) ];
    DialogActions->AddSlot().AutoHeight()[ SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FLinearColor(1, .4f, .32f))
        .Text_Lambda([this] { return Text(Error); }) ];
}

void SCarpetOverlay::SetDriving(bool bDriving)
{
    if (bDriving && Dialog == EDialog::Summary)
    {
        Dialog = EDialog::None;
        Form->ClearChildren();
    }
    SetVisibility(bDriving ? EVisibility::SelfHitTestInvisible : EVisibility::Visible);
    if (!bJumps) ResetSelection();
    bSettingApproach = false;
}

void SCarpetOverlay::ResetSelection(bool bResetTool)
{
    Selected = INDEX_NONE;
    bSettingApproach = false;
    Drag = EDrag::None;
    if (bResetTool)
    {
        bTiming = false;
        bSectors = false;
        bSection = false;
        BarrierMode = EBarrierMode::None;
        bJumps = false;
        Path = ECarpetPath::Center;
        bStart = false;
        Cursor = FVector2D::ZeroVector;
    }
}

void SCarpetOverlay::SelectRails(int32 Index)
{
    ResetSelection(true);
    BarrierMode = EBarrierMode::Rails;
    Selected = Index;
}

void SCarpetOverlay::ChangeSelected(TOptional<EBarrierKind> Kind, TOptional<double> Yaw, bool bMirror)
{
    if (Editor.IsValid() && EditingBarriers()) Editor->ChangeBarrier(Selected, Kind, Yaw, bMirror);
}
