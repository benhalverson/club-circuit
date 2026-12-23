#include "ChassisNotesPicker.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "B74Board.h"
#include "BuggyDrive.h"
#include "CarpetEditor.h"
#include "ChassisNotesCredentials.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "HttpModule.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "SWebBrowser.h"
#include "Tests/AutomationEditorCommon.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SWindow.h"

class FChassisNotesPlay final : public IAutomationLatentCommand
{
public:
    explicit FChassisNotesPlay(FAutomationTestBase& InTest) : Test(InTest) {}

    bool Update() override
    {
        if (FPlatformTime::Seconds() - Started > 90)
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
                    Tool->PowerValue(TEXT("Pinion T")) != TEXT("24")) return Fail(TEXT("Independent source after restart"));
                Picker->Done(nullptr);
                if (!Tool->CloseBoard(false)) return Fail(TEXT("Close board on restart"));
                Test.AddInfo(FString::Printf(TEXT("CHASSISNOTES REOPEN PASSED · original 26T, local 24T, v7 · HTTP %s"),
                    FHttpModule::Get().IsHttpEnabled() ? TEXT("enabled") : TEXT("disabled")));
                return true;
            }
            if (!Tool->ChangePower(TEXT("Offset mm"), TEXT("-4")) ||
                !Tool->ChangePower(TEXT("Pinion T"), TEXT("29")) || !Click(*Window, TEXT("ChassisNotesOpen")))
                return Fail(TEXT("Start from modified board"));
            Step = FParse::Param(FCommandLine::Get(), TEXT("ChassisNotesLocal")) ? EStep::Browser : EStep::Preview;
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
            Picker->Car = {TEXT("b7420000-0000-4000-8000-000000000001"), TEXT("Race buggy"), TEXT("B74.2")};
            Picker->Catalog.CurrentId = TEXT("b7420000-0000-4000-8000-000000000013");
            Picker->Catalog.CurrentSetupVersion = 42;
            Picker->Review = ChassisNotes::Review(Picker->Car, Picker->Catalog.Current(), Body);
            Picker->ShowReview(false);
            if (Tool->PowerValue(TEXT("Pinion T")) != TEXT("29")) return Fail(TEXT("Preview changed the board"));
            Frames = 0;
            Step = EStep::Apply;
            return false;
        }
        if (++Frames < 12) return false;
        if (!Click(*Picker, TEXT("ChassisNotesApply")) || Tool->PowerValue(TEXT("Pinion T")) != TEXT("26") ||
            Tool->PowerValue(TEXT("Offset mm")) != TEXT("0")) return Fail(TEXT("Apply did not start from stock"));
        if (!Tool->ChangePower(TEXT("Pinion T"), TEXT("24")) || !Tool->CloseBoard(true) || !CheckSaved())
            return Fail(TEXT("Save & Drive lost the local edit or source"));
        Frames = 0;
        Step = EStep::Drive;
        return false;
    }

private:
    enum class EStep { Start, Browser, InvalidEmail, UnknownEmail, Verify, Setups, Current, SignOut, Expired, Replay, Preview, Apply, Drive };
    EStep Step = EStep::Start;
    FAutomationTestBase& Test;
    const double Started = FPlatformTime::Seconds();
    int Frames = 0;
    FString Body;
    TMap<FString, FString> Applied;
    TSharedPtr<ChassisNotes::FClient> Restored;

    bool Fail(const FString& What) { Test.AddError(What); return true; }

    bool CheckSaved() const
    {
        FChassisNotesSource Source;
        const auto Saved = LoadB74Setup(nullptr, &Source);
        return Saved.power.gear.pinion == 24 && Saved.power.battery.offset == 0 &&
            Source.Version == 7 && Source.CurrentSetupVersion == 42 && Source.Snapshot == Body;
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

// This opt-in pass submits just the email on rc-mech's existing sign-in page.
// No production requests, account creation, or changes to garage records.
bool FChassisNotesPlay::LocalSignIn(SChassisNotesPicker& Picker)
{
    if (ChassisNotes::Origin() != ChassisNotes::Local) return Fail(TEXT("Local sign-in requires localhost"));
    if (Picker.Client->Busy()) return false;
    if (Step == EStep::Browser || Step == EStep::InvalidEmail || Step == EStep::UnknownEmail)
    {
        if (Picker.Client->SignedIn()) return Fail(TEXT("An existing sign-in must be left untouched"));
        if (Find(Picker, TEXT("SChassisNotesEmailLink")) ||
            Find(Picker, TEXT("SEditableTextBox"), TEXT("ChassisNotesLink")))
            return Fail(TEXT("Local sign-in must not ask for a verification URL"));
        auto Browser = StaticCastSharedPtr<SWebBrowser>(Find(Picker, TEXT("SWebBrowser")));
        if (!Browser) return Fail(TEXT("Unreal Web Browser unavailable"));
        if (Browser->IsLoading() || Browser->GetUrl() != FString(ChassisNotes::Local) + TEXT("/sign-in")) return false;
        if (Step == EStep::Browser)
        {
            Browser->ExecuteJavascript(TEXT(R"JS(
                (() => {
                    const timer = setInterval(() => {
                        const field = document.getElementById('owner-email');
                        if (!field || location.origin !== 'http://localhost:8787') return;
                        clearInterval(timer);
                        field.value = 'invalid';
                        field.dispatchEvent(new Event('input', {bubbles: true}));
                        field.form.requestSubmit();
                        const rejected = setInterval(() => {
                            if (document.getElementById('email-validation')) {
                                clearInterval(rejected);
                                document.title = 'ClubCircuitInvalidEmail';
                            }
                        }, 100);
                    }, 100);
                })();
            )JS"));
            Step = EStep::InvalidEmail;
            return false;
        }
        const bool Retry = Step == EStep::UnknownEmail;
        if (!Retry)
        {
            if (Browser->GetTitleText().ToString() != TEXT("ClubCircuitInvalidEmail")) return false;
            if (!Picker.Notice.IsEmpty()) return Fail(TEXT("Invalid form triggered verification"));
        }
        else
        {
            if (Picker.Notice.IsEmpty()) return false;
            if (!Picker.Notice.Contains(TEXT("No active sign-in request")) && !Picker.Notice.Contains(TEXT("Could not sign in locally")))
                return Fail(TEXT("Unexpected response to unrecognized email"));
            if (!ChassisNotes::Credentials::Read().IsEmpty()) return Fail(TEXT("Unrecognized email saved a session"));
            Picker.Notice.Reset();
        }
        const FString Email = Retry ? FPlatformMisc::GetEnvironmentVariable(TEXT("OWNER_EMAIL")) :
            FString(TEXT("club-circuit-unregistered@example.invalid"));
        if (Email.IsEmpty()) return Fail(TEXT("Local owner email unavailable"));
        Browser->ExecuteJavascript(FString::Printf(TEXT(R"JS(
            (() => {
                const timer = setInterval(() => {
                    const field = document.getElementById('owner-email');
                    if (!field || location.href !== 'http://localhost:8787/sign-in') return;
                    clearInterval(timer);
                    field.value = "%s";
                    field.dispatchEvent(new Event('input', {bubbles: true}));
                    field.form.querySelector('[type=submit]').click();
                }, 100);
            })();
        )JS"), *Email.ReplaceCharWithEscapedChar()));
        Step = Retry ? EStep::Verify : EStep::UnknownEmail;
        return false;
    }
    if (Step == EStep::Verify)
    {
        if (!Picker.Notice.IsEmpty()) return Fail(TEXT("Local verification or cars failed"));
        if (!Picker.Client->SignedIn()) return false;
        if (Find(Picker, TEXT("SWebBrowser"))) return Fail(TEXT("Sign-in page still visible after success"));
#if PLATFORM_WINDOWS
        Restored = MakeShared<ChassisNotes::FClient>();
        if (!Restored->SignedIn()) return Fail(TEXT("Session did not persist securely"));
#endif
        Test.AddInfo(FString::Printf(TEXT("ChassisNotes browser and Better Auth · %d owned cars"), Picker.Cars.Num()));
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
        Test.AddInfo(FString::Printf(TEXT("Local setup list · %d saved · current %s"), Picker.Catalog.Setups.Num(),
            Picker.Catalog.CurrentId.IsEmpty() ? TEXT("absent") : TEXT("available")));
        Picker.SelectSetup(Picker.Catalog.Current());
        Step = EStep::Current;
        return false;
    }
    if (Step == EStep::Current && (!Picker.Notice.IsEmpty() ||
        (Picker.Catalog.CurrentId.IsEmpty() ? !Picker.Review.Problem.Contains(TEXT("no current setup")) :
         Picker.Review.Source.SetupId != Picker.Catalog.CurrentId))) return Fail(TEXT("Local current setup response"));
    if (Step == EStep::SignOut)
    {
        if (Picker.Client->SignedIn() || !ChassisNotes::Credentials::Read().IsEmpty() || Picker.Notice != TEXT("Signed out."))
            return Fail(TEXT("Sign-out failed"));
        if (Restored)
        {
            // The browser flow revoked the same session this client restored.
            Picker.Client = MoveTemp(Restored);
            Picker.LoadCars();
            Step = EStep::Expired;
            return false;
        }
    }
    if (Step == EStep::Expired && (Picker.Client->SignedIn() || !Picker.Notice.Contains(TEXT("session expired"))))
        return Fail(TEXT("Revoked session was accepted"));
    if (Step == EStep::SignOut || Step == EStep::Expired)
    {
        Picker.FinishLocalSignIn(FPlatformMisc::GetEnvironmentVariable(TEXT("OWNER_EMAIL")));
        Step = EStep::Replay;
        return false;
    }
    if (Step == EStep::Replay)
    {
        if (Picker.Client->SignedIn() || !Picker.Notice.Contains(TEXT("No active sign-in request")))
            return Fail(TEXT("One-time link was accepted twice"));
        Test.AddInfo(TEXT("CHASSISNOTES LOCAL SIGN-IN PASSED · email only, sign-out, session expiry and single-use link"));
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
    if (ChassisNotes::Origin() != ChassisNotes::Local)
    {
        AddError(TEXT("The ChassisNotes PIE test runs only against localhost."));
        return false;
    }
    if (!FParse::Param(FCommandLine::Get(), TEXT("CarpetTest")) ||
        !FParse::Param(FCommandLine::Get(), TEXT("BoardFixture")))
    {
        AddInfo(TEXT("Requires isolated -CarpetTest -BoardFixture slots"));
        return true;
    }
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    ADD_LATENT_AUTOMATION_COMMAND(FChassisNotesPlay(*this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
#endif
