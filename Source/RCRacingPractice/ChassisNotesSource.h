#pragma once

#include "CoreMinimal.h"
#include "ChassisNotesSource.generated.h"

// No HTTP headers or credentials. Keep the original setup response intact,
// including sections, notes, source metadata, rawValues and unmappedValues.
USTRUCT()
struct FChassisNotesSource
{
    GENERATED_BODY()

    UPROPERTY() FString Origin;
    UPROPERTY() FString CarId;
    UPROPERTY() FString CarName;
    UPROPERTY() FString Model;
    UPROPERTY() FString SetupId;
    UPROPERTY() FString SetupName;
    UPROPERTY() int32 Version = 0;
    UPROPERTY() int32 CurrentSetupVersion = 0;
    UPROPERTY() FString Track;
    UPROPERTY() FString Surface;
    UPROPERTY() FString Link;
    UPROPERTY() FString Snapshot;

    bool IsSet() const { return !SetupId.IsEmpty() && !Snapshot.IsEmpty() && Version > 0; }
    FString Label() const
    {
        return FString::Printf(TEXT("%s · %s · v%d"), *CarName, *SetupName, Version);
    }
    void Record(TMap<FString, FString>& Values) const
    {
        if (!IsSet()) return;
        Values.Add(TEXT("ChassisNotes"), Label());
        Values.Add(TEXT("ChassisNotes origin"), Origin);
        Values.Add(TEXT("ChassisNotes car ID"), CarId);
        Values.Add(TEXT("ChassisNotes setup ID"), SetupId);
        Values.Add(TEXT("ChassisNotes version"), FString::FromInt(Version));
        if (!Link.IsEmpty()) Values.Add(TEXT("ChassisNotes link"), Link);
        if (!Track.IsEmpty()) Values.Add(TEXT("ChassisNotes track"), Track);
        if (!Surface.IsEmpty()) Values.Add(TEXT("ChassisNotes surface"), Surface);
    }
};
