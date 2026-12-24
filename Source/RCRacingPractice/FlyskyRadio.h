#pragma once

#include "CoreMinimal.h"
#include "FlyskyInput.h"

class APlayerController;
class UGameViewportClient;

struct FFlyskySample
{
    bool bOverride=false;
    Flysky::Command Controls;
    Flysky::Recovery Action=Flysky::Recovery::None;
};

struct FFlyskyPanelText
{
    FString Readings;
    FString Prompt;
    FString Status;
};

class FFlyskyRadio
{
public:
    virtual ~FFlyskyRadio() = default;
    virtual FFlyskySample Tick(APlayerController* Player,float Dt,bool LocalIdle,bool Covered)=0;
    virtual FString Status() const=0;
    virtual bool PanelOpen() const=0;
    virtual FFlyskyPanelText PanelText() const=0;
    static TSharedPtr<FFlyskyRadio> Create(UGameViewportClient* Viewport);
};
