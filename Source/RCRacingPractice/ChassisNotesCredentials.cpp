#include "ChassisNotesCredentials.h"
#include "ChassisNotes.h"

#if PLATFORM_WINDOWS
#include "GenericPlatform/GenericPlatformHttp.h"
#include "Misc/ScopeExit.h"
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <wincred.h>
#include <winhttp.h>

namespace ChassisNotes::Credentials
{
// UE 5.9 can log URLs on timeout and Cookie headers during HTTP inspection.
// Keep both secrets in one private WinHTTP session with redirects disabled.
FResponse Exchange(const FString& Path, const FString& Cookie, const UE::Tasks::FCancellationToken* Cancel)
{
    if (Cancel && Cancel->IsCanceled()) return {};
    const FString Base = Origin();
    const bool IsLocal = Base == Local;
    const bool SignOut = Path == SignOutPath;
    HINTERNET Http = WinHttpOpen(TEXT("ClubCircuit"), IsLocal ? WINHTTP_ACCESS_TYPE_NO_PROXY :
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
    if (!Http) return {};
    ON_SCOPE_EXIT { WinHttpCloseHandle(Http); };
    if (!WinHttpSetTimeouts(Http, 5000, 5000, 5000, 15000)) return {};
    HINTERNET Host = WinHttpConnect(Http, *FGenericPlatformHttp::GetUrlDomain(Base),
        FGenericPlatformHttp::GetUrlPort(Base).Get(INTERNET_DEFAULT_HTTPS_PORT), 0);
    if (!Host) return {};
    ON_SCOPE_EXIT { WinHttpCloseHandle(Host); };
    HINTERNET Request = WinHttpOpenRequest(Host, SignOut ? TEXT("POST") : TEXT("GET"), *Path,
        nullptr, nullptr, nullptr, IsLocal ? 0 : WINHTTP_FLAG_SECURE);
    if (!Request) return {};
    ON_SCOPE_EXIT { WinHttpCloseHandle(Request); };

    FString Headers = TEXT("Accept: application/json\r\n");
    if (!Cookie.IsEmpty()) Headers += TEXT("Cookie: ") + Cookie + TEXT("\r\n");
    if (SignOut) Headers += TEXT("Content-Type: application/json\r\nOrigin: ") + Base + TEXT("\r\n");
    char EmptyObject[] = "{}";
    DWORD Length = SignOut ? 2 : 0;
    DWORD Disable = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    DWORD Status = 0, Size = sizeof(Status);
    if (!WinHttpSetOption(Request, WINHTTP_OPTION_DISABLE_FEATURE, &Disable, sizeof(Disable)) ||
        (Cancel && Cancel->IsCanceled()) ||
        !WinHttpSendRequest(Request, *Headers, Headers.Len(), SignOut ? EmptyObject : nullptr, Length, Length, 0) ||
        !WinHttpReceiveResponse(Request, nullptr) ||
        !WinHttpQueryHeaders(Request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            nullptr, &Status, &Size, nullptr)) return {};

    FResponse Reply;
    Reply.Status = int32(Status);
    if (SignOut) return Reply;
    TCHAR Header[4096];
    Size = sizeof(Header);
    Reply.InvalidToken = Status == 302 && WinHttpQueryHeaders(Request, WINHTTP_QUERY_LOCATION, nullptr, Header, &Size, nullptr)
        && (Base + TEXT("/?error=INVALID_TOKEN")).Equals(Header, ESearchCase::CaseSensitive);
    DWORD Index = 0;
    Size = sizeof(Header);
    while (WinHttpQueryHeaders(Request, WINHTTP_QUERY_SET_COOKIE, nullptr, Header, &Size, &Index))
    {
        Reply.Cookie = SessionCookie(Header);
        if (!Reply.Cookie.IsEmpty()) break;
        Size = sizeof(Header);
    }
    if (Status != 200 || (!IsLocal && Cookie.IsEmpty())) return Reply;

    FUtf8String Body;
    UTF8CHAR Chunk[8192];
    DWORD Read = 0;
    while (!Cancel || !Cancel->IsCanceled())
    {
        if (!WinHttpReadData(Request, Chunk, sizeof(Chunk), &Read)) { Reply.Status = 0; break; }
        if (!Read) { Reply.Body = FString(Body); break; }
        if (Read > 8 * 1024 * 1024u - Body.Len()) { Reply.Status = 413; break; }
        Body.AppendChars(Chunk, int32(Read));
    }
    return Reply;
}

static FString Target()
{
    return TEXT("ClubCircuit/ChassisNotes/") + Origin();
}

FString Read()
{
    PCREDENTIALW Stored = nullptr;
    if (!CredReadW(*Target(), CRED_TYPE_GENERIC, 0, &Stored)) return {};
    FString Result;
    if (Stored->CredentialBlob && Stored->CredentialBlobSize <= CRED_MAX_CREDENTIAL_BLOB_SIZE &&
        Stored->CredentialBlobSize % sizeof(TCHAR) == 0)
    {
        Result = FString(int32(Stored->CredentialBlobSize / sizeof(TCHAR)),
            reinterpret_cast<const TCHAR*>(Stored->CredentialBlob));
        SecureZeroMemory(Stored->CredentialBlob, Stored->CredentialBlobSize);
    }
    CredFree(Stored);
    return ValidSession(Result, Origin()) ? Result : FString{};
}

bool Write(const FString& Session)
{
    if (!ValidSession(Session, Origin()) || Session.Len() * sizeof(TCHAR) > CRED_MAX_CREDENTIAL_BLOB_SIZE) return false;
    FString Name = Target();
    CREDENTIALW Credential{};
    Credential.Type = CRED_TYPE_GENERIC;
    Credential.TargetName = Name.GetCharArray().GetData();
    Credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    Credential.CredentialBlobSize = DWORD(Session.Len() * sizeof(TCHAR));
    Credential.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<TCHAR*>(*Session));
    return CredWriteW(&Credential, 0) != 0;
}

bool Clear()
{
    return CredDeleteW(*Target(), CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
}
}
#include "Windows/HideWindowsPlatformTypes.h"
#else
namespace ChassisNotes::Credentials
{
FResponse Exchange(const FString&, const FString&, const UE::Tasks::FCancellationToken*) { return {}; }
FString Read() { return {}; }
bool Write(const FString&) { return false; }
bool Clear() { return true; }
}
#endif
