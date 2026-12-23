#pragma once

#include "ChassisNotes.h"
#include "Tasks/Task.h"

namespace ChassisNotes
{
// One outstanding operation per picker. Auth responses and cookies never
// reach Slate, the setup mapper, or a save game.
class FClient : public TSharedFromThis<FClient>
{
public:
    using FComplete = TFunction<void(FString Error, FString Body)>;
    FClient();
    ~FClient();
    bool SignedIn() const { return !Session.IsEmpty(); }
    bool Busy() const { return Pending.IsValid(); }
    const FString& StorageNotice() const { return Notice; }

    void SignInLocal(const FString& SubmittedEmail, FComplete Complete);
    void VerifyToken(const FString& Token, FComplete Complete);
    void Cars(FComplete Complete);
    void Setups(const FCar& Car, FComplete Complete);
    void Setup(const FCar& Car, const FSelection& Choice, FComplete Complete);
    void SignOut(FComplete Complete);
    void Cancel();

private:
    enum class ERequest { Read, Verify, SignOut };
    void Send(ERequest Kind, FString Path, FComplete Complete, FString ExpectedEmail = {});
    void Remember(FString Cookie);
    void Forget();
    FString Session, Notice;
    TSharedPtr<UE::Tasks::FCancellationToken> Pending;
};
}
