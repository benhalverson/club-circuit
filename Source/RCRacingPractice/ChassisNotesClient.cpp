#include "ChassisNotesClient.h"

#include "Async/Async.h"
#include "ChassisNotesCredentials.h"
#include "Http.h"
#include "HttpManager.h"

namespace ChassisNotes
{
namespace
{
constexpr TCHAR SignOutPath[] = TEXT("/api/auth/sign-out");

FHttpRequestPtr AuthenticatedRequest(const FString& Path, const FString& Cookie)
{
    if (Cookie.IsEmpty() || IsEngineExitRequested()) return {};
    const FString Url = Origin() + Path;
    // UE 5.9 redacts Set-Cookie but prints the outgoing Cookie in verbose
    // and per-URL HTTP diagnostics. Never submit a credential in those modes.
    if (UE_LOG_ACTIVE(LogHttp, Verbose)) return {};
    if (const auto* Inspect = IConsoleManager::Get().FindConsoleVariable(TEXT("http.UrlPatternsToInspect")))
    {
        TArray<FString> Patterns;
        Inspect->GetString().ParseIntoArrayWS(Patterns);
        if (Patterns.ContainsByPredicate([&](const FString& Pattern) { return Url.Contains(Pattern); })) return {};
    }
    auto Http = FHttpModule::Get().CreateRequest();
    Http->SetURL(Url);
    Http->SetTimeout(15);
    Http->SetHeader(TEXT("Accept"), TEXT("application/json"));
    Http->SetHeader(TEXT("Cookie"), Cookie);
    if (Path == SignOutPath)
    {
        Http->SetVerb(TEXT("POST"));
        Http->SetHeader(TEXT("Origin"), Origin());
        Http->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
        Http->SetContentAsString(TEXT("{}"));
    }
    else Http->SetVerb(TEXT("GET"));
    return Http;
}
}

FClient::FClient() : Session(Credentials::Read()) {}
FClient::~FClient() { Cancel(); }

void FClient::Cancel()
{
    Verifying.Reset();
    // Let a sign-out already sent to the server finish.
    if (auto Previous = MoveTemp(Request); Previous && Previous->GetVerb() == TEXT("GET"))
        Previous->CancelRequest();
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

void FClient::Verify(const FString& Token, FString ExpectedEmail, FComplete Complete)
{
    Cancel();
    const FString Path = VerificationRequest(Token);
    auto& Http = FHttpModule::Get();
    if (!Http.IsHttpEnabled() || !Http.GetHttpManager().IsDomainAllowed(Origin() + VerifyPath))
    {
        Complete(TEXT("ChassisNotes is unavailable. Your local setup is still available."), {});
        return;
    }
    Verifying = MakeShared<FComplete>(MoveTemp(Complete));
    Async(EAsyncExecution::ThreadPool, [Weak = AsWeak(), Callback = Verifying, Path, Email = MoveTemp(ExpectedEmail)] {
        auto Result = Credentials::Verify(Path, Email);
        AsyncTask(ENamedThreads::GameThread, [Weak, Callback, Result = MoveTemp(Result)]() mutable {
            const auto Self = Weak.Pin();
            const bool Abandoned = !Self || Self->Verifying != Callback;
            if (Abandoned || !Result.Error.IsEmpty())
            {
                // Discard any session issued while the picker was closing or for a different local address.
                if (auto Revoke = AuthenticatedRequest(SignOutPath, Result.Cookie)) Revoke->ProcessRequest();
            }
            if (Abandoned) return;
            Self->Verifying.Reset();
            if (Result.Error.IsEmpty()) Self->Remember(MoveTemp(Result.Cookie));
            (*Callback)(MoveTemp(Result.Error), {});
        });
    });
}

void FClient::Send(const FString& Path, FComplete Complete)
{
    Cancel();
    const bool SigningOut = Path == SignOutPath;
    auto Http = AuthenticatedRequest(Path, Session);
    if (SigningOut) Forget();
    if (!Http)
    {
        Complete(SigningOut ? TEXT("Signed out locally. Could not confirm server sign-out.") :
            TEXT("Cannot send a session during detailed HTTP logging. Turn off HTTP tracing and retry."), {});
        return;
    }

    struct FResponseData
    {
        FUtf8String Body;
        FString Cookie;
        bool TooLarge = false;
    };
    const auto Reply = MakeShared<FResponseData>();
    Http->SetResponseBodyReceiveStreamDelegateV2(FHttpRequestStreamDelegateV2::CreateLambda(
        [Reply](void* Data, int64& Size) {
            if (Size > 8 * 1024 * 1024 - Reply->Body.Len())
            {
                Reply->TooLarge = true;
                Size = 0;
            }
            else Reply->Body.AppendChars(static_cast<const UTF8CHAR*>(Data), int32(Size));
        }));
    Http->OnHeaderReceived().BindLambda([Reply](FHttpRequestPtr, const FString& Name, const FString& Header) {
        if (Name == TEXT("Set-Cookie"))
            if (FString Cookie = SessionCookie(Header); !Cookie.IsEmpty()) Reply->Cookie = MoveTemp(Cookie);
    });
    Http->OnProcessRequestComplete().BindLambda([Weak = AsWeak(), SigningOut, Reply, Complete = MoveTemp(Complete)]
        (FHttpRequestPtr Sent, FHttpResponsePtr Response, bool Success) {
        auto Self = Weak.Pin();
        if (!Self || Self->Request != Sent) return;
        Self->Request.Reset();
        const int32 Status = Success && Response && Sent->GetEffectiveURL().Equals(Sent->GetURL(), ESearchCase::CaseSensitive)
            ? Response->GetResponseCode() : 0;
        FString Error, Body;
        if (SigningOut)
        {
            if (Status != 200 && Status != 401) Error = TEXT("Signed out locally. Could not confirm server sign-out.");
        }
        else if (Reply->TooLarge) Error = TEXT("This response is too large to import.");
        else if (!Status) Error = TEXT("Cannot connect to ChassisNotes. Check your connection or use the local board.");
        else if (Status == 429) Error = TEXT("Too many requests. Wait a moment and try again.");
        else if (Status >= 500) Error = TEXT("ChassisNotes is temporarily unavailable. Try again later.");
        else if (Status == 401 || Status == 403)
        {
            Self->Forget();
            Error = TEXT("Your session expired. Sign in again.");
        }
        else if (Status == 404) Error = TEXT("That car or setup is unavailable. Refresh your garage.");
        else if (Status != 200) Error = TEXT("Could not load ChassisNotes data. Try again.");
        else
        {
            if (!Reply->Cookie.IsEmpty() && !Reply->Cookie.Equals(Self->Session, ESearchCase::CaseSensitive))
                Self->Remember(MoveTemp(Reply->Cookie));
            Body = FString(Reply->Body);
        }
        Complete(MoveTemp(Error), MoveTemp(Body));
    });
    Request = Http;
    Http->ProcessRequest();
}

void FClient::SignInLocal(const FString& SubmittedEmail, FComplete Complete)
{
#if !UE_BUILD_SHIPPING
    if (Origin() == Local && !SubmittedEmail.TrimStartAndEnd().IsEmpty() && SubmittedEmail.Len() <= 320)
    {
        // Match rc-mech's local generator. Only native code handles the token.
        FString Token = FPlatformMisc::GetEnvironmentVariable(TEXT("MAGIC_LINK_TEST_TOKEN"));
        if (Token.IsEmpty()) Token = TEXT("local-test-token");
        Verify(Token, SubmittedEmail, MoveTemp(Complete));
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
    Verify(Token, {}, MoveTemp(Complete));
}

void FClient::Cars(FComplete Complete)
{
    Send(TEXT("/api/v1/cars"), MoveTemp(Complete));
}

void FClient::Setups(const FCar& Car, FComplete Complete)
{
    if (!ValidId(Car.Id)) { Complete(TEXT("Invalid car ID."), {}); return; }
    Send(TEXT("/api/v1/cars/") + Car.Id + TEXT("/setups"), MoveTemp(Complete));
}

void FClient::Setup(const FCar& Car, const FSelection& Choice, FComplete Complete)
{
    if (!ValidId(Car.Id) || (!Choice.IsCurrent() && (!ValidId(Choice.SetupId) || Choice.SetupId == TEXT("current"))))
    {
        Complete(TEXT("Invalid setup selection."), {});
        return;
    }
    Send(TEXT("/api/v1/cars/") + Car.Id + TEXT("/setups/") +
        (Choice.IsCurrent() ? FString(TEXT("current")) : Choice.SetupId), MoveTemp(Complete));
}

void FClient::SignOut(FComplete Complete)
{
    Send(SignOutPath, MoveTemp(Complete));
}
}
