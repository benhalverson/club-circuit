#pragma once

#include "Components/ActorComponent.h"
#include "ChaosVehicleMovementComponent.h"
#include "BuggyDrive.generated.h"

class UEnhancedInputLocalPlayerSubsystem;
class UInputMappingContext;

// Single-speed B74.2. Direction changes are explicit, independent of wheel speed.
UCLASS(ClassGroup=(Vehicle), meta=(BlueprintSpawnableComponent))
class UBuggyDrive : public UActorComponent
{
    GENERATED_BODY()
public:
    UBuggyDrive();
    virtual void BeginPlay() override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    void ToggleReverse(UEnhancedInputLocalPlayerSubsystem* Input);
    bool IsReversing() const { return bReverse; }

private:
    UPROPERTY(Transient) TObjectPtr<UChaosVehicleMovementComponent> Movement;
    UPROPERTY(Transient) TObjectPtr<UInputMappingContext> ReverseKeys;
    UPROPERTY() TObjectPtr<class UInputAction> Throttle;
    UPROPERTY() TObjectPtr<class UInputAction> Brake;
    TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem> ActiveInput;
    FVehicleInputRateConfig DefaultSteering;
    float KeyboardReturnTime = 0.f;
    bool bReverse = false;
};
