#pragma once

#include "ChassisNotesClient.h"
#include "Widgets/SCompoundWidget.h"

class SBox;
class SVerticalBox;

class SChassisNotesEmailLink final : public SCompoundWidget
{
public:
    DECLARE_DELEGATE_OneParam(FOnLink, const FString&);
    SLATE_BEGIN_ARGS(SChassisNotesEmailLink) {}
        SLATE_EVENT(FOnLink, OnLink)
    SLATE_END_ARGS()
    void Construct(const FArguments& Args);
    virtual FReply OnDragOver(const FGeometry&, const FDragDropEvent& Event) override;
    virtual FReply OnDrop(const FGeometry&, const FDragDropEvent& Event) override;

private:
    FOnLink OnLink;
};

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
    void FinishLocalSignIn(const FString& Email);
    void Verify(const FString& Token);
    void LoadCars();
    void ShowCars();
    void SelectCar(const ChassisNotes::FCar& Selected);
    void ShowSetups();
    void SelectSetup(const ChassisNotes::FSelection& Choice);
    void ShowReview(bool IsOriginal);
    void SignOut();
    void Waiting(const FString& Text);
    ChassisNotes::FClient::FComplete Receive(TFunction<void(SChassisNotesPicker&, const FString&)> Success);
    TSharedRef<SVerticalBox> List(const FString& Title, TSharedPtr<SWidget> Footer = {});
    void Failed(const FString& Error);

    TSharedPtr<ChassisNotes::FClient> Client;
    TSharedPtr<SBox> Content;
    FExit Done;
    FString Notice;
    TArray<ChassisNotes::FCar> Cars;
    ChassisNotes::FCar Car;
    ChassisNotes::FCatalog Catalog;
    ChassisNotes::FReview Review;
};
