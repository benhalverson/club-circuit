#pragma once

#include "CoreMinimal.h"

namespace ChassisNotes::Credentials
{
FString Read();
bool Write(const FString& Session);
bool Clear();
}
