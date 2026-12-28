#include "ChassisNotesPicker.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "B74Board.h"
#include "BuggyDrive.h"
#include "CarpetEditor.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "SWebBrowserView.h"
#include "Tests/AutomationEditorCommon.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

class FChassisNotesPlay final : public IAutomationLatentCommand
{
public:
    explicit FChassisNotesPlay(FAutomationTestBase& InTest) : Test(InTest) {}

    bool Update() override
    {
        if (FPlatformTime::Seconds() - Started > 180)
            return Fail(FString::Printf(TEXT("Timed out in step %d"), int(Step)));
        UWorld* World = nullptr;
        for (const auto& Context : GEngine->GetWorldContexts())
            if (Context.WorldType == EWorldType::PIE) World = Context.World();
        if (!World || !World->GetGameViewport()) return false;
        auto Window = World->GetGameViewport()->GetWindow();
        auto* Tool = Cast<ACarpetEditor>(UGameplayStatics::GetActorOfClass(World, ACarpetEditor::StaticClass()));
        if (!Window || !Tool) return false;
        if (Step == EStep::Start)
        {
            if (++Frames < 20) return false;
            if (!FFileHelper::LoadFileToString(Body, *(FPaths::ProjectDir() / TEXT("Tests/chassisnotes-current.json"))))
                return Fail(TEXT("Missing response fixture"));
            Tool->LoadNorCalCCW();
            auto Back = [](double X) { return FVector2D((X - 42.5) * 30.48, (4 - 20) * 30.48); };
            if (!Tool->PlaceTimingLoop(Back(58), false) || Tool->PlaceSectorLine(Back(52)) != 0 || !Tool->OpenBoard())
                return Fail(TEXT("Nor-Cal CCW timing and board"));
            if (FParse::Param(FCommandLine::Get(), TEXT("ChassisNotesReopen")))
            {
                if (!CheckSaved() || !Click(*Window, TEXT("ChassisNotesOriginal"))) return Fail(TEXT("Reopen source"));
                auto Picker = FindPicker(*Window);
                if (!Picker || Picker->Review.Working.power.gear.pinion != 26 || Picker->Review.Source.Snapshot != Body ||
                    Picker->Review.Working.power.motor.wind != 13.5 || Tool->PowerValue(TEXT("Wind T")) != TEXT("13.5T") ||
                    Tool->PowerValue(TEXT("Pinion T")) != TEXT("24")) return Fail(TEXT("Independent source after restart"));
                Picker->Done(nullptr);
                if (!Tool->CloseBoard(false)) return Fail(TEXT("Close board on restart"));
                Test.AddInfo(TEXT("CHASSISNOTES REOPEN PASSED · original 26T, local 24T, v7"));
                return true;
            }
            if (!Tool->ChangePower(TEXT("Offset mm"), TEXT("-4")) ||
                !Tool->ChangePower(TEXT("Pinion T"), TEXT("29")) || !Click(*Window, TEXT("ChassisNotesOpen")))
                return Fail(TEXT("Start from modified board"));
            if (FParse::Param(FCommandLine::Get(), TEXT("ChassisNotesBrowser"))) Step = EStep::Browser;
            else if (FParse::Param(FCommandLine::Get(), TEXT("ChassisNotesLocal"))) Step = EStep::Verify;
            else Step = EStep::Preview;
            return false;
        }
        if (Step == EStep::Winding)
        {
            // Give Slate one frame to refresh the bound motor label after each edit.
            const FString Expected = Frames == 1 ? TEXT("21.5T") : TEXT("13.5T");
            if (!Shows(*Window, TEXT("Team Powers Actinium ") + Expected)) return Fail(TEXT("Board motor label did not refresh"));
            if (!Shows(*Window, Expected, true)) return Fail(TEXT("Visible winding field did not refresh"));
            if (!Frames && !Shows(*Window, TEXT("Edit Winding separately"))) return Fail(TEXT("Missing winding prompt"));
            if (Frames < 2)
            {
                if (!Tool->ChangePower(TEXT("Wind T"), Frames == 0 ? TEXT("21.5T") : TEXT("13.5")))
                    return Fail(TEXT("Board winding edit"));
                ++Frames;
                return false;
            }
            if (!Tool->CloseBoard(true) || !CheckSaved()) return Fail(TEXT("Save & Drive lost the local edit or source"));
            Frames = 0;
            Step = EStep::Drive;
            return false;
        }
        if (Step == EStep::Drive)
        {
            auto* Pawn = UGameplayStatics::GetPlayerPawn(World, 0);
            auto* Drive = Pawn ? Pawn->FindComponentByClass<UBuggyDrive>() : nullptr;
            if (!Drive || ++Frames < 20) return false;
            if (Frames == 20)
            {
                Applied = Drive->AppliedSetupSnapshot();
                if (Drive->AppliedSetup().power.motor.wind != 13.5 || Applied.FindRef(TEXT("Wind T")) != TEXT("13.5") ||
                    !Shows(*Window, TEXT("Team Powers Actinium 13.5T"))) return Fail(TEXT("HUD and fitted motor must match review"));
                if (Applied.FindRef(TEXT("ChassisNotes version")) != TEXT("7") ||
                    Applied.FindRef(TEXT("Pinion T")) != TEXT("24") || Applied.FindRef(TEXT("Front diff oil")) != TEXT("30K"))
                    return Fail(TEXT("Wrong setup in buggy"));
                GEngine->Exec(World, TEXT("Input.+key W"));
            }
            if (!Tool->PracticeStatus().Contains(TEXT("S1 ")) && Frames < 270) return false;
            GEngine->Exec(World, TEXT("Input.-key W"));
            if (Frames >= 270) return Fail(TEXT("Did not drive through first Nor-Cal sector"));
            Tool->ReturnToEditor();
            const auto* Run = UPracticeRun::Read(Tool->LastRunSlot());
            if (!Run || !Run->LayoutName.Contains(TEXT("Nor-Cal")) || !Run->Setup.Contains(TEXT("Friday carpet")) ||
                !Run->Setup.Contains(TEXT("Motor Team Powers Actinium 13.5T")) ||
                !Run->SetupFields.OrderIndependentCompareEqual(Applied)) return Fail(TEXT("Recorded setup does not match buggy"));
            Test.AddInfo(FString::Printf(TEXT("CHASSISNOTES DRIVE PASSED · %s · S1 · %d saved settings and source fields"),
                *Run->LayoutName, Applied.Num()));
            return true;
        }
        auto Picker = FindPicker(*Window);
        if (!Picker) return Fail(TEXT("Picker did not open"));
        if (Step != EStep::Preview && Step != EStep::Apply) return LocalSignIn(*Picker);
        if (Step == EStep::Preview)
        {
            Picker->Client->Cancel();
            Picker->Car = {TEXT("b7420000-0000-4000-8000-000000000001"), TEXT("Carpet buggy"), TEXT("B74.2ce")};
            Picker->Catalog = {};
            Picker->ShowSetups();
            if (!Picker->Review.IsStockOnly() || !Find(*Picker, TEXT("SButton"), TEXT("ChassisNotesApply")) ||
                Picker->Review.Working.power.gear.pinion != 25 || Tool->PowerValue(TEXT("Pinion T")) != TEXT("29"))
                return Fail(TEXT("Empty setup list must preview stock without changing the draft"));
            if (!Click(*Picker, TEXT("ChassisNotesApply")) || Tool->PowerValue(TEXT("Pinion T")) != TEXT("25") ||
                !Tool->ChangePower(TEXT("Pinion T"), TEXT("29")) || !Click(*Window, TEXT("ChassisNotesOpen")))
                return Fail(TEXT("Apply stock B74.2 defaults and reopen"));
            Picker = FindPicker(*Window);
            if (!Picker) return Fail(TEXT("Reopen after stock preview"));
            Picker->Client->Cancel();
            Picker->Car = {TEXT("b7420000-0000-4000-8000-000000000001"), TEXT("Race buggy"), TEXT("B74.2")};
            Picker->Catalog.CurrentId = TEXT("b7420000-0000-4000-8000-000000000013");
            Picker->Catalog.CurrentSetupVersion = 42;
            const auto Legacy = Body.Replace(TEXT("Actinium 13.5T"), TEXT("Actinium 13.5 turns"));
            Picker->Review = ChassisNotes::Review(Picker->Car, Picker->Catalog.Current(), Legacy);
            Picker->ShowReview(false);
            auto Source = StaticCastSharedPtr<STextBlock>(Find(*Picker, TEXT("STextBlock"), TEXT("ChassisNotesSource")));
            if (!Source || !Source->GetText().ToString().Contains(TEXT("Actinium 13.5T")) ||
                Source->GetText().ToString().Contains(TEXT("13.5 turns")) || Picker->Review.Source.Snapshot != Legacy)
                return Fail(TEXT("Show T in the source viewer while retaining the exact snapshot"));
            Picker->Review = ChassisNotes::Review(Picker->Car, Picker->Catalog.Current(), Body);
            Picker->ShowReview(false);
            if (Tool->PowerValue(TEXT("Pinion T")) != TEXT("29")) return Fail(TEXT("Preview changed the board"));
            Frames = 0;
            Step = EStep::Apply;
            return false;
        }
        if (++Frames < 12) return false;
        if (!Shows(*Picker, TEXT("Motor  Team Powers Actinium 13.5T"))) return Fail(TEXT("Review motor label"));
        if (!Click(*Picker, TEXT("ChassisNotesApply")) || Tool->PowerValue(TEXT("Pinion T")) != TEXT("26") ||
            Tool->PowerValue(TEXT("Wind T")) != TEXT("13.5T") ||
            Tool->PowerValue(TEXT("Offset mm")) != TEXT("0")) return Fail(TEXT("Apply did not start from stock"));
        if (!Tool->ChangePower(TEXT("Pinion T"), TEXT("24"))) return Fail(TEXT("Edit pinion on the power page"));
        if (!Click(*Window, TEXT("BoardMotor"))) return Fail(TEXT("Select Motor on the power page"));
        if (Tool->ChangePower(TEXT("Motor model"), TEXT("Team Powers Other(21.5T)")) ||
            Tool->ChangePower(TEXT("Motor model"), TEXT("Team Powers (13.5T / 21.5T)")) ||
            Tool->PowerValue(TEXT("Motor model")) != TEXT("Actinium") || Tool->PowerValue(TEXT("Wind T")) != TEXT("13.5T"))
            return Fail(TEXT("A pasted model with a conflicting winding must leave the draft unchanged"));
        Frames = 0;
        Step = EStep::Winding;
        return false;
    }

private:
    enum class EStep { Start, Browser, Verify, Setups, Current, SignOut, Preview, Apply, Winding, Drive };
    EStep Step = EStep::Start;
    FAutomationTestBase& Test;
    const double Started = FPlatformTime::Seconds();
    int Frames = 0;
    FString Body;
    TMap<FString, FString> Applied;

    bool Fail(const FString& What) { Test.AddError(What); return true; }

    bool CheckSaved() const
    {
        FChassisNotesSource Source;
        const auto Saved = LoadB74Setup(nullptr, &Source);
        return Saved.power.gear.pinion == 24 && Saved.power.battery.offset == 0 &&
            Saved.power.motor.wind == 13.5 && Saved.power.motor.model == "Actinium" &&
            Source.Version == 7 && Source.CurrentSetupVersion == 42 && Source.Snapshot == Body;
    }

    static bool Shows(SWidget& Root, const FString& Text, bool Editable = false)
    {
        if (!Root.GetVisibility().IsVisible()) return false;
        if (Editable && Root.GetType() == TEXT("SEditableTextBox") &&
            static_cast<SEditableTextBox&>(Root).GetText().ToString() == Text) return true;
        if (!Editable && Root.GetType() == TEXT("STextBlock") &&
            static_cast<STextBlock&>(Root).GetText().ToString().Contains(Text)) return true;
        auto* Children = Root.GetChildren();
        for (int I = 0; I < Children->Num(); ++I)
            if (Shows(*Children->GetChildAt(I), Text, Editable)) return true;
        return false;
    }

    static TSharedPtr<SWidget> Find(SWidget& Root, FName Type, FName Tag = NAME_None)
    {
        if (Root.GetType() == Type && (Tag.IsNone() || Root.GetTag() == Tag)) return Root.AsShared();
        auto* Children = Root.GetChildren();
        for (int I = 0; I < Children->Num(); ++I)
            if (auto Child = Find(*Children->GetChildAt(I), Type, Tag)) return Child;
        return {};
    }

    static bool Click(SWidget& Root, FName Tag)
    {
        auto Button = StaticCastSharedPtr<SButton>(Find(Root, TEXT("SButton"), Tag));
        if (Button) Button->SimulateClick();
        return Button.IsValid();
    }

    static TSharedPtr<SChassisNotesPicker> FindPicker(SWidget& Root)
    {
        return StaticCastSharedPtr<SChassisNotesPicker>(Find(Root, TEXT("SChassisNotesPicker")));
    }

    bool LocalSignIn(SChassisNotesPicker& Picker);
};

// Run only against localhost. The browser capability check does not approve a sign-in.
// The interactive pass waits for a registered test passkey, then reads the garage.
bool FChassisNotesPlay::LocalSignIn(SChassisNotesPicker& Picker)
{
    if (Picker.Client->Busy()) return false;
    if (Step == EStep::Browser)
    {
        auto Browser = StaticCastSharedPtr<SWebBrowserView>(Find(Picker, TEXT("SWebBrowserView")));
        if (!Browser) return !Picker.Notice.IsEmpty() ? Fail(TEXT("Could not load the local sign-in page")) : false;
        if (Browser->IsLoading() || !Browser->GetUrl().StartsWith(FString(ChassisNotes::Local) + TEXT("/sign-in"))) return false;
        if (Browser->GetTitleText().ToString() == TEXT("ClubCircuitPasskeyAvailable"))
        {
            Test.AddInfo(TEXT("CHASSISNOTES BROWSER PASSED · local passkey control and WebAuthn available"));
            Step = EStep::Preview;
            return false;
        }
        if (++Frames % 15 == 0) Browser->ExecuteJavascript(TEXT(R"JS(
            if (window.isSecureContext && window.PublicKeyCredential && navigator.credentials?.get &&
                typeof window.ue?.chassisnotes?.respond === 'function' && !document.querySelector('form')?.offsetHeight &&
                Array.from(document.querySelectorAll('button')).some(button =>
                    button.textContent.trim() === 'Sign in with a passkey' && !button.disabled && button.offsetHeight))
                document.title = 'ClubCircuitPasskeyAvailable';
        )JS"));
        return false;
    }
    if (Step == EStep::Verify)
    {
        if (!Picker.Notice.IsEmpty()) return Fail(TEXT("Local sign-in or garage failed"));
        if (!Picker.Client->SignedIn()) return false;
        Test.AddInfo(FString::Printf(TEXT("CHASSISNOTES SESSION PASSED · %d owned cars"), Picker.Cars.Num()));
        if (!Picker.Cars.IsEmpty())
        {
            Picker.SelectCar(Picker.Cars[0]);
            Step = EStep::Setups;
            return false;
        }
    }
    if (Step == EStep::Setups)
    {
        if (!Picker.Notice.IsEmpty()) return Fail(TEXT("Local setup list failed"));
        Picker.SelectSetup(Picker.Catalog.Current());
        Step = EStep::Current;
        return false;
    }
    if (Step == EStep::Current && (!Picker.Notice.IsEmpty() ||
        (Picker.Catalog.CurrentId.IsEmpty() ? Picker.Review.IsStockOnly() != ChassisNotes::Compatible(Picker.Car) :
         Picker.Review.Source.SetupId != Picker.Catalog.CurrentId))) return Fail(TEXT("Local current setup response"));
    if (Step == EStep::SignOut)
    {
        if (Picker.Client->SignedIn() || Picker.Notice != TEXT("Signed out.")) return Fail(TEXT("Sign-out failed"));
        if (!Find(Picker, TEXT("SWebBrowserView"))) return false;
        Test.AddInfo(TEXT("CHASSISNOTES SIGN OUT PASSED"));
        Step = EStep::Preview;
        return false;
    }
    Picker.SignOut();
    Step = EStep::SignOut;
    return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChassisNotesPlayTest, "ClubCircuit.PIE.ChassisNotes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FChassisNotesPlayTest::RunTest(const FString& Parameters)
{
    if (!FParse::Param(FCommandLine::Get(), TEXT("CarpetTest")) ||
        !FParse::Param(FCommandLine::Get(), TEXT("BoardFixture")))
    {
        AddInfo(TEXT("Requires isolated -CarpetTest -BoardFixture slots"));
        return true;
    }
    if (ChassisNotes::Origin() != ChassisNotes::Local)
    {
        AddError(TEXT("The ChassisNotes PIE test runs only against localhost."));
        return false;
    }
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    ADD_LATENT_AUTOMATION_COMMAND(FChassisNotesPlay(*this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
#endif
