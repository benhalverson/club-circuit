#pragma once

#include "CoreMinimal.h"
#include "ChassisNotesBridge.generated.h"

// The page can only answer the current request. It cannot invoke game actions.
UCLASS(Transient)
class UChassisNotesBridge final : public UObject
{
    GENERATED_BODY()
public:
    DECLARE_DELEGATE_ThreeParams(FOnResponse, int32, int32, const FString&);
    FOnResponse OnResponse;

    UFUNCTION()
    void Respond(int32 RequestId, int32 Status, const FString& Body)
    {
        OnResponse.ExecuteIfBound(RequestId, Status, Body);
    }
};
