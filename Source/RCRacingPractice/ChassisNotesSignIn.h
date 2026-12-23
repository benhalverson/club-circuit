#pragma once

#include "CoreMinimal.h"
#include "ChassisNotesSignIn.generated.h"

// Only bound to the local sign-in page. The browser reports the submitted
// address once rc-mech accepts the request. No credentials cross this binding.
UCLASS(Transient)
class UChassisNotesSignIn final : public UObject
{
    GENERATED_BODY()
public:
    DECLARE_DELEGATE_OneParam(FOnSent, const FString&);
    FOnSent OnSent;

    UFUNCTION()
    void MagicLinkSent(const FString& Email)
    {
        OnSent.ExecuteIfBound(Email);
    }
};
