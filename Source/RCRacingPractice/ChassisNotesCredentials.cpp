#include "ChassisNotesCredentials.h"
#include "ChassisNotes.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <wincred.h>

namespace ChassisNotes::Credentials
{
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
FString Read() { return {}; }
bool Write(const FString&) { return false; }
bool Clear() { return true; }
}
#endif
