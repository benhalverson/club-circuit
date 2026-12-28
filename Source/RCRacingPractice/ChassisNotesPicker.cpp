#include "ChassisNotesPicker.h"

#include "B74Board.h"
#include "HAL/PlatformApplicationMisc.h"
#include "SWebBrowserView.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
const FLinearColor ChassisMint(.22f, .93f, .66f);
const FLinearColor ChassisAmber(1.f, .63f, .2f);

TSharedRef<STextBlock> Caption(const FString& Text, int Size = 15, FLinearColor Color = FLinearColor::White)
{
    return SNew(STextBlock).Text(FText::FromString(Text)).ColorAndOpacity(Color).AutoWrapText(true)
        .WrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping)
        .Font(FCoreStyle::GetDefaultFontStyle(Size > 16 ? "Bold" : "Regular", Size));
}

TSharedRef<SButton> Action(const FString& Text, TFunction<void()> Act, bool Primary = false)
{
    return SNew(SButton).HAlign(HAlign_Center).ContentPadding(FMargin(12, 7))
        .ButtonColorAndOpacity(Primary ? ChassisMint : FLinearColor::White)
        .OnClicked_Lambda([Act] { Act(); return FReply::Handled(); })
        [Caption(Text)];
}

void AddRow(TSharedRef<SVerticalBox> Column, TSharedRef<SWidget> Widget)
{
    Column->AddSlot().AutoHeight().Padding(1, 5)[Widget];
}
}

void SChassisNotesPicker::Construct(const FArguments&, TSharedRef<ChassisNotes::FClient> Connection,
    FExit Exit, const FChassisNotesSource* Original)
{
    Client = Connection;
    Done = MoveTemp(Exit);
    auto Header = SNew(SHorizontalBox);
    Header->AddSlot().FillWidth(1).VAlign(VAlign_Center)
        [Caption(Original ? TEXT("Original ChassisNotes setup") : TEXT("Load from ChassisNotes"), 20, ChassisMint)];
    if (!Original)
        Header->AddSlot().AutoWidth().Padding(4, 0)
            [SNew(SBox).Visibility_Lambda([this] {
                return Client->SignedIn() && !Client->Busy() ? EVisibility::Visible : EVisibility::Collapsed;
            })[Action(TEXT("Sign out"), [this] { SignOut(); })]];
    Header->AddSlot().AutoWidth()[Action(TEXT("Back to board"), [this] { Done(nullptr); })];

    auto Panel = SNew(SVerticalBox);
    AddRow(Panel, Header);
    AddRow(Panel, Caption(Original ? Original->Origin : ChassisNotes::Origin(), 13));
    AddRow(Panel, SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(ChassisAmber)
        .Font(FCoreStyle::GetDefaultFontStyle("Regular", 14))
        .Text_Lambda([this] { return FText::FromString(Notice); }));
    Panel->AddSlot().FillHeight(1)[SAssignNew(Content, SBox)];
    ChildSlot[
        SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
        .BorderBackgroundColor(FLinearColor(.005f, .009f, .014f, .82f)).Padding(20)
        .HAlign(HAlign_Center)
        [SNew(SBox).WidthOverride(810)
            [SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
                .BorderBackgroundColor(FLinearColor(.012f, .021f, .035f)).Padding(18)[Panel]]]
    ];
    if (Original)
    {
        Review = ChassisNotes::Original(*Original);
        ShowReview(true);
    }
    else SignIn();
}

FReply SChassisNotesPicker::OnKeyDown(const FGeometry&, const FKeyEvent& Event)
{
    if (Event.GetKey() == EKeys::Escape) Done(nullptr);
    return FReply::Handled();
}

void SChassisNotesPicker::SignIn(FString Message)
{
    Waiting(TEXT("Connecting to ChassisNotes…"));
    Notice = MoveTemp(Message);
    TWeakPtr<SChassisNotesPicker> Weak = SharedThis(this);
    Login = Client->Open([Weak](FString Error, FString) {
        if (auto Picker = Weak.Pin())
        {
            if (!Error.IsEmpty())
            {
                auto Column = Picker->List(TEXT("Sign-in unavailable"));
                Picker->Notice = MoveTemp(Error);
                AddRow(Column, Action(TEXT("Retry"), [Weak] { if (auto P = Weak.Pin()) P->SignIn(); }));
            }
            else if (Picker->Client->SignedIn()) Picker->LoadCars();
            else Picker->Content->SetContent(Picker->Login.ToSharedRef());
        }
    });
    if (!Login->GetBrowserWindow())
        Content->SetContent(Caption(TEXT("Unreal Web Browser is unavailable. You can still use the local board.")));
}

void SChassisNotesPicker::Waiting(const FString& Text)
{
    Notice.Reset();
    Content->SetContent(Caption(Text, 17));
}

ChassisNotes::FClient::FComplete SChassisNotesPicker::Receive(TFunction<void(SChassisNotesPicker&, const FString&)> Success)
{
    TWeakPtr<SChassisNotesPicker> Weak = SharedThis(this);
    return [Weak, Success = MoveTemp(Success)](FString Error, FString Body) {
        if (auto Picker = Weak.Pin())
        {
            if (Error.IsEmpty()) Success(*Picker, Body);
            else Picker->Failed(Error);
        }
    };
}

TSharedRef<SVerticalBox> SChassisNotesPicker::List(const FString& Title, TSharedPtr<SWidget> Footer)
{
    Notice.Reset();
    auto Column = SNew(SVerticalBox);
    AddRow(Column, Caption(Title, 18));
    auto Page = SNew(SVerticalBox);
    Page->AddSlot().FillHeight(1)[SNew(SScrollBox).ConsumeMouseWheel(EConsumeMouseWheel::Always)
        + SScrollBox::Slot()[Column]];
    if (Footer) AddRow(Page, Footer.ToSharedRef());
    Content->SetContent(Page);
    return Column;
}

void SChassisNotesPicker::Failed(const FString& Error)
{
    auto Column = List(TEXT("Could not load your garage"));
    Notice = Error;
    if (!Client->SignedIn()) AddRow(Column, Action(TEXT("Sign in again"), [this] { SignIn(); }));
    else AddRow(Column, Action(TEXT("Retry"), [this] { LoadCars(); }));
}

void SChassisNotesPicker::SignOut()
{
    Cars.Reset();
    Car = {};
    Catalog = {};
    Review = {};
    Waiting(TEXT("Signing out…"));
    Client->SignOut(Receive([](auto& Picker, const FString&) { Picker.SignIn(TEXT("Signed out.")); }));
}

void SChassisNotesPicker::LoadCars()
{
    Waiting(TEXT("Loading cars…"));
    Client->Cars(Receive([](auto& Picker, const FString& Body) {
        if (!ChassisNotes::ParseCars(Body, Picker.Cars)) Picker.Failed(TEXT("Invalid car list."));
        else Picker.ShowCars();
    }));
}

void SChassisNotesPicker::ShowCars()
{
    auto Column = List(TEXT("Choose your car"));
    if (Cars.IsEmpty()) AddRow(Column, Caption(TEXT("No active cars in this garage.")));
    for (const auto& Item : Cars)
    {
        FString Name = Item.Name;
        if (!Item.Model.IsEmpty()) Name += TEXT("  ·  ") + Item.Make + TEXT(" ") + Item.Model;
        AddRow(Column, Action(Name, [this, Item] { SelectCar(Item); }));
    }
    AddRow(Column, Action(TEXT("Refresh garage"), [this] { LoadCars(); }));
}

void SChassisNotesPicker::SelectCar(const ChassisNotes::FCar& Selected)
{
    Car = Selected;
    Waiting(TEXT("Loading setups…"));
    Client->Setups(Car, Receive([](auto& Picker, const FString& Body) {
        if (!ChassisNotes::ParseCatalog(Body, Picker.Car.Id, Picker.Catalog)) Picker.Failed(TEXT("Invalid setup list."));
        else Picker.ShowSetups();
    }));
}

void SChassisNotesPicker::ShowSetups()
{
    if (Catalog.Setups.IsEmpty() && Catalog.CurrentId.IsEmpty())
    {
        ShowStock();
        return;
    }
    auto Column = List(Car.Name + TEXT("  ·  Choose a setup"));
    const auto* Current = Catalog.Setups.FindByPredicate([this](const auto& Item) {
        return Item.Id.Equals(Catalog.CurrentId, ESearchCase::CaseSensitive);
    });
    auto Label = [](const auto& Setup) {
        FString Name = Setup.Name + FString::Printf(TEXT("  ·  v%d"), Setup.Version);
        if (!Setup.Track.IsEmpty()) Name += TEXT("  ·  ") + Setup.Track;
        if (!Setup.Surface.IsEmpty()) Name += TEXT("  ·  ") + Setup.Surface;
        return Name;
    };
    if (Current)
        AddRow(Column, Action(TEXT("Current  ·  ") + Label(*Current), [this] { SelectSetup(Catalog.Current()); }, true));
    else if (Catalog.CurrentId.IsEmpty())
        AddRow(Column, Action(TEXT("Review stock B74.2 defaults"), [this] { ShowStock(); }, true));
    else
        AddRow(Column, Caption(TEXT("The current setup is missing from the list. Refresh setups."), 16, ChassisAmber));
    for (const auto& Item : Catalog.Setups)
        if (&Item != Current) AddRow(Column, Action(Label(Item), [this, Id = Item.Id] { SelectSetup(Catalog.Saved(Id)); }));
    AddCarActions(Column);
}

void SChassisNotesPicker::AddCarActions(TSharedRef<SVerticalBox> Column)
{
    AddRow(Column, Action(TEXT("Choose another car"), [this] { ShowCars(); }));
    AddRow(Column, Action(TEXT("Refresh setups"), [this] { SelectCar(Car); }));
}

void SChassisNotesPicker::ShowStock()
{
    Review = ChassisNotes::ReviewStock(Car);
    ShowReview(false);
}

void SChassisNotesPicker::SelectSetup(const ChassisNotes::FSelection& Choice)
{
    Waiting(TEXT("Loading and settling the B74.2…"));
    Client->Setup(Car, Choice, Receive([Choice](auto& Picker, const FString& Body) {
        Picker.Review = ChassisNotes::Review(Picker.Car, Choice, Body);
        Picker.ShowReview(false);
    }));
}

void SChassisNotesPicker::ShowReview(bool IsOriginal)
{
    const auto& Source = Review.Source;
    TSharedPtr<SButton> Apply;
    if (!IsOriginal && Review.CanApply())
    {
        Apply = Action(TEXT("Apply working copy"), [this] { Done(&Review); }, true);
        Apply->SetTag(TEXT("ChassisNotesApply"));
    }
    const bool StockOnly = Review.IsStockOnly();
    FString Title = Source.IsSet() ? Source.Label() : Car.Name;
    if (StockOnly) Title += TEXT("  ·  Stock B74.2 4WD");
    auto Column = List(Title, Apply);
    if (!IsOriginal)
    {
        if (Catalog.Setups.IsEmpty()) AddCarActions(Column);
        else AddRow(Column, Action(TEXT("Back to setups"), [this] { ShowSetups(); }));
    }
    if (!Review.Problem.IsEmpty()) AddRow(Column, Caption(Review.Problem, 16, ChassisAmber));
    if (!Source.IsSet() && !StockOnly) return;
    if (StockOnly)
        AddRow(Column, Caption(TEXT("No setup is marked current. Using stock B74.2 defaults for this draft."), 16, ChassisMint));
    else
        AddRow(Column, Caption(FString::Printf(TEXT("Track  %s    ·    Surface  %s"),
            Source.Track.IsEmpty() ? TEXT("Unspecified") : *Source.Track,
            Source.Surface.IsEmpty() ? TEXT("Unspecified") : *Source.Surface)));
    if (Review.CanApply())
        AddRow(Column, Caption(TEXT("Motor  ") + B74Motor::Label(Review.Working.power.motor), 17, ChassisMint));
    if (!Source.Link.IsEmpty())
    {
        AddRow(Column, Caption(Source.Link, 14, ChassisMint));
        AddRow(Column, Action(TEXT("Copy source link"), [Link = Source.Link] { FPlatformApplicationMisc::ClipboardCopy(*Link); }));
    }
    if (!Review.Notes.IsEmpty()) AddRow(Column, Caption(Review.Notes));
    if (IsOriginal) AddRow(Column, Caption(TEXT("Saved source · Local adjustments are separate."), 16, ChassisMint));
    else if (Review.CanApply())
        AddRow(Column, Caption(TEXT("Apply replaces this draft. Save & Drive keeps your edits locally.")));
    auto Group = [&](const FString& Title, const TArray<FString>& Rows, FLinearColor Color, bool Collapsed) {
        if (Rows.IsEmpty()) return;
        AddRow(Column, SNew(SExpandableArea).InitiallyCollapsed(Collapsed)
            .HeaderContent()[Caption(Title + FString::Printf(TEXT("  ·  %d"), Rows.Num()), 17, Color)]
            .BodyContent()[Caption(FString::Join(Rows, TEXT("\n")), 14)]);
    };
    Group(TEXT("Review · left out"), Review.Warnings, ChassisAmber, false);
    Group(TEXT("Imported settings"), Review.Imported, ChassisMint, false);
    Group(StockOnly ? TEXT("Stock defaults") : TEXT("Stock defaults · missing or unsupported"), Review.Stock,
        FLinearColor::White, !StockOnly);
    if (StockOnly) return;
    const bool Formatted = !Review.SourcePreview.IsEmpty();
    auto Response = Caption(Formatted ? Review.SourcePreview : Source.Snapshot, 13);
    Response->SetTag(TEXT("ChassisNotesSource"));
    AddRow(Column, SNew(SExpandableArea).InitiallyCollapsed(true)
        .HeaderContent()[Caption(Formatted ? TEXT("Source response · winding shown in T") :
            TEXT("Original response and source metadata"), 16)]
        .BodyContent()[Response]);
}
