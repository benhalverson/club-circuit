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
// Only this GET carries a secret in its URL. UE 5.9 logs request URLs on
// timeout and follows redirects. Keep the exchange on the worker thread.
FVerification Verify(const FString& Path, const FString& ExpectedEmail)
{
    const FString Base = Origin();
    const bool IsLocal = Base == Local;
    const FVerification Offline{{}, TEXT("Cannot connect to ChassisNotes. Check your connection or use the local board.")};
    HINTERNET Http = WinHttpOpen(TEXT("ClubCircuit"), IsLocal ? WINHTTP_ACCESS_TYPE_NO_PROXY :
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
    if (!Http) return Offline;
    ON_SCOPE_EXIT { WinHttpCloseHandle(Http); };
    WinHttpSetTimeouts(Http, 5000, 5000, 5000, 15000);
    HINTERNET Host = WinHttpConnect(Http, *FGenericPlatformHttp::GetUrlDomain(Base),
        FGenericPlatformHttp::GetUrlPort(Base).Get(INTERNET_DEFAULT_HTTPS_PORT), 0);
    if (!Host) return Offline;
    ON_SCOPE_EXIT { WinHttpCloseHandle(Host); };
    HINTERNET Request = WinHttpOpenRequest(Host, TEXT("GET"), *Path, nullptr, nullptr, nullptr,
        IsLocal ? 0 : WINHTTP_FLAG_SECURE);
    if (!Request) return Offline;
    ON_SCOPE_EXIT { WinHttpCloseHandle(Request); };
    DWORD Disable = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    DWORD Status = 0, Size = sizeof(Status);
    if (!WinHttpSetOption(Request, WINHTTP_OPTION_DISABLE_FEATURE, &Disable, sizeof(Disable)) ||
        !WinHttpSendRequest(Request, TEXT("Accept: application/json\r\n"), -1L, nullptr, 0, 0, 0) ||
        !WinHttpReceiveResponse(Request, nullptr) ||
        !WinHttpQueryHeaders(Request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            nullptr, &Status, &Size, nullptr)) return Offline;

    TCHAR Header[4096];
    Size = sizeof(Header);
    if (IsLocal && Status == 302 && WinHttpQueryHeaders(Request, WINHTTP_QUERY_LOCATION, nullptr, Header, &Size, nullptr)
        && Base + TEXT("/?error=INVALID_TOKEN") == Header)
        return {{}, TEXT("No active sign-in request. Check your email address and try again.")};
    if (Status == 429) return {{}, TEXT("Too many requests. Wait a moment and try again.")};
    if (Status >= 500) return {{}, TEXT("ChassisNotes is temporarily unavailable. Try again later.")};

    FString Cookie;
    DWORD Index = 0;
    Size = sizeof(Header);
    while (WinHttpQueryHeaders(Request, WINHTTP_QUERY_SET_COOKIE, nullptr, Header, &Size, &Index))
    {
        Cookie = SessionCookie(Header);
        if (!Cookie.IsEmpty()) break;
        Size = sizeof(Header);
    }
    if (Status == 200 && !Cookie.IsEmpty())
    {
        if (!IsLocal) return {MoveTemp(Cookie), {}};
        // rc-mech reuses the same local token for every address.
        TArray<uint8> Body;
        uint8 Chunk[4096];
        DWORD Read = 0;
        while (Body.Num() <= 64 * 1024 && WinHttpReadData(Request, Chunk, sizeof(Chunk), &Read))
        {
            if (!Read)
            {
                if (VerifiedEmailMatches(FString(FUtf8StringView(reinterpret_cast<const UTF8CHAR*>(Body.GetData()),
                    Body.Num())), ExpectedEmail)) return {MoveTemp(Cookie), {}};
                break;
            }
            Body.Append(Chunk, Read);
        }
    }
    return {MoveTemp(Cookie), IsLocal ? TEXT("Could not sign in locally. Check your ChassisNotes email and try again.")
                                     : TEXT("This link has expired or was already used. Request another link.")};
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
FVerification Verify(const FString&, const FString&) { return {{}, TEXT("ChassisNotes sign-in requires Windows.")}; }
FString Read() { return {}; }
bool Write(const FString&) { return false; }
bool Clear() { return true; }
}
#endif
