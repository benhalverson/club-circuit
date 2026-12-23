#include "ChassisNotesClient.h"

#include "ChassisNotesBridge.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "IWebBrowserWindow.h"
#include "Misc/Paths.h"
#include "SWebBrowserView.h"
#include "WebBrowserModule.h"

namespace ChassisNotes
{
// Use the site's existing returnTo option. Completing sign-in removes the query
// without opening the web garage and starting its separate offline sync.
static FString SignInPage() { return Origin() + TEXT("/sign-in?returnTo=%2Fsign-in"); }
static FString ReturnPage() { return Origin() + TEXT("/sign-in"); }

bool TrustedPage(const FString& Url)
{
    return Url.Equals(SignInPage(), ESearchCase::CaseSensitive) ||
        Url.Equals(ReturnPage(), ESearchCase::CaseSensitive);
}

static FBrowserContextSettings BrowserContext()
{
    FString Name = Origin() == Local ? TEXT("ChassisNotesLocal") : TEXT("ChassisNotesProduction");
#if WITH_DEV_AUTOMATION_TESTS
    if (FParse::Param(FCommandLine::Get(), TEXT("BoardFixture"))) Name += TEXT("Test");
#endif
    FBrowserContextSettings Context(Name);
    // CEF requires profile directories under the running engine's versioned cache root.
    // Unreal owns the lock and may suffix the directory for a concurrent editor.
    auto* Singleton = IWebBrowserModule::Get().GetSingleton();
    if (!Singleton) return Context;
    const FString Base = FPaths::ConvertRelativePathToFull(Singleton->ApplicationCacheDir());
    TArray<FString> Roots;
    IFileManager::Get().FindFiles(Roots, *(Base / TEXT("webcache_*")), false, true);
    Roots.RemoveAll([&](const auto& Root) { return !FPaths::FileExists(Base / Root / TEXT("lockfile")); });
    if (Roots.Num() == 1)
    {
        Context.CookieStorageLocation = Base / Roots[0] / Name;
        Context.bPersistSessionCookies = true;
    }
    return Context;
}

FClient::~FClient() { Cancel(); }

void FClient::Cancel()
{
    ++Sequence;
    Pending = nullptr;
    SessionChanged = nullptr;
    Authenticated = false;
    if (Bridge.IsValid()) Bridge->OnResponse.Unbind();
    if (Browser)
    {
        if (auto Window = Browser->GetBrowserWindow())
        {
            if (Bridge.IsValid()) Window->UnbindUObject(TEXT("chassisnotes"), Bridge.Get(), false);
            if (FSlateApplication::IsInitialized()) Window->UnbindInputMethodSystem();
            Window->CloseBrowser(true);
        }
        Browser.Reset();
    }
    Bridge.Reset();
}

TSharedRef<SWebBrowserView> FClient::Open(FComplete OnSession)
{
    Cancel();
    SessionChanged = MoveTemp(OnSession);
    Bridge.Reset(NewObject<UChassisNotesBridge>());
    Bridge->OnResponse.BindSP(this, &FClient::Respond);
    Browser = SNew(SWebBrowserView)
        .ContextSettings(BrowserContext()).InitialURL(SignInPage())
        .ShowErrorMessage(false).SupportsThumbMouseButtonNavigation(false).JSBindingsInMainFrameOnly(true)
        .OnBeforeNavigation_Lambda([](const FString& Url, const FWebNavigationRequest& Navigation) {
            return !Navigation.bIsMainFrame || !TrustedPage(Url);
        })
        .OnBeforePopup_Lambda([](FString, FString) { return true; })
        .OnLoadCompleted(this, &FClient::Loaded)
        .OnUrlChanged(this, &FClient::LocationChanged)
        .OnLoadError(this, &FClient::LoadFailed);
    if (Browser->GetBrowserWindow())
    {
        auto& Slate = FSlateApplication::Get();
        if (auto* Input = Slate.GetTextInputMethodSystem())
        {
            Browser->BindInputMethodSystem(Input);
            Slate.OnPreShutdown().AddSP(Browser.ToSharedRef(), &SWebBrowserView::UnbindInputMethodSystem);
        }
    }
    return Browser.ToSharedRef();
}

void FClient::LoadFailed()
{
    if (!SessionChanged) return;
    Pending = nullptr;
    Authenticated = false;
    auto Notify = SessionChanged;
    Notify(TEXT("Cannot load ChassisNotes. Check your connection and retry."), {});
}

void FClient::Loaded()
{
    if (!Browser || !TrustedPage(Browser->GetUrl())) { LoadFailed(); return; }
    Browser->BindUObject(TEXT("chassisnotes"), Bridge.Get(), false);
    // Keep the site's own passkey button, click handler and feedback. Only change presentation.
    Browser->ExecuteJavascript(TEXT(R"JS(
        (() => {
            if (location.pathname !== '/sign-in' || document.getElementById('club-circuit-style')) return;
            const style = document.createElement('style');
            style.id = 'club-circuit-style';
            style.textContent = `
                section[aria-labelledby="sign-in-title"] > :is(form, form + div, button + button, p:not([role=status])) {
                    display: none !important;
                }`;
            document.head.append(style);
        })();
    )JS"));
    if (!Authenticated) CheckSession();
}

// Angular can complete the return navigation without a document reload.
void FClient::LocationChanged(const FText& Url)
{
    if (Browser && !Authenticated && !Browser->IsLoading() &&
        Url.ToString().Equals(ReturnPage(), ESearchCase::CaseSensitive))
        CheckSession();
}

void FClient::CheckSession()
{
    if (SessionChanged) Send(ERequest::Session, TEXT("/api/auth/get-session"), SessionChanged);
}

void FClient::Send(ERequest Kind, const FString& Path, FComplete Complete)
{
    if (!Browser || !TrustedPage(Browser->GetUrl()))
    {
        Complete(TEXT("Open ChassisNotes again to connect."), {});
        return;
    }
    Request = Kind;
    Pending = MoveTemp(Complete);
    // Paths consist only of fixed routes and validated IDs. Session details never leave CEF.
    Browser->ExecuteJavascript(FString::Printf(TEXT(R"JS(
        (async (id, origin, path) => {
            if (window.top !== window || location.origin !== origin) return;
            const reply = (status, body = '') => window.ue.chassisnotes.respond(id, status, body);
            try {
                const options = {credentials: 'same-origin', mode: 'same-origin', redirect: 'error',
                    cache: 'no-store', signal: AbortSignal.timeout(60000)};
                if (path === '/api/auth/sign-out') {
                    options.method = 'POST';
                    options.headers = {'Content-Type': 'application/json'};
                    options.body = '{}';
                }
                const response = await fetch(path, options);
                if (response.status !== 200) return reply(response.status);
                if (path === '/api/auth/get-session') {
                    const result = await response.json();
                    if (result?.session?.id) return reply(200);
                    return reply(window.PublicKeyCredential && navigator.credentials?.get ? 401 : 501);
                }
                if (path === '/api/auth/sign-out') return reply((await response.json())?.success ? 200 : 502);
                if (!response.headers.get('content-type')?.includes('application/json')) return reply(502);
                if (Number(response.headers.get('content-length')) > 8388608) return reply(413);
                const data = await response.blob();
                return data.size > 8388608 ? reply(413) : reply(200, await data.text());
            } catch {
                return reply(0);
            }
        })(%d, '%s', '%s');
    )JS"), ++Sequence, *Origin(), *Path));
}

void FClient::Finish(FString Error, FString Body)
{
    auto Complete = MoveTemp(Pending);
    Complete(MoveTemp(Error), MoveTemp(Body));
}

void FClient::Respond(int32 RequestId, int32 Status, const FString& Body)
{
    if (RequestId != Sequence || !Pending || !Browser) return;
    if (!TrustedPage(Browser->GetUrl())) { LoadFailed(); return; }
    if (Request == ERequest::Session && (Status == 200 || Status == 401))
    {
        Authenticated = Status == 200;
        Finish({});
    }
    else if (Request == ERequest::SignOut && (Status == 200 || Status == 401))
    {
        Authenticated = false;
        Finish({});
    }
    else if (Status == 401)
    {
        Authenticated = false;
        Finish(TEXT("Your session expired. Sign in again."));
    }
    else if (Request == ERequest::SignOut) Finish(TEXT("Could not sign out. Check your connection and retry."));
    else if (Status == 403) Finish(TEXT("ChassisNotes denied access. Check your account or sign out."));
    else if (Status == 501 && Request == ERequest::Session) Finish(TEXT("Passkeys are unavailable in this browser."));
    else if (Status == 413 || Body.Len() > 8 * 1024 * 1024) Finish(TEXT("This response is too large to import."));
    else if (Status == 429) Finish(TEXT("Too many requests. Wait a moment and try again."));
    else if (Status == 404) Finish(TEXT("That car or setup is unavailable. Refresh your garage."));
    else if (Status != 200) Finish(TEXT("Could not reach ChassisNotes. Check your connection and retry."));
    else Finish({}, Body);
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
