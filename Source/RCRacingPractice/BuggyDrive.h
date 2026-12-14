#pragma once

#include "Components/ActorComponent.h"
#include "ChaosVehicleMovementComponent.h"
#include "BuggyDrive.generated.h"

class UEnhancedInputLocalPlayerSubsystem;
class UInputMappingContext;

// Contact and rigid-body state at the start of one vehicle physics step.
USTRUCT(BlueprintType)
struct FJumpStep
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="Jump") double Time = 0;
    UPROPERTY(BlueprintReadOnly, Category="Jump") FVector Position = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly, Category="Jump") double Speed = 0;
    UPROPERTY(BlueprintReadOnly, Category="Jump") double Pitch = 0;
    UPROPERTY(BlueprintReadOnly, Category="Jump") double PitchRate = 0;
    UPROPERTY(BlueprintReadOnly, Category="Jump") TArray<float> Omega;
    UPROPERTY(BlueprintReadOnly, Category="Jump") int32 Contacts = 0;
    UPROPERTY(BlueprintReadOnly, Category="Jump") float Throttle = 0;
    UPROPERTY(BlueprintReadOnly, Category="Jump") float Brake = 0;
    UPROPERTY(BlueprintReadOnly, Category="Steering") float Steering = 0;
    UPROPERTY(BlueprintReadOnly, Category="Jump") FVector Impact = FVector::ZeroVector;
};

struct FJumpRecorder;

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
    UFUNCTION(BlueprintCallable, Category="Jump") TArray<FJumpStep> ConsumeJumpSteps();
    // X = D minus A, Y = left stick X, before any input modifiers.
    UFUNCTION(BlueprintPure, Category="Steering") FVector2D GetRawSteering() const;

private:
    UPROPERTY(Transient) TObjectPtr<UChaosVehicleMovementComponent> Movement;
    UPROPERTY(Transient) TObjectPtr<UInputMappingContext> ReverseKeys;
    UPROPERTY() TObjectPtr<class UInputAction> Throttle;
    UPROPERTY() TObjectPtr<class UInputAction> Brake;
    TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem> ActiveInput;
    FDelegateHandle PhysicsCreated;
    TSharedPtr<FJumpRecorder, ESPMode::ThreadSafe> Recorder;
    FVehicleInputRateConfig DefaultSteering;
    void SetSteeringAwake(bool bAwake);
    float PreviousSteering = 0.f;
    float SteeringAwakeTime = 0.f;
    bool bHoldingAwake = false;
    bool bReverse = false;
};
