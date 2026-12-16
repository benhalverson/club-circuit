#pragma once
#include "GameFramework/SaveGame.h"
#include "B74Pass.h"
#include "B74Comparison.generated.h"

USTRUCT()
struct FB74Result
{
    GENERATED_BODY()
    UPROPERTY() TMap<FString,FString> Settings;
    UPROPERTY() TArray<double> Metrics;
    UPROPERTY() TArray<double> Drive;
    UPROPERTY() double Ratio=0;
    UPROPERTY() FString Controller;
    UPROPERTY() bool ControllerChanged=false;
    UPROPERTY() int32 Mode=0;
    UPROPERTY() int32 State=0;
    bool Valid() const { return Metrics.Num()==B74::MetricCount && Mode>=0 && Mode<=2; }
};

UCLASS()
class UB74Comparison : public USaveGame
{
    GENERATED_BODY()
public:
    UPROPERTY() FB74Result Previous;
    UPROPERTY() FB74Result Current;
    UPROPERTY() FB74Result LastCorner;
    UPROPERTY() FB74Result Corner;
    FString DriveReport() const;
    static FString Slot();
    bool Store();
    bool Clear();
    FString Report() const;
    TArray<TArray<FString>> Rows() const;
    FString Notes() const;
};
