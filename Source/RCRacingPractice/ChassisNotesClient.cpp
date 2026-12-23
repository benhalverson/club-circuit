#include "ChassisNotesClient.h"

#include "Async/Async.h"
#include "ChassisNotesCredentials.h"
#include "HttpManager.h"
#include "HttpModule.h"
#include "Ssl.h"
#include "Misc/ScopeExit.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif
THIRD_PARTY_INCLUDES_START
#include <curl/curl.h>
THIRD_PARTY_INCLUDES_END

namespace ChassisNotes
{
namespace
{
struct FReplyData
{
    long Status = 0;
    bool TooLarge = false;
    bool InvalidToken = false;
    TArray<uint8> Bytes;
    FString Cookie;

    FString Body() const
    {
        if (Bytes.IsEmpty()) return {};
        FUTF8ToTCHAR Data(reinterpret_cast<const ANSICHAR*>(Bytes.GetData()), Bytes.Num());
        return FString(Data.Length(), Data.Get());
    }

    static size_t Receive(char* Data, size_t Size, size_t Count, void* Context)
    {
        auto& Reply = *static_cast<FReplyData*>(Context);
        const size_t Length = Size * Count;
        if (Length > size_t(8 * 1024 * 1024 - Reply.Bytes.Num()))
        {
            Reply.TooLarge = true;
            return 0;
        }
        Reply.Bytes.Append(reinterpret_cast<uint8*>(Data), int32(Length));
        return Length;
    }

    static size_t Header(char* Data, size_t Size, size_t Count, void* Context)
    {
        const size_t Length = Size * Count;
        FUTF8ToTCHAR Converted(Data, int32(Length));
        FString Line(Converted.Length(), Converted.Get());
        if (Line.RemoveFromStart(TEXT("Location:"), ESearchCase::IgnoreCase))
        {
            // Verification omits callbackURL. Only Better Auth's specific
            // rejection at the site root identifies a spent or unknown link.
            Line.TrimStartAndEndInline();
            static_cast<FReplyData*>(Context)->InvalidToken = Line == Origin() + TEXT("/?error=INVALID_TOKEN");
        }
        else if (Line.RemoveFromStart(TEXT("Set-Cookie:"), ESearchCase::IgnoreCase))
        {
            FString Cookie, Attributes;
            if (!Line.Split(TEXT(";"), &Cookie, &Attributes)) Cookie = Line;
            Cookie.TrimStartAndEndInline();
            if (ValidSession(Cookie, Origin())) static_cast<FReplyData*>(Context)->Cookie = MoveTemp(Cookie);
        }
        return Length;
    }
};

CURLcode UseEngineCertificates(CURL*, void* Context, void* Manager)
{
    static_cast<ISslCertificateManager*>(Manager)->AddCertificatesToSslContext(static_cast<SSL_CTX*>(Context));
    return CURLE_OK;
}

int CheckCancelled(void* Context, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
    return static_cast<std::atomic_bool*>(Context)->load() ? 1 : 0;
}

// UE 5.9's standard request follows redirects and logs URLs on timeout.
// Use the engine's libcurl with a private handle so the one-time link and
// Cookie header stay out of HTTP traces and never follow a redirect.
FReplyData Exchange(const FString& Url, const FString& Cookie, bool SignOut, std::atomic_bool& Cancelled,
    ISslCertificateManager& Certificates)
{
    FReplyData Reply;
    CURL* Handle = curl_easy_init();
    if (!Handle) return Reply;
    curl_slist* Headers = curl_slist_append(nullptr, "Accept: application/json");
    ON_SCOPE_EXIT { curl_easy_cleanup(Handle); curl_slist_free_all(Headers); };
    curl_easy_setopt(Handle, CURLOPT_URL, TCHAR_TO_UTF8(*Url));
    curl_easy_setopt(Handle, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(Handle, CURLOPT_NOPROXY, "localhost");
    curl_easy_setopt(Handle, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(Handle, CURLOPT_CONNECTTIMEOUT, 5L);
    curl_easy_setopt(Handle, CURLOPT_TIMEOUT, 15L);
    curl_easy_setopt(Handle, CURLOPT_SSL_CTX_FUNCTION, UseEngineCertificates);
    curl_easy_setopt(Handle, CURLOPT_SSL_CTX_DATA, &Certificates);
    curl_easy_setopt(Handle, CURLOPT_WRITEFUNCTION, FReplyData::Receive);
    curl_easy_setopt(Handle, CURLOPT_WRITEDATA, &Reply);
    curl_easy_setopt(Handle, CURLOPT_HEADERFUNCTION, FReplyData::Header);
    curl_easy_setopt(Handle, CURLOPT_HEADERDATA, &Reply);
    if (!Cookie.IsEmpty()) curl_easy_setopt(Handle, CURLOPT_COOKIE, TCHAR_TO_UTF8(*Cookie));
    if (SignOut)
    {
        Headers = curl_slist_append(Headers, "Content-Type: application/json");
        Headers = curl_slist_append(Headers, TCHAR_TO_UTF8(*(TEXT("Origin: ") + Origin())));
        curl_easy_setopt(Handle, CURLOPT_POSTFIELDS, "{}");
    }
    else
    {
        curl_easy_setopt(Handle, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(Handle, CURLOPT_XFERINFOFUNCTION, CheckCancelled);
        curl_easy_setopt(Handle, CURLOPT_XFERINFODATA, &Cancelled);
    }
    curl_easy_setopt(Handle, CURLOPT_HTTPHEADER, Headers);
    if (curl_easy_perform(Handle) == CURLE_OK) curl_easy_getinfo(Handle, CURLINFO_RESPONSE_CODE, &Reply.Status);
    return Reply;
}

// The worker may issue a fresh session just as the driver closes the picker.
// Revoke only this response's cookie, without changing any saved session.
void DiscardSignIn(FString Cookie)
{
    if (Cookie.IsEmpty() || IsEngineExitRequested()) return;
    const FString Url = Origin() + TEXT("/api/auth/sign-out");
    auto& Http = FHttpModule::Get();
    if (!Http.IsHttpEnabled() || !Http.GetHttpManager().IsDomainAllowed(Url)) return;
    auto* Certificates = &FSslModule::Get().GetCertificateManager();
    Async(EAsyncExecution::ThreadPool, [Cookie = MoveTemp(Cookie), Url, Certificates] {
        std::atomic_bool Cancelled{false};
        Exchange(Url, Cookie, true, Cancelled, *Certificates);
    });
}
}

FClient::FClient() : Session(Credentials::Read()) {}
FClient::~FClient() { Cancel(); }

void FClient::Cancel()
{
    if (Pending) Pending->store(true);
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

void FClient::Send(ERequest Request, const FString& Path, FComplete Complete, FString ExpectedEmail)
{
    Cancel();
    const FString Url = Origin() + Path;
    const FString Cookie = Request == ERequest::Verify ? FString{} : Session;
    if (Request == ERequest::SignOut) Forget();
    auto& Http = FHttpModule::Get();
    if (!Http.IsHttpEnabled() || !Http.GetHttpManager().IsDomainAllowed(Url))
    {
        Complete(TEXT("ChassisNotes is unavailable. Your local setup is still available."), {});
        return;
    }
    auto* Certificates = &FSslModule::Get().GetCertificateManager();
    Pending = MakeShared<std::atomic_bool, ESPMode::ThreadSafe>(false);
    Async(EAsyncExecution::ThreadPool, [Weak = AsWeak(), Request, Url, Cookie, Certificates, Cancelled = Pending,
        ExpectedEmail = MoveTemp(ExpectedEmail),
        Complete = MoveTemp(Complete)]() mutable
    {
        auto Reply = Exchange(Url, Cookie, Request == ERequest::SignOut, *Cancelled, *Certificates);
        // Local rc-mech uses the same token for every address, even across
        // requests. A neutral POST response alone cannot identify the driver.
        const bool WrongAccount = Request == ERequest::Verify && !ExpectedEmail.IsEmpty() &&
            Reply.Status == 200 && !VerifiedEmailMatches(Reply.Body(), ExpectedEmail);
        if (Request == ERequest::Verify) Reply.Bytes.Empty();
        AsyncTask(ENamedThreads::GameThread, [Weak, Request, Cancelled, WrongAccount, Reply = MoveTemp(Reply),
            Complete = MoveTemp(Complete)]() mutable
        {
            const auto Self = Weak.Pin();
            const bool Abandoned = !Self || Cancelled->load();
            if (Request == ERequest::Verify && (Abandoned || WrongAccount || Reply.Status != 200))
                DiscardSignIn(MoveTemp(Reply.Cookie));
            if (Abandoned) return;
            Self->Pending.Reset();
            const long Status = Reply.Status;
            FString Error, Body;
            if (Reply.TooLarge) Error = TEXT("This response is too large to import.");
            else if (Request == ERequest::SignOut)
            {
                if (Status != 200 && Status != 401) Error = TEXT("Signed out locally. Could not confirm server sign-out.");
            }
            else if (!Status) Error = TEXT("Cannot connect to ChassisNotes. Check your connection or use the local board.");
            else if (Status == 429) Error = TEXT("Too many requests. Wait a moment and try again.");
            else if (Status >= 500) Error = TEXT("ChassisNotes is temporarily unavailable. Try again later.");
            else if (Request == ERequest::Verify)
            {
                if (Origin() == Local && Status == 302 && Reply.InvalidToken)
                    Error = TEXT("No active sign-in request. Check your email address and try again.");
                else if (Origin() == Local && (WrongAccount || Status != 200 || Reply.Cookie.IsEmpty()))
                    Error = TEXT("Could not sign in locally. Check your ChassisNotes email and try again.");
                else if (Status != 200 || Reply.Cookie.IsEmpty())
                    Error = TEXT("This link has expired or was already used. Request another link.");
                else Self->Remember(MoveTemp(Reply.Cookie));
            }
            else if (Status == 401 || Status == 403)
            {
                Self->Forget();
                Error = TEXT("Your session expired. Sign in again.");
            }
            else if (Status == 404) Error = TEXT("That car or setup is unavailable. Refresh your garage.");
            else if (Status != 200) Error = TEXT("Could not load ChassisNotes data. Try again.");
            else
            {
                if (!Reply.Cookie.IsEmpty() && !Reply.Cookie.Equals(Self->Session, ESearchCase::CaseSensitive))
                    Self->Remember(MoveTemp(Reply.Cookie));
                Body = Reply.Body();
            }
            Complete(MoveTemp(Error), MoveTemp(Body));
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

void FClient::Verify(const FString& Link, FComplete Complete)
{
    FString Path;
    if (Origin() != Production || !VerificationPath(Link, Production, Path))
    {
        Complete(TEXT("Invalid ChassisNotes sign-in link."), {});
        return;
    }
    Send(ERequest::Verify, Path, MoveTemp(Complete));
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
    Send(ERequest::SignOut, TEXT("/api/auth/sign-out"), MoveTemp(Complete));
}
}
