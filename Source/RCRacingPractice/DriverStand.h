#pragma once

#include "Camera/CameraActor.h"
#include "GameFramework/SaveGame.h"
#include "DriverStand.generated.h"

class UEnhancedInputLocalPlayerSubsystem;
class UInputAction;
class UInputMappingContext;
class SStandOverlay;

USTRUCT(BlueprintType)
struct FStandSettings
{
    GENERATED_BODY()

    // Centimeters right and forward of the level-authored stand.
    UPROPERTY(EditAnywhere, BlueprintReadOnly) FVector2D Offset = FVector2D::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="50", ClampMax="400")) float EyeHeight = 170;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="35", ClampMax="105")) float HorizontalFOV = 65;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.05", ClampMax="0.9")) float RegionWidth = .35f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.05", ClampMax="0.9")) float RegionHeight = .25f;
};

UCLASS()
class UStandSaveGame : public USaveGame
{
    GENERATED_BODY()
public:
    UPROPERTY() TMap<FString, FStandSettings> Levels;
};

// Place at floor height. Its authored yaw defines the adjustment axes and its
// pitch and yaw define the starting view.
UCLASS(Blueprintable)
class ADriverStand : public ACameraActor
{
    GENERATED_BODY()
public:
    ADriverStand();
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

    // A runtime layout owns its framing. Authored maps retain the per-map slot.
    bool bJumpPractice=false;
    TFunction<bool(const FStandSettings&)> StoreLayoutSettings;

    UPROPERTY(EditAnywhere, Category="Stand") FStandSettings Defaults;
    UPROPERTY(EditAnywhere, Category="Stand", meta=(ClampMin="0")) FVector2D TravelHalfExtent = FVector2D(300, 90);
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category="Stand") FStandSettings Settings;

private:
    friend class SStandOverlay;
    friend class ACarpetEditor;
    void AttachPlayer(APlayerController* Player);
    void ReserveViewShortcuts(bool bReserve);
    void ChangePawn(APawn* Pawn);
    void Track(const FVector& Chassis, float DeltaSeconds);
    void ToggleView();
    void ToggleReverse();
    void ToggleSettings();
    void ApplyPosition();
    void ResetSettings();
    void SaveSettings();
    void AdjustPosition(float DeltaSeconds);
    UEnhancedInputLocalPlayerSubsystem* InputSystem() const;

    TWeakObjectPtr<APlayerController> Controller;
    TWeakObjectPtr<APawn> TrackedPawn;
    TWeakObjectPtr<class UBuggyDrive> DriveControls;
    TWeakObjectPtr<class USkeletalMeshComponent> ChassisMesh;
    TWeakObjectPtr<class UTextRenderComponent> ChaseLabel;
    UPROPERTY(Transient) TObjectPtr<UStandSaveGame> Save;
    UPROPERTY(Transient) TObjectPtr<UInputMappingContext> Shortcuts;
    UPROPERTY(Transient) TObjectPtr<UInputMappingContext> AdjustmentKeys;
    TSharedPtr<SStandOverlay> Overlay;
    FText SetupLabel;
    FString LevelKey;
    FTransform Floor;
    bool bStandView = true;
    bool bEditing = false;
    bool bDirty = false;
    bool bMoving = false;
    bool bPreviousCursor = false;
    bool bPreviousAutoCamera = true;
    bool bLabelWasVisible = false;
    bool bDisabledWireframeShortcut=false;
    bool bDisabledUnlitShortcut = false;
    bool bDisabledPageUpShortcut = false;
    bool bDisabledPageDownShortcut = false;
    bool bDisabledLitShortcut = false;
    bool bDisabledDetailLightingShortcut = false;
};
