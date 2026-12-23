#pragma once

#include "ChassisNotesClient.h"
#include "Widgets/SCompoundWidget.h"

class SBox;
class SWebBrowserView;
class SVerticalBox;

class SChassisNotesPicker final : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SChassisNotesPicker) {}
    SLATE_END_ARGS()

    using FExit = TFunction<void(const ChassisNotes::FReview*)>;
    void Construct(const FArguments&, TSharedRef<ChassisNotes::FClient> Connection, FExit Exit,
        const FChassisNotesSource* Original);
    virtual bool SupportsKeyboardFocus() const override { return true; }
    virtual FReply OnKeyDown(const FGeometry&, const FKeyEvent& Event) override;
    virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent&) override { return FReply::Handled(); }
    virtual FReply OnMouseWheel(const FGeometry&, const FPointerEvent&) override { return FReply::Handled(); }

private:
    friend class FChassisNotesPlay;
    void SignIn(FString Message = {});
    void LoadCars();
    void ShowCars();
    void SelectCar(const ChassisNotes::FCar& Selected);
    void ShowSetups();
    void AddCarActions(TSharedRef<SVerticalBox> Column);
    void ShowStock();
    void SelectSetup(const ChassisNotes::FSelection& Choice);
    void ShowReview(bool IsOriginal);
    void SignOut();
    void Waiting(const FString& Text);
    ChassisNotes::FClient::FComplete Receive(TFunction<void(SChassisNotesPicker&, const FString&)> Success);
    TSharedRef<SVerticalBox> List(const FString& Title, TSharedPtr<SWidget> Footer = {});
    void Failed(const FString& Error);

    TSharedPtr<ChassisNotes::FClient> Client;
    TSharedPtr<SBox> Content;
    TSharedPtr<SWebBrowserView> Login;
    FExit Done;
    FString Notice;
    TArray<ChassisNotes::FCar> Cars;
    ChassisNotes::FCar Car;
    ChassisNotes::FCatalog Catalog;
    ChassisNotes::FReview Review;
};
