#pragma once

#include "JumpGeometry.h"
#include "PracticeTiming.h"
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

struct FCarpetSnapshot
{
    FCarpetSketch Sketch;
    TArray<FCarpetBarrier> Barriers;
    FString FittedEdges;
    int32 LeftCount = 0;
    TArray<FCarpetJump> Jumps;
};

struct FCarpetHistory
{
    TArray<FCarpetSnapshot> Past, Future;
};

struct FRailPreview
{
    TArray<FCarpetBarrier> Rails;
    int32 LeftCount = 0;
    CarpetRail::FValidation Validation;
    FCarpetLayout Candidate;
    FJumpValidation JumpCheck;
    FCarpetHistory History;
    int32 ConflictIndex = INDEX_NONE;
    FVector2D SavedPan = FVector2D::ZeroVector;
    double SavedZoom = 1;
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
    UFUNCTION(BlueprintCallable, Category="Layout") void LoadDoublePractice();
    UFUNCTION(BlueprintCallable, Category="Layout") int32 PlaceJump(ECarpetJumpType Type, FVector2D Position, bool bRight = true);
    UFUNCTION(BlueprintCallable, Category="Layout") int32 DuplicateJump(int32 Index, FVector2D Position);
    UFUNCTION(BlueprintCallable, Category="Layout") void SetJumpPosition(int32 Index, FVector2D Position);
    UFUNCTION(BlueprintCallable, Category="Layout") void SetJumpYaw(int32 Index, double Angle);
    UFUNCTION(BlueprintCallable, Category="Layout") void ToggleAttachment(int32 Index);
    UFUNCTION(BlueprintCallable, Category="Layout") void DeleteJump(int32 Index);
    UFUNCTION(BlueprintCallable, Category="Layout") bool OpenJumpProfile(int32 Index);
    UFUNCTION(BlueprintCallable, Category="Layout") void CancelJumpProfile();
    UFUNCTION(BlueprintPure, Category="Layout") int32 JumpCount() const { return Layout.Jumps.Num(); }
    UFUNCTION(BlueprintPure, Category="Layout") ECarpetJumpType GetJumpType(int32 Index) const;
    UFUNCTION(BlueprintPure, Category="Layout") FTransform GetJumpPose(int32 Index, bool bApproach = false) const;
    UFUNCTION(BlueprintPure, Category="Layout") FDropOffProfile GetDropOffProfile(int32 Index) const;
    UFUNCTION(BlueprintCallable, Category="Layout") bool SetDropOffProfile(int32 Index, const FDropOffProfile& Profile);
    UFUNCTION(BlueprintPure, Category="Layout") FCornerTabletopProfile GetCornerTabletopProfile(int32 Index) const;
    UFUNCTION(BlueprintCallable, Category="Layout") bool SetCornerTabletopProfile(int32 Index, const FCornerTabletopProfile& Profile);
    UFUNCTION(BlueprintPure, Category="Layout") FJumpProfile GetJumpProfile(int32 Index) const;
    UFUNCTION(BlueprintCallable, Category="Layout") bool SetJumpProfile(int32 Index, const FJumpProfile& Profile, double Width);
    UFUNCTION(BlueprintCallable, Category="Layout") bool TestJump(int32 Index);
    UFUNCTION(BlueprintCallable, Category="Layout") void RetryJump();
    UFUNCTION(BlueprintPure, Category="Setup") FString LandingReport() const { return LandingSummary; }
    UFUNCTION(BlueprintCallable, Category="Practice") void MarkSection(FVector2D Position, double Yaw);
    UFUNCTION(BlueprintCallable, Category="Practice") bool TestSection();
    UFUNCTION(BlueprintCallable, Category="Practice") bool Marshal();
    UFUNCTION(BlueprintCallable, Category="Practice") bool SetMarshalDelay(double Seconds);
    UFUNCTION(BlueprintPure, Category="Practice") double MarshalDelay() const { return Delay; }
    UFUNCTION(BlueprintPure, Category="Practice") bool IsMarshalling() const { return RecoveryPose.IsSet(); }
    UFUNCTION(BlueprintCallable, Category="Layout") void SetApproach(int32 Index, FVector2D Position, double Yaw);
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
    UFUNCTION(BlueprintCallable, Category="Layout") bool EditBarrier(int32 Index, int32 Kind, FVector2D Position, double Yaw, bool bMirror);
    UFUNCTION(BlueprintCallable, Category="Layout") void DeleteBarrier(int32 Index);
    UFUNCTION(BlueprintCallable, Category="Layout") void PreviewRails();
    UFUNCTION(BlueprintCallable, Category="Layout") void ConnectRails();
    UFUNCTION(BlueprintCallable, Category="Layout") void CancelPreview();
    UFUNCTION(BlueprintPure, Category="Layout") bool CanApplyRails() const;
    UFUNCTION(BlueprintPure, Category="Layout") bool CanDrive() const;
    UFUNCTION(BlueprintCallable, Category="Layout") void ApplyRails();
    UFUNCTION(BlueprintCallable, Category="Setup") bool OpenBoard();
    UFUNCTION(BlueprintCallable, Category="Setup") bool CloseBoard(bool bDrive);
    UFUNCTION(BlueprintCallable, Category="Setup") bool ChangeBoard(int32 Axle,int32 Side,int32 Field,double Value,bool bRelative);
    UFUNCTION(BlueprintPure, Category="Setup") TArray<double> BoardReadings() const;
    UFUNCTION(BlueprintCallable, Category="Setup") void BoardView(int32 View,bool bShell);
    UFUNCTION(BlueprintCallable, Category="Setup") bool ChangePower(const FString& Name,const FString& Value);
    UFUNCTION(BlueprintCallable, Category="Setup") bool PreviewGeometry(bool bIsland);
    UFUNCTION(BlueprintCallable, Category="Setup") bool MatchIslandAlignment();
    UFUNCTION(BlueprintCallable, Category="Setup") bool PackageSet(int32 Page,int32 Index,bool bSave);
    UFUNCTION(BlueprintCallable, Category="Setup") bool TireSet(int32 Index, bool bSave);
    UFUNCTION(BlueprintPure, Category="Setup") FString PowerValue(const FString& Name) const;
    UFUNCTION(BlueprintCallable, Category="Setup") bool PowertrainTest(int32 Mode);
    UFUNCTION(BlueprintPure, Category="Setup") FString PowerComparison() const;
    UFUNCTION(BlueprintCallable, Category="Layout") bool Drive();
    UFUNCTION(BlueprintCallable, Category="Timing") bool PlaceTimingLoop(FVector2D Position, bool bReverse);
    UFUNCTION(BlueprintCallable, Category="Timing") void DeleteTimingLoop();
    UFUNCTION(BlueprintCallable, Category="Timing") int32 PlaceSectorLine(FVector2D Position);
    UFUNCTION(BlueprintCallable, Category="Timing") bool DeleteSectorLine(int32 Index);
    UFUNCTION(BlueprintPure, Category="Timing") int32 SectorLineCount() const { return Layout.Sketch.SectorKeys.Num(); }
    UFUNCTION(BlueprintCallable, Category="Timing") bool SetLapRange(double Minimum, double Maximum);
    UFUNCTION(BlueprintPure, Category="Timing") bool HasTimingLoop() const { return TimingLoop.IsSet(); }
    UFUNCTION(BlueprintPure, Category="Timing") FString PracticeStatus() const;
    UFUNCTION(BlueprintPure, Category="Timing") FString LastRunSlot() const { return SavedRun; }
    UFUNCTION(BlueprintPure, Category="Timing") FString RunSummary() const { return Summary; }
    UFUNCTION(BlueprintCallable, Category="Layout") void ReturnToEditor();

private:
    friend class SCarpetOverlay;
    friend class SB74Board;
    enum class EBoardExit { Cancel, Save, SaveAndDrive, Test };
    bool FinishBoard(EBoardExit Action);
    TSharedPtr<class SB74Board> Board;
    UPROPERTY() TObjectPtr<class ULevelStreamingDynamic> Straight;
    UPROPERTY() TObjectPtr<class UB74Comparison> Comparison;
    void LoadComparison();
    void RecordPass();
    void UnloadStraight();
    void UpdatePass();
    void ShowComparison();
    bool StartReady() const;
    void RemoveBoard();
    void OpenDrivingBoard() { OpenBoard(); }
    friend class FCarpetInteractionTest;
    friend class FCarpetBarrierTest;
    friend class FCarpetJumpTest;
    friend class FJumpEditorTest;
    friend struct FB74RaceTrials;
    FString LandingSummary,LastJump;
    TArray<double> LastLanding;
    TMap<FString,FString> LastHardware;
    void CompareLanding();
    void RecordDrive();
    void RebuildJumps();
    int32 AddJump(FVector2D Position, int32 Copy = INDEX_NONE, ECarpetJumpType Type = ECarpetJumpType::Double, bool bRight = true);
    void MoveJump(int32 Index, FVector2D Position, bool bBegin);
    void AimApproach(int32 Index, double Yaw);
    void UpdateTiming();
    bool EditTimingLine(FVector2D Position, TFunctionRef<void(FCarpetSketch&, double)> Edit, bool bBegin = true);
    bool MoveSectorLine(int32 Index, FVector2D Position, bool bBegin);
    void ReverseTimingLoop();
    bool EndRun();
    TOptional<FTimingLoop> TimingLoop;
    UPROPERTY() TObjectPtr<UPracticeRun> ActiveRun;
    FPracticeClock Clock;
    double WorldStart = 0;
    TOptional<double> PhysicsStart;
    FString Summary, SavedRun;
    FJumpValidation PrepareProfile(int32 Index, FCarpetJump& Draft) const;
    bool ApplyProfile(int32 Index, FCarpetJump Draft);
    bool BeginDrive(const FCarpetSketch& Pose);
    bool SpawnBuggy(const FCarpetSketch& Pose);
    void PossessBuggy();
    int32 Practice = INDEX_NONE;
    static constexpr int32 SectionPractice = -2;
    double Delay = 3;
    double ReleaseTime = 0;
    TOptional<FCarpetSketch> RecoveryPose;
    FString RecoveryNotice;
    FCarpetSketch SectionPose() const;
    bool RestartAt(const FCarpetSketch& Pose);
    void UpdateRecovery();
    FJumpValidation JumpCheck;
    TArray<FCarpetJump> BuiltJumps;
    UPROPERTY() TObjectPtr<UProceduralMeshComponent> Ramps;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> JumpTape;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> RedFaces;
    UPROPERTY() TObjectPtr<UProceduralMeshComponent> WallRides;
    void Install(FCarpetLayout NewLayout, bool bUnsaved);
    void BeginEdit();
    void Rebuild();
    void RebuildBarriers(bool bSurfaceChanged = false);
    FString EdgeSignature() const;
    void UpdateEdgeSignature();
    FString EdgeFingerprint;
    TOptional<FRailPreview> Preview;
    CarpetRail::FDriveCheck DriveCheck;
    void AimStart(double Yaw);
    void ChangeBarrier(int32 Index, TOptional<EBarrierKind> Type, TOptional<double> Yaw, bool bMirror);
    void ValidatePreview();
    void NextConflict();
    void FinishPreview();
    void ConnectEdges();
    TArray<FCarpetBarrier>& Pieces() { return Preview ? Preview->Rails : Layout.Barriers; }
    const TArray<FCarpetBarrier>& Pieces() const { return Preview ? Preview->Rails : Layout.Barriers; }
    int32 InsertRail(const FCarpetBarrier& Piece);
    void MoveBarrier(int32 Index, FVector2D Position, bool bBeginDrag);
    void BarrierChanged();
    FCarpetHistory& History() { return Preview ? Preview->History : LayoutHistory; }
    FCarpetSnapshot Snapshot() const;
    void Restore(bool bUndo);
    TOptional<double> RailClearance(FVector2D Position) const;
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
    void FitView()
    {
        Pan = FVector2D(Layout.bNorCalWallRides ? -Layout.Lane * .5 : 0., 0);
        Zoom = 1;
    }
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
    FCarpetHistory LayoutHistory;
    FVector2D Pan = FVector2D::ZeroVector;
    FVector2D ViewOffset = FVector2D::ZeroVector;
    FVector2D ViewCenter() const { return Pan + ViewOffset; }
    double Zoom = 1;
    double ViewWidth = 1;
    bool bDirty = false;
    FString Notice;
};
