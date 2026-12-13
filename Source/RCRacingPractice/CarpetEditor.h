#pragma once

#include "CarpetLayout.h"
#include "GameFramework/GameModeBase.h"
#include "CarpetEditor.generated.h"

class SCarpetOverlay;
class UInstancedStaticMeshComponent;

UCLASS()
class ACarpetGameMode : public AGameModeBase
{
    GENERATED_BODY()
public:
    ACarpetGameMode();
    virtual void BeginPlay() override;
    virtual void HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer) override {}
};

UCLASS()
class ACarpetEditor : public AActor
{
    GENERATED_BODY()
public:
    ACarpetEditor();
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

    const FCarpetGeometry& Samples() const { return Geometry; }
    const FCarpetLayout& Current() const { return Layout; }

    UFUNCTION(BlueprintCallable, Category="Layout") bool NewLayout(const FString& Name, FVector2D RoomFeet, double LaneFeet);
    UFUNCTION(BlueprintCallable, Category="Layout") void LoadDemo();
    UFUNCTION(BlueprintCallable, Category="Layout") void LoadNorCalCCW();
    UFUNCTION(BlueprintCallable, Category="Layout") bool OpenLayout(FGuid Id);
    UFUNCTION(BlueprintCallable, Category="Layout") bool SaveLayout(const FString& CopyName);
    UFUNCTION(BlueprintPure, Category="Layout") FGuid LayoutId() const { return Layout.Id; }
    UFUNCTION(BlueprintCallable, Category="Layout") void AddCenter(FVector2D Position);
    UFUNCTION(BlueprintCallable, Category="Layout") void PlaceStart(FVector2D Position, double Yaw);
    UFUNCTION(BlueprintCallable, Category="Layout") void ToggleLoop();
    UFUNCTION(BlueprintCallable, Category="Layout") void Undo();
    UFUNCTION(BlueprintCallable, Category="Layout") void Redo();
    UFUNCTION(BlueprintCallable, Category="Layout") int32 PlaceBarrier(int32 Kind, FVector2D Position, double Yaw, bool bMirror);
    UFUNCTION(BlueprintCallable, Category="Layout") void PreviewRails();
    UFUNCTION(BlueprintCallable, Category="Layout") void ApplyRails();
    UFUNCTION(BlueprintCallable, Category="Layout") bool Drive();
    UFUNCTION(BlueprintCallable, Category="Layout") void ReturnToEditor();

private:
    friend class SCarpetOverlay;
    friend class FCarpetInteractionTest;
    friend class FCarpetBarrierTest;
    void Install(FCarpetLayout NewLayout, bool bUnsaved);
    void BeginEdit();
    void Rebuild();
    void RebuildBarriers();
    FString EdgeSignature() const;
    void UpdateEdgeSignature();
    FString EdgeFingerprint;
    TSet<int32> PreviewConflicts;
    FString BarrierProblem() const;
    TOptional<double> RailClearance(FVector2D Position) const;
    TArray<FCarpetBarrier> RailPreview;
    bool bRailPreview = false;
    FVector2D BuiltRoom = FVector2D::ZeroVector;
    FString BuiltBarriers;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Walls;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Containment;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Rails;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Dots;
    void MoveHandle(ECarpetPath Path, int32 Index, FVector2D Position);
    void InsertHandle(ECarpetPath Path, double Key, FVector2D Position);
    void DeleteHandle(ECarpetPath Path, int32 Index);
    void SetEditView();
    void UpdateCamera();
    bool StoreStand(const FStandSettings& Settings);
    FString LibrarySlot() const;

    UPROPERTY() TObjectPtr<UStaticMeshComponent> Carpet;
    UPROPERTY() TObjectPtr<UPhysicalMaterial> CarpetGrip;
    UPROPERTY() TObjectPtr<UMaterialInterface> CarpetSurface;
    UPROPERTY() TObjectPtr<UMaterialInterface> StripeSurface;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Paint;
    UPROPERTY() TObjectPtr<USplineComponent> Center;
    UPROPERTY() TObjectPtr<USplineComponent> Left;
    UPROPERTY() TObjectPtr<USplineComponent> Right;
    UPROPERTY() TSubclassOf<APawn> BuggyClass;
    UPROPERTY() TObjectPtr<UInputMappingContext> VehicleInput;
    UPROPERTY() TObjectPtr<UInputMappingContext> Shortcuts;
    UPROPERTY() TObjectPtr<APlayerController> Player;
    UPROPERTY() TObjectPtr<ACameraActor> Overhead;
    UPROPERTY() TObjectPtr<ADriverStand> Stand;
    UPROPERTY() TObjectPtr<APawn> Buggy;
    TSharedPtr<SCarpetOverlay> Overlay;

    FCarpetLayout Layout;
    FCarpetGeometry Geometry;
    TArray<FCarpetLayout> Past, Future;
    FVector2D Pan = FVector2D::ZeroVector;
    double Zoom = 1;
    double ViewWidth = 1;
    bool bDirty = false;
    FString Notice;
};
