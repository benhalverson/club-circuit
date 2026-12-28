#pragma once

#include "ChassisNotes.h"
#include "ChassisNotesBridge.h"
#include "UObject/StrongObjectPtr.h"

class SWebBrowserView;

namespace ChassisNotes
{
bool TrustedPage(const FString& Url);

// The page owns its session. Only garage records and request status cross into Slate.
class FClient : public TSharedFromThis<FClient>
{
public:
    using FComplete = TFunction<void(FString Error, FString Body)>;
    ~FClient();
    TSharedRef<SWebBrowserView> Open(FComplete OnSession);
    bool SignedIn() const { return Authenticated; }
    bool Busy() const { return !!Pending; }
    void Cars(FComplete Complete);
    void Setups(const FCar& Car, FComplete Complete);
    void Setup(const FCar& Car, const FSelection& Choice, FComplete Complete);
    void SignOut(FComplete Complete);
    void Cancel();

private:
    enum class ERequest { Session, Read, SignOut };
    void Loaded();
    void LoadFailed();
    void LocationChanged(const FText& Url);
    void CheckSession();
    void Send(ERequest Kind, const FString& Path, FComplete Complete);
    void Respond(int32 RequestId, int32 Status, const FString& Body);
    void Finish(FString Error, FString Body = {});

    TSharedPtr<SWebBrowserView> Browser;
    TStrongObjectPtr<UChassisNotesBridge> Bridge;
    FComplete SessionChanged, Pending;
    ERequest Request = ERequest::Session;
    int32 Sequence = 0;
    bool Authenticated = false;
};
}
