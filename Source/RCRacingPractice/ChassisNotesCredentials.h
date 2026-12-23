#pragma once

#include "CoreMinimal.h"
#include "Tasks/Task.h"

namespace ChassisNotes::Credentials
{
inline constexpr TCHAR SignOutPath[] = TEXT("/api/auth/sign-out");

struct FResponse
{
    int32 Status = 0;
    FString Cookie, Body;
    bool InvalidToken = false;
};

FResponse Exchange(const FString& Path, const FString& Cookie, const UE::Tasks::FCancellationToken* Cancel = nullptr);
FString Read();
bool Write(const FString& Session);
bool Clear();
}
