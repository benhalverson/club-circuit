#pragma once

#include "CoreMinimal.h"
#if __has_include("B74Board.h")
#include "B74Board.h"
#else
inline FString B74SetupIdentity() { return TEXT("B74.2 / Nor-Cal factory"); }
#endif
