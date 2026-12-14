#pragma once

#include "Components/ActorComponent.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "B74Presentation.generated.h"

class ACameraActor;
class UEnhancedInputComponent;
class UInputMappingContext;
class USkeletalMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;
enum class EVisibilityBasedAnimTickOption : uint8;

// Possession is shared by the authored track and the layout editor. Neither
// the vehicle blueprint nor any physics assets need to own presentation logic.
UCLASS()
class UB74PresentationSubsystem final : public ULocalPlayerSubsystem
{
    GENERATED_BODY()
public:
    virtual void PlayerControllerChanged(APlayerController* NewController) override;
    virtual void Deinitialize() override;

private:
    UFUNCTION() void OnPawnChanged(APawn* Previous, APawn* Current);
    TWeakObjectPtr<APlayerController> Controller;
    TWeakObjectPtr<class UB74PresentationComponent> Active;
};

UCLASS(BlueprintType)
class UB74PresentationComponent final : public UActorComponent
{
    GENERATED_BODY()
public:
    UB74PresentationComponent();
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* Tick) override;

    UFUNCTION(BlueprintCallable, Category="B74") void ToggleInspection();
    UFUNCTION(BlueprintCallable, Category="B74") void ToggleShell();
    UFUNCTION(BlueprintCallable, Category="B74") void ToggleAero();
    UFUNCTION(BlueprintCallable, Category="B74") void Orbit(float YawDelta, float PitchDelta, float ZoomSteps);

    UPROPERTY(BlueprintReadOnly, Transient, Category="B74") bool bInspecting = false;
    UPROPERTY(BlueprintReadOnly, Transient, Category="B74") bool bCustomAero = true;
    UPROPERTY(BlueprintReadOnly, Transient, Category="B74") bool bShellOn = true;

private:
    friend class UB74PresentationSubsystem;
    struct FCorner
    {
        FName Socket;
        UStaticMeshComponent *Wheel, *Arm, *Hub, *Link, *Shaft, *Spring, *Shock, *Rod, *Tie;
        void Update(const FTransform& WheelPose, bool bFront, double Side) const;
    };

    void UpdateRig();
    void FitBodywork();
    void ExitInspection();
    void ZoomIn() { Orbit(0, 0, 1); }
    void ZoomOut() { Orbit(0, 0, -1); }

    UPROPERTY() TMap<FName, TSoftObjectPtr<UStaticMesh>> Catalog;
    UPROPERTY(Transient) TMap<FName, TObjectPtr<UStaticMeshComponent>> Parts;
    UPROPERTY(Transient) TObjectPtr<UEnhancedInputComponent> Controls;
    UPROPERTY(Transient) TObjectPtr<UInputMappingContext> Keys;
    TStaticArray<FCorner, 4> Corners{};
    TWeakObjectPtr<USkeletalMeshComponent> Source;
    TWeakObjectPtr<class UChaosWheeledVehicleMovementComponent> Movement;
    TWeakObjectPtr<APlayerController> Player;
    TWeakObjectPtr<AActor> PreviousView;
    TWeakObjectPtr<ACameraActor> Camera;
    TSharedPtr<SWidget> Overlay;
    EVisibilityBasedAnimTickOption PreviousAnimationTick{};
    bool bSourceHidden = false;
    bool bSourceShadow = false;
    bool bPreviousMoveableCamera = false;
    float Azimuth = -50;
    float Elevation = 23;
    float Distance = 79;
};
