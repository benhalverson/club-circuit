#include "CarpetOverlay.h"
#include "CarpetEditor.h"
#include "B74Board.h"
#include "PlatformFeatures.h"
#include "SaveGameSystem.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
    const FLinearColor ReportAccent(.24f, .92f, .62f);
    const FLinearColor ReportWarning(1.f, .49f, .23f);

    TSharedRef<STextBlock> ReportLabel(const FString& Value, FLinearColor Tint = FLinearColor::White)
    {
        return SNew(STextBlock).Text(FText::FromString(Value)).AutoWrapText(true)
            .WrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping)
            .Font(FCoreStyle::GetDefaultFontStyle("Regular", 15)).ColorAndOpacity(Tint);
    }

    class SLapGraph : public SLeafWidget
    {
    public:
        SLATE_BEGIN_ARGS(SLapGraph) {}
        SLATE_END_ARGS()

        void Construct(const FArguments&, const TArray<FPracticeLap>& Laps, double MaxSeconds, int32 Count)
        {
            for (int32 I = 0; I < Laps.Num(); ++I)
            {
                const auto& Lap = Laps[I];
                Points.Add({FVector2f((I+.5f)/Count, 1.f-float(Lap.Duration/MaxSeconds)), Lap.bValid});
            }
        }

        virtual FVector2D ComputeDesiredSize(float) const override { return {200., 110.}; }

        virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out,
            int32 Layer, const FWidgetStyle&, bool) const override
        {
            const auto* Brush = FCoreStyle::Get().GetBrush("WhiteBrush");
            FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(), Brush, ESlateDrawEffect::None,
                FLinearColor(.035f, .065f, .09f));
            TArray<FVector2f> Line;
            for (const auto& Point : Points)
            {
                const auto P = FVector2f(4,4) + Point.Key * (FVector2f(G.GetLocalSize()) - FVector2f(8,8));
                if (Point.Value && !Line.IsEmpty())
                {
                    Line.Add(P);
                    FSlateDrawElement::MakeLines(Out, Layer+1, G.ToPaintGeometry(), Line,
                        ESlateDrawEffect::None, ReportAccent, true, 1.5f);
                }
                Line.Reset();
                if (Point.Value) Line.Add(P);
                FSlateDrawElement::MakeBox(Out, Layer+2, G.ToPaintGeometry(FVector2f(6,6),
                    FSlateLayoutTransform(P-FVector2f(3,3))), Brush, ESlateDrawEffect::None,
                    Point.Value ? ReportAccent : ReportWarning);
            }
            return Layer+2;
        }
    private:
        TArray<TPair<FVector2f,bool>> Points;
    };
}

void SCarpetOverlay::LapRangeEditor()
{
    Show(EDialog::Summary);
    Form->AddSlot().AutoHeight().Padding(0,12)[ ReportLabel(TEXT("Valid lap range in seconds   ·   Save the layout to keep changes.")) ];
    const auto& Range = Editor->Layout.Sketch.LapRange;
    for (int32 I = 0; I < 2; ++I)
    {
        Form->AddSlot().AutoHeight()[ ReportLabel(I ? TEXT("Maximum") : TEXT("Minimum")) ];
        Form->AddSlot().AutoHeight().Padding(0,4)
        [ SAssignNew(Values[I], SEditableTextBox).SelectAllTextWhenFocused(true)
            .Text(FText::FromString(FString::SanitizeFloat(I ? Range.Maximum : Range.Minimum))) ];
    }
    Form->AddSlot().AutoHeight().Padding(0,8)[ Button(TEXT("Apply range"), [this] {
        const auto Min = Values[0]->GetText().ToString().TrimStartAndEnd();
        const auto Max = Values[1]->GetText().ToString().TrimStartAndEnd();
        if (Min.IsNumeric() && Max.IsNumeric() && Editor->SetLapRange(FCString::Atod(*Min), FCString::Atod(*Max)))
            Show(EDialog::None);
        else Error = TEXT("Enter positive seconds. Maximum must be at least the minimum.");
    }) ];
    Form->AddSlot().AutoHeight()[ SNew(STextBlock).ColorAndOpacity(ReportWarning)
        .Text_Lambda([this] { return FText::FromString(Error); }) ];
}

void SCarpetOverlay::RunHistory(FString First)
{
    Show(EDialog::Summary);
    const bool Comparing = !First.IsEmpty();
    if (Comparing)
        Form->AddSlot().AutoHeight()[ Button(TEXT("Back to report"), [this, First] { ShowReports(First); }) ];
    TArray<FString> Slots;
    auto* System = IPlatformFeaturesModule::Get().GetSaveGameSystem();
    if (!System || !System->GetSaveGameNames(Slots, 0))
    {
        Form->AddSlot().AutoHeight()[ ReportLabel(TEXT("Could not read saved runs."), ReportWarning) ];
        return;
    }
    struct FEntry { FDateTime Start; FString Label, Slot; };
    TArray<FEntry> Runs;
    int32 Unreadable = 0;
    for (const auto& Slot : Slots)
    {
        if (Slot == First || !Slot.StartsWith(UPracticeRun::SlotPrefix())) continue;
        const auto* Run = UPracticeRun::Read(Slot);
        if (!Run) { ++Unreadable; continue; }
        Runs.Add({Run->StartedUtc, FString::Printf(TEXT("%s UTC    ·    %s    ·    %s    ·    %d %s"),
            *Run->StartedUtc.ToString(TEXT("%Y-%m-%d %H:%M:%S")), *Run->LayoutName,
            Run->bReverse ? TEXT("Reverse") : TEXT("Forward"), Run->CompletedCount(), Run->CompletedCount()==1 ? TEXT("lap") : TEXT("laps")), Slot});
    }
    Runs.Sort([](const FEntry& A, const FEntry& B) { return A.Start > B.Start; });
    if (Unreadable)
        Form->AddSlot().AutoHeight()[ ReportLabel(FString::Printf(TEXT("%d unreadable runs omitted."), Unreadable), ReportWarning) ];
    Form->AddSlot().AutoHeight().Padding(0,12)[ ReportLabel(Runs.IsEmpty() ?
        TEXT("No additional runs saved. Finish a timed session to add a report.") :
        Comparing ? TEXT("Choose the second run") : TEXT("Saved runs   ·   newest first"), ReportAccent) ];
    for (const auto& Entry : Runs)
        Form->AddSlot().AutoHeight().Padding(0,3)[ Button(Entry.Label, [this, First, Slot = Entry.Slot] {
            if (First.IsEmpty()) ShowReports(Slot);
            else ShowReports(First, Slot);
        }) ];
}

void SCarpetOverlay::ShowReports(FString First, FString Second)
{
    Show(EDialog::Summary);
    auto Controls = SNew(SHorizontalBox);
    Controls->AddSlot().AutoWidth()[ Button(TEXT("All reports"), [this] { RunHistory(); }) ];
    Controls->AddSlot().AutoWidth()[ Button(TEXT("Compare with…"), [this, First] { RunHistory(First); }) ];
    if (!Second.IsEmpty())
        Controls->AddSlot().AutoWidth()[ Button(TEXT("Show first only"), [this, First] { ShowReports(First); }) ];
    Form->AddSlot().AutoHeight().Padding(0,10)[ Controls ];

    TArray<const UPracticeRun*> Runs{UPracticeRun::Read(First)};
    if (!Second.IsEmpty()) Runs.Add(UPracticeRun::Read(Second));
    int32 Count = 0;
    double Peak = 0;
    TArray<FString> Keys;
    TMap<const UPracticeRun*, TMap<FString,FString>> Display;
    TMap<const UPracticeRun*, double> Fastest;
    for (const auto* Run : Runs)
    {
        if (!Run)
        {
            Form->AddSlot().AutoHeight()[ ReportLabel(TEXT("Cannot open this report."), ReportWarning) ];
            return;
        }
        Count = FMath::Max(Count, Run->Laps.Num());
        double& Best = Fastest.Add(Run, 0.);
        for (const auto& Lap : Run->Laps)
        {
            Peak = FMath::Max(Peak, Lap.Duration);
            if (Lap.bValid && (Best == 0. || Lap.Duration < Best)) Best = Lap.Duration;
        }
        const auto& Fields = Display.Add(Run, B74DisplayFields(Run->SetupFields));
        for (const auto& Field : Fields) Keys.AddUnique(Field.Key);
    }
    auto Row = [&](auto Cell) {
        auto Line = SNew(SHorizontalBox);
        for (const auto* Run : Runs)
            Line->AddSlot().FillWidth(1).Padding(0,1,12,1)[ Cell(*Run) ];
        Form->AddSlot().AutoHeight()[ Line ];
    };
    Row([](const UPracticeRun& Run) { return ReportLabel(Run.Statistics()); });
    if (Count)
    {
        Form->AddSlot().AutoHeight().Padding(0,10)[ ReportLabel(FString::Printf(
            TEXT("Lap 1 → %d   ·   0–%.3f s   ·   Orange points are invalid"), Count, Peak), ReportAccent) ];
        Row([&](const UPracticeRun& Run) { return SNew(SLapGraph, Run.Laps, Peak, Count); });
        for (int32 I = 0; I < Count; ++I)
            Row([&](const UPracticeRun& Run) {
                if (!Run.Laps.IsValidIndex(I)) return ReportLabel(TEXT(""));
                const auto& Lap = Run.Laps[I];
                const bool Best = Lap.bValid && Lap.Duration == Fastest.FindRef(&Run);
                FString Caption = FString::Printf(TEXT("Lap %d     %.3f s"), Lap.Number, Lap.Duration);
                if (Best) Caption += TEXT("     Fastest");
                if (!Lap.bValid) Caption += TEXT("     Invalid · ") + Lap.Reason;
                Caption += Lap.SectorSummary();
                return ReportLabel(Caption, Best ? ReportAccent : Lap.bValid ? FLinearColor::White : ReportWarning);
            });
    }
    Form->AddSlot().AutoHeight().Padding(0,12)[ ReportLabel(TEXT("Setup driven   ·   differences in orange"), ReportAccent) ];
    Row([](const UPracticeRun& Run) {
        const int32 End = Run.Setup.Find(TEXT(" / "));
        return ReportLabel(Run.SetupFields.IsEmpty() || End == INDEX_NONE ? Run.Setup : Run.Setup.Left(End));
    });
    TArray<TMap<FString,FString>> Compared;
    if (Runs.Num()==2)
        for (const auto* Run:Runs) Compared.Add(B74ComparisonFields(Display.FindChecked(Run)));
    Keys.Sort();
    for (const auto& Key : Keys)
    {
        const bool Changed = Compared.Num()==2 && (!Compared[0].Contains(Key) || !Compared[1].Contains(Key) ||
            Compared[0].FindRef(Key)!=Compared[1].FindRef(Key));
        Row([&](const UPracticeRun& Run) {
            const auto* Value = Display.FindChecked(&Run).Find(Key);
            return ReportLabel(Key + TEXT("    ") + (Value ? **Value : TEXT("—")),
                Changed ? ReportWarning : FLinearColor::White);
        });
    }
}
