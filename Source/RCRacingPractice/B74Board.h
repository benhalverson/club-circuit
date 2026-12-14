#pragma once
#include "GameFramework/SaveGame.h"
#include "B74Settlement.h"
#include "B74Board.generated.h"

UCLASS()
class UB74BoardSave : public USaveGame
{
    GENERATED_BODY()
public:
    // UE omits values equal to the class default. Original saves have
    // no version tag, so keep their read default stable across upgrades.
    UPROPERTY() int32 Version=1;
    UPROPERTY() TArray<int32> Holes;
    UPROPERTY() TArray<int32> Spacers;
    UPROPERTY() FGuid Revision;
    UPROPERTY() TArray<double> Collars;
    UPROPERTY() TArray<double> Links;
    UPROPERTY() double Left=100;
    UPROPERTY() double Right=100;
    UPROPERTY() bool Inner=false;
};

B74::Setup LoadB74Setup(FString* Identity=nullptr);
bool SaveB74Setup(const B74::Setup& Setup);
FString B74SetupIdentity();
