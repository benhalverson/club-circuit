#include "ChassisNotesPicker.h"

#include "ChassisNotesSignIn.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Input/DragAndDrop.h"
#include "IWebBrowserSingleton.h"
#include "IWebBrowserWindow.h"
#include "SWebBrowserView.h"
#include "UObject/StrongObjectPtr.h"
#include "WebBrowserModule.h"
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

// ChassisNotes owns the form, validation and POST. Each visit has an isolated
// in-memory browser context with no popups or external navigation.
class SChassisSignIn final : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SChassisSignIn) {}
        SLATE_EVENT(UChassisNotesSignIn::FOnSent, OnLocalRequest)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args)
    {
        const FString Page = ChassisNotes::Origin() + TEXT("/sign-in");
        IWebBrowserModule::Get();
        auto Browser = SNew(SWebBrowserView)
            .InitialURL(Page).ContextSettings(FBrowserContextSettings(Context))
            .ShowErrorMessage(false).SupportsThumbMouseButtonNavigation(false).JSBindingsInMainFrameOnly(true)
            .OnBeforeNavigation_Lambda([Page](const FString& Url, const FWebNavigationRequest&) { return Url != Page; })
            .OnBeforePopup_Lambda([](FString, FString) { return true; })
            .OnTitleChanged(this, &SChassisSignIn::TitleChanged)
            .OnLoadError(this, &SChassisSignIn::SetFailed, true)
            .OnLoadCompleted(this, &SChassisSignIn::Loaded);
        Window = Browser->GetBrowserWindow();
        if (!Window)
        {
            ChildSlot[Caption(TEXT("The Unreal Web Browser is unavailable. You can still use the local setup board."),
                16, ChassisAmber)];
            return;
        }
        auto& Slate = FSlateApplication::Get();
        if (auto* Input = Slate.GetTextInputMethodSystem())
        {
            Browser->BindInputMethodSystem(Input);
            Slate.OnPreShutdown().AddSP(Browser, &SWebBrowserView::UnbindInputMethodSystem);
        }
#if !UE_BUILD_SHIPPING
        if (ChassisNotes::Origin() == ChassisNotes::Local)
        {
            Local.Reset(NewObject<UChassisNotesSignIn>());
            Local->OnSent = Args._OnLocalRequest;
            Window->BindUObject(TEXT("chassisnotes"), Local.Get(), true);
        }
#endif
        ChildSlot[
            SNew(SVerticalBox)
            + SVerticalBox::Slot().FillHeight(1)[Browser]
            + SVerticalBox::Slot().AutoHeight()
            [SNew(SBox).Visibility_Lambda([this] { return Failed ? EVisibility::Visible : EVisibility::Collapsed; })
                [Action(TEXT("Cannot load ChassisNotes · Retry"), [this, Page] { Window->LoadURL(Page); })]]
        ];
    }

    ~SChassisSignIn()
    {
        if (Local.IsValid())
        {
            Local->OnSent.Unbind();
            Window->UnbindUObject(TEXT("chassisnotes"), Local.Get(), true);
        }
        if (Window)
        {
            if (FSlateApplication::IsInitialized()) Window->UnbindInputMethodSystem();
            Window->CloseBrowser(true);
        }
        if (IWebBrowserModule::IsAvailable())
            if (auto* Browser = IWebBrowserModule::Get().GetSingleton(); Browser && !Browser->IsShuttingDown())
                Browser->UnregisterContext(Context);
    }

private:
    void SetFailed(bool Value) { Failed = Value; }

    void TitleChanged(const FText& Title)
    {
        if (Local.IsValid() && Title.ToString() == TEXT("ClubCircuitSignInUnavailable")) Failed = true;
    }

    void Loaded()
    {
        Failed = false;
#if !UE_BUILD_SHIPPING
        if (!Local.IsValid() || Window->GetUrl() != FString(ChassisNotes::Local) + TEXT("/sign-in")) return;
        // Wait for the Angular form's success state, including a slow POST.
        // The submit event by itself also fires for invalid addresses and 429s.
        Window->ExecuteJavascript(TEXT(R"JS(
            (() => {
                if (location.href !== 'http://localhost:8787/sign-in' || window.clubCircuitListening) return;
                window.clubCircuitListening = true;
                let submitted, previous;
                document.addEventListener('submit', event => {
                    const field = event.target.querySelector('#owner-email');
                    submitted = field?.validity.valid && !event.target.querySelector('#invite-code') ? field.value.trim() : '';
                    previous = document.querySelector('[role=status].alloy-live-state');
                }, true);
                const observer = new MutationObserver(async () => {
                    if (!submitted) return;
                    const sent = document.querySelector('[role=status].alloy-live-state');
                    if (!sent || sent === previous) return;
                    const email = submitted;
                    submitted = '';
                    sent.textContent = 'Signing in…';
                    if (sent.nextElementSibling) sent.nextElementSibling.hidden = true;
                    try {
                        await window.ue.chassisnotes.magiclinksent(email);
                        observer.disconnect();
                    } catch {
                        sent.textContent = 'Could not finish sign-in. Please retry.';
                        document.title = 'ClubCircuitSignInUnavailable';
                    }
                });
                observer.observe(document, {subtree: true, childList: true, attributes: true, attributeFilter: ['class']});
            })();
        )JS"));
#endif
    }

    FString Context = FGuid::NewGuid().ToString();
    TSharedPtr<IWebBrowserWindow> Window;
    TStrongObjectPtr<UChassisNotesSignIn> Local;
    bool Failed = false;
};

// Handle the original email link directly in Slate. Do not navigate CEF to
// the one-time URL, look at the system clipboard or open dropped files.
FString DroppedToken(const FDragDropEvent& Event)
{
    const auto Drag = Event.GetOperationAs<FExternalDragOperation>();
    return Drag && Drag->HasText() && !Drag->HasFiles() ? ChassisNotes::VerificationToken(Drag->GetText()) : FString{};
}
}

void SChassisNotesEmailLink::Construct(const FArguments& Args)
{
    OnLink = Args._OnLink;
    ChildSlot[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
        .BorderBackgroundColor(FLinearColor(.03f, .13f, .12f)).Padding(18).HAlign(HAlign_Center)
        [Caption(TEXT("Drop your unopened ChassisNotes email link here"), 16, ChassisMint)]];
}

FReply SChassisNotesEmailLink::OnDragOver(const FGeometry&, const FDragDropEvent& Event)
{
    return DroppedToken(Event).IsEmpty() ? FReply::Unhandled() : FReply::Handled();
}

FReply SChassisNotesEmailLink::OnDrop(const FGeometry&, const FDragDropEvent& Event)
{
    const FString Token = DroppedToken(Event);
    if (Token.IsEmpty()) return FReply::Unhandled();
    OnLink.ExecuteIfBound(Token);
    return FReply::Handled();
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
        .Text_Lambda([this] { return FText::FromString(Notice + TEXT(" ") + Client->StorageNotice()); }));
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
    else if (Client->SignedIn()) LoadCars();
    else SignIn();
}

FReply SChassisNotesPicker::OnKeyDown(const FGeometry&, const FKeyEvent& Event)
{
    if (Event.GetKey() == EKeys::Escape) Done(nullptr);
    return FReply::Handled();
}

void SChassisNotesPicker::SignIn(FString Message)
{
    Notice = MoveTemp(Message);
    if constexpr (!PLATFORM_WINDOWS)
    {
        Content->SetContent(Caption(TEXT("ChassisNotes sign-in requires Windows. Your local setup is still available.")));
        return;
    }
    auto Form = SNew(SVerticalBox);
    const bool Local = ChassisNotes::Origin() == ChassisNotes::Local;
    AddRow(Form, Caption(Local
        ? TEXT("Choose Send magic link to open your cars here. Local sign-in sends no email.")
        : TEXT("Choose Send magic link, then drag the link from your email to the box below before opening it."),
        16, ChassisMint));
    Form->AddSlot().FillHeight(1)[SNew(SChassisSignIn)
        .IsEnabled_Lambda([Auth = Client] { return !Auth->Busy(); })
        .OnLocalRequest(this, &SChassisNotesPicker::FinishLocalSignIn)];
    if (!Local) AddRow(Form, SNew(SChassisNotesEmailLink).OnLink(this, &SChassisNotesPicker::Verify));
    Content->SetContent(Form);
}

void SChassisNotesPicker::FinishLocalSignIn(const FString& Email)
{
    if (Client->Busy() || Client->SignedIn()) return;
    // Keep the page alive until its browser callback has returned.
    Notice = TEXT("Signing in…");
    Client->SignInLocal(Email, Receive([](auto& Picker, const FString&) { Picker.LoadCars(); }));
}

void SChassisNotesPicker::Verify(const FString& Token)
{
    if (Client->Busy() || Client->SignedIn()) return;
    Waiting(TEXT("Signing in…"));
    Client->VerifyToken(Token, Receive([](auto& Picker, const FString&) { Picker.LoadCars(); }));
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
    if (!Client->SignedIn()) { SignIn(Error); return; }
    auto Column = List(TEXT("Could not load your garage"));
    Notice = Error;
    AddRow(Column, Action(TEXT("Retry"), [this] { LoadCars(); }));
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
    else
        AddRow(Column, Caption(Catalog.Setups.IsEmpty()
            ? TEXT("No current setup. This car has no saved setups.")
            : TEXT("No current setup. Choose a saved setup below."), 16, ChassisAmber));
    for (const auto& Item : Catalog.Setups)
        if (&Item != Current) AddRow(Column, Action(Label(Item), [this, Id = Item.Id] { SelectSetup(Catalog.Saved(Id)); }));
    AddRow(Column, Action(TEXT("Choose another car"), [this] { ShowCars(); }));
    AddRow(Column, Action(TEXT("Refresh setups"), [this] { SelectCar(Car); }));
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
    auto Column = List(Source.IsSet() ? Source.Label() : Car.Name, Apply);
    if (!IsOriginal)
        AddRow(Column, Action(TEXT("Back to setups"), [this] { ShowSetups(); }));
    if (!Review.Problem.IsEmpty()) AddRow(Column, Caption(Review.Problem, 16, ChassisAmber));
    if (!Source.IsSet()) return;
    AddRow(Column, Caption(FString::Printf(TEXT("Track  %s    ·    Surface  %s"),
        Source.Track.IsEmpty() ? TEXT("Unspecified") : *Source.Track,
        Source.Surface.IsEmpty() ? TEXT("Unspecified") : *Source.Surface)));
    if (!Source.Link.IsEmpty())
    {
        AddRow(Column, Caption(Source.Link, 14, ChassisMint));
        AddRow(Column, Action(TEXT("Copy source link"), [Link = Source.Link] { FPlatformApplicationMisc::ClipboardCopy(*Link); }));
    }
    if (!Review.Notes.IsEmpty()) AddRow(Column, Caption(Review.Notes));
    if (IsOriginal) AddRow(Column, Caption(TEXT("Saved source · Local adjustments are separate."), 16, ChassisMint));
    else if (Review.CanApply())
        AddRow(Column, Caption(TEXT("Starts from stock B74.2. Apply replaces this draft. Save & Drive keeps your edits locally.")));
    auto Group = [&](const FString& Title, const TArray<FString>& Rows, FLinearColor Color, bool Collapsed) {
        if (Rows.IsEmpty()) return;
        AddRow(Column, SNew(SExpandableArea).InitiallyCollapsed(Collapsed)
            .HeaderContent()[Caption(Title + FString::Printf(TEXT("  ·  %d"), Rows.Num()), 17, Color)]
            .BodyContent()[Caption(FString::Join(Rows, TEXT("\n")), 14)]);
    };
    Group(TEXT("Review · left out"), Review.Warnings, ChassisAmber, false);
    Group(TEXT("Imported settings"), Review.Imported, ChassisMint, false);
    Group(TEXT("Stock defaults · missing or unsupported"), Review.Stock, FLinearColor::White, true);
    AddRow(Column, SNew(SExpandableArea).InitiallyCollapsed(true)
        .HeaderContent()[Caption(TEXT("Original response and source metadata"), 16)]
        .BodyContent()[Caption(Source.Snapshot, 13)]);
}
