#include "CarpetOverlay.h"
#include "CarpetEditor.h"
#include "Framework/Application/SlateApplication.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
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

    const FLinearColor Panel(.013f, .022f, .034f, .96f);
    const FLinearColor Mint(.24f, .92f, .62f);

    FText Text(const FString& Value) { return FText::FromString(Value); }

    FString Dimensions(const FCarpetLayout& Layout)
    {
        return FString::Printf(TEXT("%.2f × %.2f ft    %s"), Layout.Room.X / CmPerFoot,
            Layout.Room.Y / CmPerFoot, Layout.Sketch.bClosed ? TEXT("Closed") : TEXT("Open"));
    }
}

TSharedRef<SWidget> SCarpetOverlay::Button(FString Label, TFunction<void()> Action,
    TAttribute<bool> Enabled, TAttribute<FSlateColor> Tint)
{
    return SNew(SButton).Text(Text(Label)).ContentPadding(FMargin(10, 6)).IsFocusable(false)
        .ButtonColorAndOpacity(Tint).IsEnabled(Enabled)
        .OnClicked_Lambda([this, Action] {
            if (Editor.IsValid()) Action();
            return FReply::Handled();
        });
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
    Add(Button(TEXT("New"), [this] { Show(EDialog::New); }));
    Add(Button(TEXT("Open"), [this] { Show(EDialog::Open); }));
    Add(Button(TEXT("Save"), [this] { Editor->SaveLayout(TEXT("")); }));
    Add(Button(TEXT("Save As"), [this] { Show(EDialog::Copy); }));
    Add(Button(TEXT("Undo"), [this] { Editor->Undo(); },
        TAttribute<bool>::CreateLambda([this] { return Editor.IsValid() && !Editor->Past.IsEmpty(); })));
    Add(Button(TEXT("Redo"), [this] { Editor->Redo(); },
        TAttribute<bool>::CreateLambda([this] { return Editor.IsValid() && !Editor->Future.IsEmpty(); })), TEXT("CarpetRedo"));
    Tools->AddSlot().FillWidth(1).VAlign(VAlign_Center).HAlign(HAlign_Center)
    [
        SNew(STextBlock).Text_Lambda([this] {
            return Editor.IsValid() ? Text(Editor->Layout.Name + (Editor->bDirty ? TEXT(" *") : TEXT(""))) : FText();
        }).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
    ];
    Add(Button(TEXT("Help  (?)"), [this] { Show(EDialog::Help); }), TEXT("CarpetHelp"));
    Add(Button(TEXT("Drive"), [this] { Editor->Drive(); },
        TAttribute<bool>::CreateLambda([this] { return Editor.IsValid() && Editor->Geometry.CanDrive(); }), FSlateColor(Mint)));

    auto Modes = SNew(SHorizontalBox);
    const TCHAR* Labels[] = {TEXT("Centerline"), TEXT("Left edge"), TEXT("Right edge"), TEXT("Start pose")};
    for (int32 I = 0; I < 4; ++I)
    {
        Modes->AddSlot().AutoWidth().Padding(2, 0)
        [
            Button(Labels[I], [this, I] {
                ResetSelection();
                BarrierMode = 0;
                bStart = I == 3;
                if (!bStart) Path = ECarpetPath(I);
            }, true, TAttribute<FSlateColor>::CreateLambda([this, I] {
                return FSlateColor(!BarrierMode && (bStart ? 3 : int32(Path)) == I ? Mint : FLinearColor::White);
            }))
        ];
    }
    Modes->AddSlot().AutoWidth().Padding(8, 0)
    [
        SNew(SButton).IsFocusable(false).ContentPadding(FMargin(10, 6))
        .IsEnabled_Lambda([this] { return Editor.IsValid() && Editor->Layout.Sketch.Center.Num() >= 3; })
        .OnClicked_Lambda([this] { Editor->ToggleLoop(); return FReply::Handled(); })
        [
            SNew(STextBlock).Text_Lambda([this] {
                return Text(Editor.IsValid() && Editor->Layout.Sketch.bClosed ? TEXT("Open loop") : TEXT("Close loop"));
            })
        ]
    ];
    Modes->AddSlot().AutoWidth()[ Button(TEXT("Fit"), [this] { Editor->Pan = FVector2D::ZeroVector; Editor->Zoom = 1; }) ];

    auto BarrierTools = SNew(SHorizontalBox);
    auto AddBarrierTool = [&](TSharedRef<SWidget> W) { BarrierTools->AddSlot().AutoWidth().Padding(2,0)[W]; };
    AddBarrierTool(Button(TEXT("Rails"), [this] { ResetSelection(); BarrierMode=1; bStart=false; }));
    AddBarrierTool(Button(TEXT("Dots"), [this] { ResetSelection(); BarrierMode=2; bStart=false; }));
    const TCHAR* Pieces[] = {TEXT("4 ft"),TEXT("8 ft"),TEXT("45°"),TEXT("90°"),TEXT("135°")};
    for (int32 K=0;K<5;++K) AddBarrierTool(Button(Pieces[K],[this,K] {
        PieceKind=K;
        if (BarrierMode==1 && Editor->Layout.Barriers.IsValidIndex(Selected)) {
            Editor->BeginEdit(); Editor->Layout.Barriers[Selected].Kind=K; Editor->RebuildBarriers();
        }
    }));
    AddBarrierTool(SNew(SEditableTextBox).MinDesiredWidth(65).HintText(Text(TEXT("Yaw °")))
        .OnTextCommitted_Lambda([this](const FText& Value,ETextCommit::Type) {
            const auto V=Value.ToString(); const double Angle=FCString::Atod(*V);
            if (BarrierMode && Editor->Layout.Barriers.IsValidIndex(Selected) && V.IsNumeric() && FMath::IsFinite(Angle)) {
                Editor->BeginEdit(); Editor->Layout.Barriers[Selected].Yaw=Angle; Editor->RebuildBarriers();
            }
        }));
    AddBarrierTool(Button(TEXT("Mirror bend"),[this] {
        if (BarrierMode==1 && Editor->Layout.Barriers.IsValidIndex(Selected)) {
            Editor->BeginEdit(); auto& B=Editor->Layout.Barriers[Selected]; B.bMirror=!B.bMirror; Editor->RebuildBarriers();
        }
    }));
    AddBarrierTool(Button(TEXT("Fit from edges"),[this] { Editor->PreviewRails(); }));
    AddBarrierTool(Button(TEXT("Apply / replace rails"),[this] { Editor->ApplyRails(); ResetSelection(); },
        TAttribute<bool>::CreateLambda([this]{return Editor->bRailPreview;})));
    AddBarrierTool(Button(TEXT("Cancel preview"),[this] { Editor->bRailPreview=false; Editor->Notice.Reset(); }));

    // Child buttons receive clicks first. Stop unhandled panel clicks here
    // before they bubble up to the drawing surface.
    auto EditorPanel = [this, Brush](FName WidgetTag) {
        return SNew(SCarpetPanel).Tag(WidgetTag).BorderImage(Brush).BorderBackgroundColor(Panel).Padding(7)
            .Visibility_Lambda([this] { return Editor.IsValid() && !Editor->Stand ? EVisibility::Visible : EVisibility::Collapsed; });
    };
    auto Toolbar = EditorPanel(TEXT("CarpetToolbar"));
    Toolbar->SetContent(Tools);
    auto Footer = EditorPanel(TEXT("CarpetFooter"));
    Footer->SetContent(
        SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[ Modes ]
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[ BarrierTools ]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 5, 0, 0)
        [ SNew(STextBlock).Text(this, &SCarpetOverlay::ToolHint).ColorAndOpacity(Mint)
            .Justification(ETextJustify::Center).AutoWrapText(true) ]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)
        [ SNew(STextBlock).Text(this, &SCarpetOverlay::Status).Justification(ETextJustify::Center).AutoWrapText(true) ]);

    ChildSlot
    [
        SNew(SOverlay)
        + SOverlay::Slot().VAlign(VAlign_Top)[ Toolbar ]
        + SOverlay::Slot().VAlign(VAlign_Bottom)[ Footer ]
        + SOverlay::Slot().VAlign(VAlign_Bottom).HAlign(HAlign_Right).Padding(16)
        [
            SNew(SBox).Visibility_Lambda([this] {
                return Editor.IsValid() && Editor->Stand ? EVisibility::Visible : EVisibility::Collapsed;
            })[ Button(TEXT("Return to editor   [E]"), [this] { Editor->ReturnToEditor(); }) ]
        ]
        + SOverlay::Slot()
        [
            SNew(SBorder).BorderImage(Brush).BorderBackgroundColor(FLinearColor(0, 0, 0, .6f))
            .Visibility_Lambda([this] { return Dialog == EDialog::None ? EVisibility::Collapsed : EVisibility::Visible; })
            .HAlign(HAlign_Center).VAlign(VAlign_Center)
            [
                SNew(SBorder).BorderImage(Brush).BorderBackgroundColor(Panel).Padding(18)
                [
                    SNew(SBox).WidthOverride(430).MaxDesiredHeight(430)
                    [ SNew(SScrollBox) + SScrollBox::Slot()[ SAssignNew(Form, SVerticalBox) ] ]
                ]
            ]
        ]
    ];
}

FText SCarpetOverlay::ToolHint() const
{
    if (!Editor.IsValid() || Editor->Stand) return FText();
    if (BarrierMode) return Text(TEXT("Click empty floor to place; drag a piece to move. Delete removes it. Choose a type to swap; enter yaw to rotate."));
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
    Form->AddSlot().AutoHeight().Padding(0, 0, 0, 6)
    [
        SNew(SHorizontalBox)
        + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
        [ SNew(STextBlock).Text(Text(TEXT("Drawing tools"))).Font(FCoreStyle::GetDefaultFontStyle("Bold", 15)) ]
        + SHorizontalBox::Slot().AutoWidth()
        [ Button(TEXT("Close  (?)"), [this] { Show(EDialog::None); }) ]
    ];
    auto Section = [this](const TCHAR* Heading, const TCHAR* Instructions)
    {
        Form->AddSlot().AutoHeight().Padding(0, 3)
        [ SNew(STextBlock).Text(Text(Heading)).ColorAndOpacity(Mint).Font(FCoreStyle::GetDefaultFontStyle("Bold", 11)) ];
        Form->AddSlot().AutoHeight().Padding(0, 0, 0, 7)
        [ SNew(STextBlock).Text(Text(Instructions)).AutoWrapText(true) ];
    };
    Section(TEXT("Draw the centerline"),
        TEXT("Select Centerline and left-click two spots on the carpet. Keep clicking to extend the cyan line. ")
        TEXT("Both edges follow automatically. After three points, choose Close loop to connect the ends."));
    Section(TEXT("Shape a turn"),
        TEXT("Select Left edge (orange) or Right edge (green). Drag a point to move just that edge. ")
        TEXT("For a hairpin, double-click the line to add points at the entrance, middle and exit."));
    Section(TEXT("Edit points"),
        TEXT("Click a point to select it, then press Delete to remove it. Ctrl+Z undoes an edit. Ctrl+Y redoes it."));
    Section(TEXT("Move around"),
        TEXT("Hold the middle mouse button and drag to pan. Scroll to zoom at the pointer. Fit shows the whole room."));
    Section(TEXT("Try the track"),
        TEXT("Fix any red crosses. Select Start pose, then click inside the lane and drag to aim the buggy. ")
        TEXT("Choose Drive for the driver’s stand, even on an open section. Press E to return and Ctrl+S to save."));
}

FText SCarpetOverlay::Status() const
{
    if (!Editor.IsValid() || Editor->Stand) return FText();
    const auto& L = Editor->Layout;
    const auto& Geometry = Editor->Geometry;
    double Distance;
    const auto Section = Geometry.Measure(Geometry.Paths[0].NearestKey(Cursor, Distance));
    const double Width = Section ? Section->Width() : L.Lane;
    const FString Hint = !Geometry.Problem.IsEmpty() ? Geometry.Problem :
        !L.Sketch.bHasStart ? TEXT("Place a start pose") : TEXT("Ready to drive");
    const auto Clearance=Editor->RailClearance(Cursor);
    const FString RailWidth=Clearance ? FString::Printf(TEXT("Rail clearance %.2f ft"),Clearance.GetValue()/CmPerFoot) : TEXT("Rail clearance unavailable");
    const FString Stale=!L.FittedEdges.IsEmpty() && L.FittedEdges!=Editor->EdgeSignature() ? TEXT(" — edges changed; refit available") : TEXT("");
    const FString BarrierNotice=Editor->BarrierProblem();
    return Text(RailWidth+Stale+TEXT("    ")+BarrierNotice+TEXT("    ")+FString::Printf(TEXT("%s     %s %.2f ft / %.4f m     %s    %s"), *Dimensions(L),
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
    if (Mode == EDialog::None)
    {
        FSlateApplication::Get().SetKeyboardFocus(AsShared());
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
        Form->AddSlot().AutoHeight().Padding(0, 3)
        [ Button(TEXT("Preset    ·    Nor-Cal Hobbies CCW    ·    85 × 40 ft    Closed"), [this] {
            Confirm([this] { Editor->LoadNorCalCCW(); return true; });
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
    Form->AddSlot().AutoHeight().Padding(0, 4)[ Button(TEXT("Cancel"), [this] { Show(EDialog::None); }) ];
    Form->AddSlot().AutoHeight()[ SNew(STextBlock).ColorAndOpacity(FLinearColor(1, .4f, .32f)).Text_Lambda([this] { return Text(Error); }) ];
}

void SCarpetOverlay::SetDriving(bool bDriving)
{
    SetVisibility(bDriving ? EVisibility::SelfHitTestInvisible : EVisibility::Visible);
    ResetSelection();
}

void SCarpetOverlay::ResetSelection(bool bResetTool)
{
    Selected = INDEX_NONE;
    Drag = EDrag::None;
    if (bResetTool)
    {
        BarrierMode = 0;
        Path = ECarpetPath::Center;
        bStart = false;
        Cursor = FVector2D::ZeroVector;
    }
}
