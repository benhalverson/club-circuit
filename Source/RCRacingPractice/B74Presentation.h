#pragma once

#include "Components/ActorComponent.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "B74Presentation.generated.h"

namespace B74 { struct Upright; struct Pose; struct SuspensionSetup; struct Power; }
class ACameraActor;
class UEnhancedInputComponent;
class UInputMappingContext;
class USkeletalMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UInstancedStaticMeshComponent;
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

    bool BuildParts(USceneComponent* Parent,FName Socket);
    void PlacePack(const B74::Power& Power);
    void ShowPose(const B74::Pose& Pose,const B74::SuspensionSetup& Settings,bool Shell);

    UFUNCTION(BlueprintCallable, Category="B74") void ToggleInspection();
    UFUNCTION(BlueprintCallable, Category="B74") void ToggleShell();
    UFUNCTION(BlueprintCallable, Category="B74") void ToggleAero();
    UFUNCTION(BlueprintCallable, Category="B74") void Orbit(float YawDelta, float PitchDelta, float ZoomSteps);

    UPROPERTY(BlueprintReadOnly, Transient, Category="B74") bool bInspecting = false;
    UPROPERTY(BlueprintReadOnly, Transient, Category="B74") bool bCustomAero = true;
    UPROPERTY(BlueprintReadOnly, Transient, Category="B74") bool bShellOn = true;
    // Recorder time of the rig actually shown, or -1 without a recorded pose.
    UPROPERTY(BlueprintReadOnly, Transient, Category="B74") double PresentedSampleTime = -1;

private:
    friend class UB74PresentationSubsystem;
    struct FCorner
    {
        FName Socket;
        UStaticMeshComponent *Wheel, *Arm, *Hub, *Link, *Shaft, *Spring, *Shock, *Rod, *Collar, *Tie;
        UStaticMeshComponent *Axle, *Stud, *Nut, *OuterStud, *RackStud, *Plate, *PlateStud, *LinkMount;
        void Update(const FTransform& WheelPose,int Index,const B74::Upright* Solved,const B74::SuspensionSetup& Settings) const;
        void FitStuds(int Index,const B74::Pose& Pose,const B74::SuspensionSetup& Settings,
            UInstancedStaticMeshComponent& Rings,int& Count) const;
    };

    void ToggleSteering();
    void UpdateSetup();
    void UpdateRig();
    void PoseRig(const B74::Pose& Pose,const B74::SuspensionSetup& Settings,bool bSolved);
    TSharedPtr<SWidget> SteeringPanel;
    bool bSetupKeyHeld=false;
    TWeakObjectPtr<class UBuggyDrive> Drive;
    TWeakObjectPtr<ACameraActor> SteeringCamera;
    TWeakObjectPtr<AActor> BeforeSteering;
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
