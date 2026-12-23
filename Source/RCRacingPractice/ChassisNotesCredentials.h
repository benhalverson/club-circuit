#pragma once

#include "CoreMinimal.h"

namespace ChassisNotes::Credentials
{
struct FVerification
{
    FString Cookie, Error;
};

FVerification Verify(const FString& Path, const FString& ExpectedEmail);
FString Read();
bool Write(const FString& Session);
bool Clear();
}
