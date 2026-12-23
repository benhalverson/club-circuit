#include "ChassisNotesClient.h"

#include "Async/Async.h"
#include "ChassisNotesCredentials.h"
#include "HttpManager.h"
#include "HttpModule.h"

namespace ChassisNotes
{
static bool Available(const FString& Path)
{
    if (IsEngineExitRequested()) return false;
    auto& Http = FHttpModule::Get();
    return Http.IsHttpEnabled() && !Http.IsNullHttpEnabled() && Http.GetHttpManager().IsDomainAllowed(Origin() + Path);
}

FClient::FClient() : Session(Credentials::Read()) {}
FClient::~FClient() { Cancel(); }

void FClient::Cancel()
{
    if (Pending) Pending->Cancel();
    Pending.Reset();
}

void FClient::Forget()
{
    Session.Reset();
    Notice = Credentials::Clear() ? FString{} : TEXT("Could not remove the Windows credential. Check Credential Manager.");
}

void FClient::Remember(FString Cookie)
{
    Session = MoveTemp(Cookie);
    Notice = Credentials::Write(Session) ? FString{} :
        TEXT("Secure storage unavailable. Signed in for this board only.");
}

void FClient::Send(ERequest Kind, FString Path, FComplete Complete, FString ExpectedEmail)
{
    Cancel();
    const FString Cookie = Kind == ERequest::Verify ? FString{} : Session;
    if (Kind == ERequest::SignOut) Forget();
    if (!Available(Kind == ERequest::Verify ? FString(VerifyPath) : Path) || (Kind != ERequest::Verify && Cookie.IsEmpty()))
    {
        Complete(Kind == ERequest::SignOut ? TEXT("Signed out locally. Could not confirm server sign-out.") :
            TEXT("ChassisNotes is unavailable. Your local setup is still available."), {});
        return;
    }

    Pending = MakeShared<UE::Tasks::FCancellationToken>();
    Async(EAsyncExecution::ThreadPool, [Weak = AsWeak(), Kind, Path = MoveTemp(Path), Cookie, Task = Pending,
        ExpectedEmail = MoveTemp(ExpectedEmail), Complete = MoveTemp(Complete)]() mutable {
        // Leaving the board cancels reads and pending verification, but sign-out must still finish.
        auto Reply = Credentials::Exchange(Path, Cookie, Kind == ERequest::SignOut ? nullptr : Task.Get());
        // rc-mech reuses the same local token for every address.
        const bool WrongAccount = Kind == ERequest::Verify && !ExpectedEmail.IsEmpty() &&
            Reply.Status == 200 && !VerifiedEmailMatches(Reply.Body, ExpectedEmail);
        if (Kind == ERequest::Verify) Reply.Body.Empty();
        AsyncTask(ENamedThreads::GameThread, [Weak, Kind, Task, WrongAccount, Reply = MoveTemp(Reply),
            Complete = MoveTemp(Complete)]() mutable {
            const auto Self = Weak.Pin();
            const bool Abandoned = !Self || Task->IsCanceled();
            const int32 Status = Reply.Status;
            if (Kind == ERequest::Verify && (Abandoned || WrongAccount || Status != 200) &&
                !Reply.Cookie.IsEmpty() && Available(Credentials::SignOutPath))
                Async(EAsyncExecution::ThreadPool, [Issued = MoveTemp(Reply.Cookie)] {
                    Credentials::Exchange(Credentials::SignOutPath, Issued);
                });
            if (Abandoned) return;
            Self->Pending.Reset();
            FString Error;
            if (Kind == ERequest::SignOut)
            {
                if (Status != 200 && Status != 401) Error = TEXT("Signed out locally. Could not confirm server sign-out.");
            }
            else if (!Status) Error = TEXT("Cannot connect to ChassisNotes. Check your connection or use the local board.");
            else if (Status == 413) Error = TEXT("This response is too large to import.");
            else if (Status == 429) Error = TEXT("Too many requests. Wait a moment and try again.");
            else if (Status >= 500) Error = TEXT("ChassisNotes is temporarily unavailable. Try again later.");
            else if (Kind == ERequest::Verify)
            {
                if (Origin() == Local && Reply.InvalidToken)
                    Error = TEXT("No active sign-in request. Check your email address and try again.");
                else if (WrongAccount || Status != 200 || Reply.Cookie.IsEmpty())
                    Error = Origin() == Local ? TEXT("Could not sign in locally. Check your ChassisNotes email and try again.") :
                        TEXT("This link has expired or was already used. Request another link.");
                else Self->Remember(MoveTemp(Reply.Cookie));
            }
            else if (Status == 401 || Status == 403)
            {
                Self->Forget();
                Error = TEXT("Your session expired. Sign in again.");
            }
            else if (Status == 404) Error = TEXT("That car or setup is unavailable. Refresh your garage.");
            else if (Status != 200) Error = TEXT("Could not load ChassisNotes data. Try again.");
            else if (!Reply.Cookie.IsEmpty() && !Reply.Cookie.Equals(Self->Session, ESearchCase::CaseSensitive))
                Self->Remember(MoveTemp(Reply.Cookie));
            Complete(MoveTemp(Error), MoveTemp(Reply.Body));
        });
    });
}

void FClient::SignInLocal(const FString& SubmittedEmail, FComplete Complete)
{
#if !UE_BUILD_SHIPPING
    if (Origin() == Local && !SubmittedEmail.TrimStartAndEnd().IsEmpty() && SubmittedEmail.Len() <= 320)
    {
        // Match rc-mech's local generator. Only native code handles the token.
        FString Token = FPlatformMisc::GetEnvironmentVariable(TEXT("MAGIC_LINK_TEST_TOKEN"));
        if (Token.IsEmpty()) Token = TEXT("local-test-token");
        Send(ERequest::Verify, VerificationRequest(Token), MoveTemp(Complete), SubmittedEmail);
        return;
    }
#endif
    Complete(TEXT("Local sign-in is unavailable."), {});
}

void FClient::VerifyToken(const FString& Token, FComplete Complete)
{
    if (Origin() != Production || Token.IsEmpty())
    {
        Complete(TEXT("Invalid ChassisNotes sign-in link."), {});
        return;
    }
    Send(ERequest::Verify, VerificationRequest(Token), MoveTemp(Complete));
}

void FClient::Cars(FComplete Complete)
{
    Send(ERequest::Read, TEXT("/api/v1/cars"), MoveTemp(Complete));
}

void FClient::Setups(const FCar& Car, FComplete Complete)
{
    if (!ValidId(Car.Id)) { Complete(TEXT("Invalid car ID."), {}); return; }
    Send(ERequest::Read, TEXT("/api/v1/cars/") + Car.Id + TEXT("/setups"), MoveTemp(Complete));
}

void FClient::Setup(const FCar& Car, const FSelection& Choice, FComplete Complete)
{
    if (!ValidId(Car.Id) || (!Choice.IsCurrent() && (!ValidId(Choice.SetupId) || Choice.SetupId == TEXT("current"))))
    {
        Complete(TEXT("Invalid setup selection."), {});
        return;
    }
    Send(ERequest::Read, TEXT("/api/v1/cars/") + Car.Id + TEXT("/setups/") +
        (Choice.IsCurrent() ? FString(TEXT("current")) : Choice.SetupId), MoveTemp(Complete));
}

void FClient::SignOut(FComplete Complete)
{
    Send(ERequest::SignOut, Credentials::SignOutPath, MoveTemp(Complete));
}
}
