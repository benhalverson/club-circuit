#pragma once

#include "CoreMinimal.h"
#include "FlyskyInput.h"

class APlayerController;
class UGameViewportClient;

struct FFlyskySample
{
    bool bOverride=false;
    Flysky::Command Controls;
};

class FFlyskyRadio
{
public:
    virtual ~FFlyskyRadio() = default;
    virtual FFlyskySample Tick(APlayerController* Player,float Dt)=0;
    static TSharedPtr<FFlyskyRadio> Create(UGameViewportClient* Viewport);
};
