#pragma once

#include "Components/ActorComponent.h"
#include "ChaosVehicleMovementComponent.h"
#include "B74Steering.h"
#include "B74Pass.h"
#include "B74Landing.h"
#include "ChassisNotesSource.h"
#include "PracticeTiming.h"
#include "FlyskyInput.h"
#include "BuggyDrive.generated.h"

// Signed transfer adds load to the left wheel. All forces are in newtons.
USTRUCT(BlueprintType)
struct FBarStep
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="Suspension") float LeftBeforeN = 0;
    UPROPERTY(BlueprintReadOnly, Category="Suspension") float RightBeforeN = 0;
    UPROPERTY(BlueprintReadOnly, Category="Suspension") float RequestedN = 0;
    UPROPERTY(BlueprintReadOnly, Category="Suspension") float AppliedN = 0;
    UPROPERTY(BlueprintReadOnly, Category="Suspension") bool bLimited = false;
};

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
    UPROPERTY(BlueprintReadOnly, Category="Suspension") double Roll = 0;
    UPROPERTY(BlueprintReadOnly, Category="Suspension") TArray<float> TravelMM;
    UPROPERTY(BlueprintReadOnly, Category="Suspension") TArray<float> LoadN;
    UPROPERTY(BlueprintReadOnly, Category="Suspension") TArray<float> WheelBottomMM;
    UPROPERTY(BlueprintReadOnly, Category="Suspension") TArray<float> EffectiveGrip;
    UPROPERTY(BlueprintReadOnly, Category="Suspension") bool bSuspensionFitted = false;
    UPROPERTY(BlueprintReadOnly, Category="Suspension") FBarStep FrontBar;
    UPROPERTY(BlueprintReadOnly, Category="Suspension") FBarStep RearBar;
    UPROPERTY(BlueprintReadOnly, Category="Suspension") TArray<float> CamberDegrees;
    UPROPERTY(BlueprintReadOnly, Category="Suspension") TArray<float> RollCenterMM;
    UPROPERTY(BlueprintReadOnly, Category="Suspension") double LateralG = 0;
    UPROPERTY(BlueprintReadOnly, Category="Suspension") TArray<float> SlipDegrees;
    UPROPERTY(BlueprintReadOnly, Category="Suspension") double MaxSurfaceSlopeDegrees = 0;
    UPROPERTY(BlueprintReadOnly, Category="Jump") int32 Contacts = 0;
    UPROPERTY(BlueprintReadOnly, Category="Jump") float Throttle = 0;
    UPROPERTY(BlueprintReadOnly, Category="Jump") float Brake = 0;
    UPROPERTY(BlueprintReadOnly, Category="Steering") float Steering = 0;
    UPROPERTY(BlueprintReadOnly, Category="Jump") FVector Impact = FVector::ZeroVector;
#if WITH_EDITOR
    double Yaw = 0, LeftDegrees = 0, RightDegrees = 0;
    double FrontExtent = 0, BackExtent = 0, LeftExtent = 0, RightExtent = 0;
    FVector2D WheelImpacts[4] = {};
    float TriggerThrottle = 0, TriggerBrake = 0;
#endif
};

struct FJumpRecorder;
struct FSteeringBridge;
struct FB74Frame
{
    B74::Pose Pose;
    B74::Setup Setup;
    double Request=0, Target=0, Angle=0;
    bool bStopped=false, bFailed=false, bValid=false;
    double SampleTime=-1;
};

// Single-speed B74.2 with a shared throttle and brake trigger.
UCLASS(ClassGroup=(Vehicle), meta=(BlueprintSpawnableComponent))
class UBuggyDrive : public UActorComponent
{
    GENERATED_BODY()
public:
    UBuggyDrive();
    UFUNCTION(BlueprintPure, Category="Setup") TArray<double> DriveMetrics() const;
    UFUNCTION(BlueprintPure, Category="Setup") TMap<FString,FString> AppliedSetupSnapshot() const;
    B74::Landing LandingResult() const;
    B74::Setup AppliedSetup() const;
    void StartPass(B74::TestMode Mode);
    B74::Pass PassStatus() const;
    FString StartTiming();
    void AdoptControls(UBuggyDrive& Old);
    Flysky::Recovery TakeRecovery();
    bool ControlsReleased() const { return bControlsReleased; }
    void HoldForMarshal() { bMarshalHold=true; }
    bool TimedRun() const;
    TArray<FPracticeSample> TakeTimingSamples();
    FString SourceLabel() const;
    bool RadioPanelOpen() const;
    struct FFlyskyPanelText RadioDisplay() const;
    void SetStandEditing(bool Value) { bStandEditing=Value; }
    UFUNCTION(BlueprintPure, Category="Controls") FString RadioPanel() const;
    UFUNCTION(BlueprintPure, Category="Controls") bool DrivingHelpVisible() const { return bHelp; }
    FB74Frame SteeringFrame() const;
    UFUNCTION(BlueprintCallable, Category="Steering") void SetSteeringSetup(double LeftEPA, double RightEPA, bool bInnerHole);
    UFUNCTION(BlueprintPure, Category="Steering") TArray<double> SteeringTelemetry() const;
    virtual void BeginPlay() override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    UFUNCTION(BlueprintCallable, Category="Jump") TArray<FJumpStep> ConsumeJumpSteps();
    // X = D minus A, Y = left stick X, before any input modifiers.
    UFUNCTION(BlueprintPure, Category="Steering") FVector2D GetRawSteering() const;

private:
#if WITH_EDITOR
    friend struct FB74RaceTrials;
    bool PrepareTrial(const B74::Setup& Setup);
    TOptional<Flysky::Command> TrialInput;
#endif
    UPROPERTY(Transient) TObjectPtr<UChaosVehicleMovementComponent> Movement;
    FDelegateHandle PhysicsCreated;
    TSharedPtr<FJumpRecorder, ESPMode::ThreadSafe> Recorder;
    TSharedPtr<FSteeringBridge, ESPMode::ThreadSafe> Bridge;
    bool bHelp=false;
    bool bStandEditing=false;
    Flysky::Recovery Requested=Flysky::Recovery::None;
    bool bControlsReleased=false, bMarshalHold=false;
    TSet<FKey> HeldKeys;
    bool bRadioDriveObserved=false;
    TSharedPtr<class FFlyskyRadio> Radio;
    FVehicleInputRateConfig DefaultSteering;
    void LoadSteeringSetup();
    FString SetupRevision;
    FChassisNotesSource SetupSource;
    void ApplySettings(double L,double R,bool bInner,bool bSave);
    void SetSteeringAwake(bool bAwake);
    float DigitalRelease = 0.f;
    float PreviousSteering = 0.f;
    float SteeringAwakeTime = 0.f;
    bool bHoldingAwake = false;
};
