#include "BuggyDrive.h"
#include "B74Board.h"
#include "FlyskyRadio.h"
#include "DrivingHelp.h"
#include "B74SetupIdentity.h"
#include "Engine/World.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "Components/PrimitiveComponent.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsProxy/SingleParticlePhysicsProxy.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "UObject/ConstructorHelpers.h"

struct FSteeringBridge
{
    FCriticalSection Lock;
    FFlyskySample Radio;
    bool bTiming = false;
    TArray<FPracticeSample> Samples;
    B74::Setup Settings;
    // Published Chaos output can trail the physics thread by several substeps.
    TStaticArray<FB74Frame,32> Frames{};
    uint32 Head=0;
};

void UBuggyDrive::AdoptControls(UBuggyDrive& Old)
{
    Radio = MoveTemp(Old.Radio);
    bStandEditing = Old.bStandEditing;
    if (Old.Bridge && Bridge)
    {
        B74::Setup Settings;
        {
            FScopeLock Guard(&Old.Bridge->Lock);
            Settings = Old.Bridge->Settings;
        }
        ApplySettings(Settings.leftEPA, Settings.rightEPA, Settings.innerHole, false);
    }
}

Flysky::Recovery UBuggyDrive::TakeRecovery()
{
    const auto Action = Requested;
    Requested = Flysky::Recovery::None;
    return Action;
}

bool UBuggyDrive::TimedRun() const
{
    if (!Bridge) return false;
    FScopeLock Guard(&Bridge->Lock);
    return Bridge->bTiming;
}

FString UBuggyDrive::StartTiming()
{
    if (!Bridge) return {};
    const FString Identity = B74SetupIdentity();
    FScopeLock Guard(&Bridge->Lock);
    Bridge->bTiming = true;
    const auto& S = Bridge->Settings;
    return FString::Printf(TEXT("%s / EPA %.6f %.6f / %s horn hole"), *Identity, S.leftEPA, S.rightEPA,
        S.innerHole ? TEXT("inner") : TEXT("outer"));
}

TArray<FPracticeSample> UBuggyDrive::TakeTimingSamples()
{
    if (!Bridge) return {};
    FScopeLock Guard(&Bridge->Lock);
    return MoveTemp(Bridge->Samples);
}

struct FJumpRecorder
{
    FCriticalSection Lock;
    TArray<FJumpStep> Pending;
};

TArray<FJumpStep> UBuggyDrive::ConsumeJumpSteps()
{
    if (!Recorder) return {};
    FScopeLock Guard(&Recorder->Lock);
    return MoveTemp(Recorder->Pending);
}

namespace
{
    class FBuggySimulation final : public UChaosWheeledVehicleSimulation
    {
    public:
        TSharedPtr<FJumpRecorder, ESPMode::ThreadSafe> Recorder;
        TSharedPtr<FSteeringBridge, ESPMode::ThreadSafe> Bridge;
        B74::Steering SteeringModel;
        FFlyskySample RadioStep;
        double Lateral[4]{};
        FJumpStep InProgress;
        float StepSeconds=0;
        bool bBaseline = false;
        double Clock = 0;

        virtual void UpdateState(float Dt, const FChaosVehicleAsyncInput& Data, Chaos::FRigidBodyHandle_Internal* Handle) override
        {
            UChaosWheeledVehicleSimulation::UpdateState(Dt, Data, Handle);
            if (!Bridge || !Data.Proxy || !Data.Proxy->GetSolverBase()) return;
            FScopeLock Guard(&Bridge->Lock);
            if (Bridge->bTiming)
                Bridge->Samples.Add({Data.Proxy->GetSolverBase()->GetSolverTime(),
                    FVector2D(VehicleState.VehicleWorldTransform.GetLocation()), VehicleState.VehicleWorldVelocity.Size2D()});
        }

        virtual void ProcessSteering(const FControlInputs& Input) override
        {
            if (PVehicle->Wheels.Num()!=4 || !Bridge)
            {
                UChaosWheeledVehicleSimulation::ProcessSteering(Input);
                return;
            }
            B74::Setup Settings;
            {
                FScopeLock Guard(&Bridge->Lock);
                Settings=Bridge->Settings;
            }
            auto& Model=SteeringModel;
            double Trace[4],Travel[4];
            for (int I=0;I<4;++I)
                Trace[I]=FMath::Clamp(10.*PVehicle->GetSuspension(I).GetSuspensionOffset(),-B74::Droop,B74::Bump);
            Model.Step(StepSeconds,RadioStep.bOverride ? RadioStep.Controls.Steering : Input.SteeringInput,Settings,
                Trace[0],Trace[1],RadioStep.bOverride ? B74::Source::Radio : B74::Source::Local,Trace[2],Trace[3]);
            B74::Pose Fitted;
            if (B74::Fit(Fitted,Settings,Model.angle,Model.cal,Trace,Travel))
            {
                Model.pose=Fitted;
                for (int I=0;I<4;++I)
                {
                    auto& Wheel=PVehicle->Wheels[I];
                    if (!Wheel.InContact()) continue;
                    // Replace only the elastic term of the force-based Chaos
                    // spring, keeping its damper and anti-roll bar. N to cN.
                    const auto& Spring=PVehicle->GetSuspension(I);
                    const auto Path=B74::Reaction(I,Settings.suspension,Fitted.Wheel(I));
                    double Delta=100.*(B74::Spring(I,Travel[I],Settings.suspension.corner[I].collar)
                        - B74::WheelRate*(Trace[I]+B74::Droop));
                    // The previous substep's tire force closes the load path
                    // through the wishbones. Unloaded tires cannot pull down.
                    double Normal=FMath::Max(0.,Spring.GetSuspensionForce()+Delta+Lateral[I]*Path.slope);
                    AddForceAtPosition(VehicleState.VehicleUpAxis*(Normal-Spring.GetSuspensionForce()),
                        WheelState.WheelWorldLocation[I]);
                    Wheel.SetWheelLoadForce(Normal);
                }
            }
            else Model.failed=true;
            for (int32 I=0; I<4; ++I)
                PVehicle->Wheels[I].SetSteeringAngle(I<2 ? Model.pose.front[I].yaw : 0.);
            if (Recorder)
            {
                // Publish a complete substep atomically. The game thread
                // may drain Pending between ApplyInput and ProcessSteering.
                auto& Sample=InProgress;
                Sample.Roll=VehicleState.VehicleWorldTransform.Rotator().Roll;
                for (int I=0;I<4;++I)
                {
                    const auto& W=Model.pose.Wheel(I);
                    Sample.TravelMM.Add(W.travel.z);
                    Sample.LoadN.Add(.01*PVehicle->Wheels[I].GetWheelLoadForce());
                    Sample.CamberDegrees.Add((I%2?-1:1)*FMath::Asin(B74::Axle(W).z)/B74::Rad);
                    Sample.RollCenterMM.Add(B74::Reaction(I,Settings.suspension,W).centerHeight);
                }
                FScopeLock SampleLock(&Recorder->Lock);
                if (Recorder->Pending.Num()>=256) Recorder->Pending.Reset();
                Recorder->Pending.Add(MoveTemp(InProgress));
            }
            FScopeLock Guard(&Bridge->Lock);
            Bridge->Frames[Bridge->Head++ % Bridge->Frames.Num()]={Model.pose,Settings,Model.command,Model.target,Model.angle,
                Model.stopped,Model.failed,true};
        }

        virtual void ApplyInput(const FControlInputs& LocalInput, float Dt) override
        {
            // Latch a single radio sample for both drivetrain and steering.
            FControlInputs Input=LocalInput;
            if (Bridge)
            {
                FScopeLock Guard(&Bridge->Lock);
                RadioStep=Bridge->Radio;
            }
            if (RadioStep.bOverride)
            {
                Input.SteeringInput=RadioStep.Controls.Steering;
                Input.ThrottleInput=RadioStep.Controls.Throttle;
                Input.BrakeInput=RadioStep.Controls.Brake;
                Input.HandbrakeInput=0;
            }
            StepSeconds=Dt;
            UChaosWheeledVehicleSimulation::ApplyInput(Input, Dt);
            // UpdateState has already traced every wheel, but no forces or
            // wheel rotation for this step have been integrated yet.
            if (Recorder)
            {
                InProgress=FJumpStep{};
                auto& Step=InProgress;
                Step.Time = Clock;
                Clock += Dt;
                Step.Position = VehicleState.VehicleWorldTransform.GetLocation();
                Step.Speed = VehicleState.VehicleWorldVelocity.Size();
                Step.Pitch = VehicleState.VehicleWorldTransform.Rotator().Pitch;
                Step.PitchRate = -FMath::RadiansToDegrees(VehicleState.VehicleWorldAngularVelocity | VehicleState.VehicleRightAxis);
                Step.Throttle = Input.ThrottleInput;
                Step.Brake = Input.BrakeInput;
                Step.Steering = Input.SteeringInput;
                for (int32 I = 0; I < PVehicle->Wheels.Num(); ++I)
                {
                    const auto& Wheel = PVehicle->Wheels[I];
                    Step.Omega.Add(Wheel.GetAngularVelocity());
                    if (!Wheel.InContact()) continue;
                    if (!Step.Contacts) Step.Impact = WheelState.TraceResult[I].ImpactPoint;
                    Step.Contacts |= 1 << I;
                }
            }
            // Stock Chaos squares throttle before applying the torque curve.
            // Preserve the transmitter curve on the ground as well as in flight.
            if ((RadioStep.bOverride || (!bBaseline && VehicleState.bVehicleInAir)) &&
                PVehicle->Wheels.Num() == 4 && PVehicle->HasEngine())
                PVehicle->GetEngine().SetThrottle(Input.ThrottleInput);
        }

        virtual void ApplyWheelFrictionForces(float Dt) override
        {
            // Shift the friction application point and its tangential velocity
            // together. Keep Chaos suspension traces at the spring anchors.
            if (Bridge && PVehicle->Wheels.Num()==4)
            {
                const auto& BodyPose=VehicleState.VehicleWorldTransform;
                for (int32 I=0;I<4;++I)
                {
                    if (!PVehicle->Wheels[I].InContact()) continue;
                    auto& Hit=WheelState.TraceResult[I];
                    auto Offset=B74::Contact(SteeringModel.pose.Wheel(I))-B74::Suspension(I).center;
                    FVector Shift=BodyPose.TransformVectorNoScale(FVector(Offset.x,Offset.y,0)*.1);
                    Shift=FVector::VectorPlaneProject(Shift,Hit.Normal);
                    Hit.ImpactPoint+=Shift;
                    WheelState.WheelWorldLocation[I]+=Shift;
                    WheelState.LocalWheelVelocity[I]+=BodyPose.InverseTransformVectorNoScale(
                        FVector::CrossProduct(VehicleState.VehicleWorldAngularVelocity,Shift));
                }
            }
            auto& Wheels = PVehicle->Wheels;
            if (bBaseline || Dt <= 0 || Wheels.Num() != 4 || !PVehicle->HasEngine() || !PVehicle->HasTransmission() ||
                Wheels.ContainsByPredicate([](const auto& Wheel) { return Wheel.InContact(); }))
            {
                UChaosWheeledVehicleSimulation::ApplyWheelFrictionForces(Dt);
                if (Wheels.Num()==4)
                    for (int I=0;I<4;++I)
                    {
                        auto& W=Wheels[I];
                        Lateral[I]=W.InContact()?FRotator(0,W.SteeringAngle,0).RotateVector(W.GetForceFromFriction()).Y:0;
                    }
                return;
            }

            // Chaos 5.9 integrates unloaded drive only up to MaxSpinRotation
            // and skips unloaded braking. Keep its zero-load bookkeeping,
            // then replace just that spin increment with the net axle impulse.
            for (auto& Force:Lateral) Force=0;
            float Before[4];
            for (int32 I = 0; I < 4; ++I) Before[I] = Wheels[I].Omega;
            UChaosWheeledVehicleSimulation::ApplyWheelFrictionForces(Dt);

            auto& Gearbox = PVehicle->GetTransmission();
            const float Ratio = FMath::Abs(Gearbox.GetGearRatio(Gearbox.GetCurrentGear()));
            const float Limit = Ratio > UE_SMALL_NUMBER ?
                PVehicle->GetEngine().Setup().MaxRPM * (UE_TWO_PI / 60.f) / Ratio : MAX_flt;
            // Provisional kg cm² per corner, at wheel speed. A 50 g wheel
            // at 3.25 cm (solid disk) plus 0.055 for the coupled drivetrain.
            constexpr float Inertia = .5f * .050f * 3.25f * 3.25f + .055f;
            float DeltaMomentum = 0;
            for (int32 I = 0; I < 4; ++I)
            {
                auto& Wheel = Wheels[I];
                const float Cap = FMath::Max(Limit, FMath::Abs(Before[I]));
                const float Driven = FMath::Clamp(Before[I] + Wheel.GetDriveTorque()*Dt/Inertia, -Cap, Cap);
                const float Braking = FMath::Max(0.f, Wheel.GetBrakeTorque()) * Dt / Inertia;
                const float After = FMath::Sign(Driven) * FMath::Max(0.f, FMath::Abs(Driven) - Braking);
                Wheel.SetAngularPosition(Wheel.AngularPosition + (After - Wheel.Omega)*Dt);
                Wheel.SetAngularVelocity(After);
                DeltaMomentum += (After - Before[I]) * Inertia;
            }
            // The stock B74 has no input-dependent pitch torque. Positive
            // wheel spin is about local +Y, so the chassis reacts about -Y.
            AddTorqueInRadians(VehicleState.VehicleRightAxis * (-DeltaMomentum / Dt));
        }
    };

    // The inherited Blueprint pawn owns a stock native movement subobject.
    // Use its protected member pointer without downcasting the component.
    struct FSimulationAccess : UChaosWheeledVehicleMovementComponent
    {
        static void Install(UChaosVehicleMovementComponent& Component, const TSharedPtr<FJumpRecorder, ESPMode::ThreadSafe>& Recorder,
            const TSharedPtr<FSteeringBridge, ESPMode::ThreadSafe>& Bridge)
        {
            if (Component.GetClass() != UChaosWheeledVehicleMovementComponent::StaticClass()) return;
            auto* Body = Cast<UPrimitiveComponent>(Component.GetOwner()->GetRootComponent());
            if (!Body || !Body->GetBodyInstance()) return;
            FPhysicsCommand::ExecuteWrite(Body->GetBodyInstance()->GetPhysicsActor(), [&](const FPhysicsActorHandle&) {
                auto& Slot = Component.*(&FSimulationAccess::VehicleSimulationPT);
                if (!Slot || !Slot->PVehicle) return;
                // Before the pawn's first simulation, retain the configured
                // engine, transmission, tires, springs and constraint handles.
                auto Replacement = MakeUnique<FBuggySimulation>();
                Replacement->Bridge = Bridge;
                Replacement->Recorder = Recorder;
                Replacement->bBaseline = Recorder.IsValid() && FParse::Param(FCommandLine::Get(), TEXT("JumpBaseline"));
                // The inherited vehicle may request legacy forces at hub
                // height. Apply tire force at the moving ground patch.
                if (Recorder) UE_LOG(LogTemp,Display,TEXT("B74 contact patch, inherited legacy position %d"),
                    int32(Slot->PVehicle->bLegacyWheelFrictionPosition));
                Slot->PVehicle->bLegacyWheelFrictionPosition=false;
                Replacement->Init(Slot->PVehicle);
                Replacement->UpdateConstraintHandles(static_cast<UChaosWheeledVehicleSimulation&>(*Slot).ConstraintHandles);
                Slot = MoveTemp(Replacement);
            });
        }
    };
}

UBuggyDrive::UBuggyDrive()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.TickGroup = TG_PrePhysics;
    static ConstructorHelpers::FObjectFinder<UInputAction> GasAction(TEXT("/Game/VehicleTemplate/Input/Actions/IA_Throttle"));
    static ConstructorHelpers::FObjectFinder<UInputAction> BrakeAction(TEXT("/Game/VehicleTemplate/Input/Actions/IA_Brake"));
    Throttle = GasAction.Object;
    Brake = BrakeAction.Object;
}

void UBuggyDrive::BeginPlay()
{
    Super::BeginPlay();
    Movement = GetOwner()->FindComponentByClass<UChaosVehicleMovementComponent>();
    if (!ensure(Movement && Throttle && Brake)) return;
#if WITH_EDITOR
    if (FParse::Param(FCommandLine::Get(), TEXT("CarpetTest")))
        Recorder = MakeShared<FJumpRecorder, ESPMode::ThreadSafe>();
#endif
    Bridge=MakeShared<FSteeringBridge, ESPMode::ThreadSafe>();
    LoadSteeringSetup();
    Radio=FFlyskyRadio::Create(GetWorld()->GetGameViewport());
    FSimulationAccess::Install(*Movement, Recorder, Bridge);
    PhysicsCreated = GlobalCreatePhysicsDelegate.AddWeakLambda(this, [this](UActorComponent* Created) {
        if (Created == Movement) FSimulationAccess::Install(*Movement, Recorder, Bridge);
    });
    AddTickPrerequisiteActor(GetOwner());
    DefaultSteering = Movement->SteeringInputRate;
    Movement->SteeringInputRate.InputCurveFunction = EInputFunctionType::LinearFunction;
    Movement->SteeringInputRate.FallRate = 10000.f;

    // Chaos otherwise converts the held brake into reverse throttle below
    // WrongDirectionThreshold, even before the buggy has stopped.
    Movement->bReverseAsBrake = false;
    Movement->SetUseAutomaticGears(false);
    Movement->SetTargetGear(1, true);
    ReverseKeys = NewObject<UInputMappingContext>(this);
    ReverseKeys->MapKey(Throttle, EKeys::S);
    ReverseKeys->MapKey(Brake, EKeys::W);
}

void UBuggyDrive::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(DeltaTime, TickType, TickFunction);
    if (!Movement) return;

    const auto* Pawn = Cast<APawn>(GetOwner());
    auto* Player = Pawn ? Pawn->GetController<APlayerController>() : nullptr;
    if (Player)
    {
        if (DrivingHelp::Pressed(HeldKeys,Player,EKeys::F1) ||
            (DrivingHelp::Pressed(HeldKeys,Player,EKeys::Slash) &&
            (Player->IsInputKeyDown(EKeys::LeftShift) || Player->IsInputKeyDown(EKeys::RightShift))))
            bHelp=!bHelp;
        if (DrivingHelp::Pressed(HeldKeys,Player,EKeys::Escape)) bHelp=false;
    }
    const bool LocalIdle=FMath::IsNearlyZero(Movement->GetThrottleInput()) &&
        FMath::IsNearlyZero(Movement->GetBrakeInput()) && !Movement->GetHandbrakeInput() &&
        FMath::Abs(Movement->GetSteeringInput())<.03f;
    auto Sample=Radio?Radio->Tick(Player,DeltaTime,LocalIdle,bHelp || bStandEditing || bMarshalHold):FFlyskySample{};
    bControlsReleased=LocalIdle && Sample.Controls.Neutral();
    if (Sample.Action!=Flysky::Recovery::None) Requested=Sample.Action;
    if (bMarshalHold) Sample={true,{}};
    if (Bridge)
    {
        FScopeLock Guard(&Bridge->Lock);
        Bridge->Radio=Sample;
    }
    if (Sample.bOverride && !Sample.Controls.Neutral()) Movement->SetSleeping(false);
    if (Sample.bOverride && !bRadioDriveObserved && Sample.Controls.Throttle>.05f && Pawn->GetVelocity().Size2D()>10.f)
    {
        bRadioDriveObserved=true;
        UE_LOG(LogTemp,Display,TEXT("Flysky drive confirmed. Throttle %.2f, speed %.1f cm/s"),
            Sample.Controls.Throttle,Pawn->GetVelocity().Size2D());
    }
    const bool bKeyboard = Player && (Player->IsInputKeyDown(EKeys::A) || Player->IsInputKeyDown(EKeys::D)
        || Player->IsInputKeyDown(EKeys::Left) || Player->IsInputKeyDown(EKeys::Right));
    // Enhanced Input may still have one digital sample queued on key-up.
    // Keep the keyboard return ramp until neutral or the first analog sample.
    if (bKeyboard) DigitalRelease=.2f;
    else if (FMath::Abs(GetRawSteering().Y)>.001) DigitalRelease=0;
    else DigitalRelease=FMath::Max(0.f,DigitalRelease-DeltaTime);
    // Keep short digital corrections effective as ground-level tire forces
    // unload the front axle under acceleration. Analog inputs stay direct.
    Movement->SteeringInputRate.RiseRate = DigitalRelease>0 ?
        FMath::GetMappedRangeValueClamped(FVector2f(300, 500), FVector2f(4.f, 3.25f), Pawn->GetVelocity().Size2D()) : 10000.f;
    Movement->SteeringInputRate.FallRate = DigitalRelease>0 ? 6.f : 10000.f;

    // At rest the solver can put the chassis back to sleep between substeps,
    // before Chaos publishes the last wheel angles. Keep this body's servo
    // awake through steering changes, including the full return to center.
    const float Request = Sample.bOverride ? Sample.Controls.Steering : Movement->GetSteeringInput();
    if (Request != PreviousSteering)
    {
        PreviousSteering = Request;
        SteeringAwakeTime = 0.45f;
    }
    else SteeringAwakeTime = FMath::Max(0.f, SteeringAwakeTime - DeltaTime);
    SetSteeringAwake(SteeringAwakeTime > 0.f);
}

FString UBuggyDrive::SourceLabel() const
{
    return Radio?Radio->Status():TEXT("Keyboard / Xbox");
}

bool UBuggyDrive::RadioPanelOpen() const
{
    return Radio && Radio->PanelOpen();
}

FString UBuggyDrive::RadioPanel() const
{
    return Radio?Radio->PanelText():FString();
}

FB74Frame UBuggyDrive::SteeringFrame() const
{
    if (!Bridge) return {};
    FScopeLock Guard(&Bridge->Lock);
    auto* Vehicle=Cast<UChaosWheeledVehicleMovementComponent>(Movement);
    const auto* Output=Vehicle?Vehicle->PhysicsVehicleOutput().Get():nullptr;
    FB74Frame Result;
    double Best=MAX_dbl;
    for (int32 N=1; N<=Bridge->Frames.Num(); ++N)
    {
        const auto& Frame=Bridge->Frames[(Bridge->Head-N)%Bridge->Frames.Num()];
        if (!Frame.bValid) break;
        if (!Output || Output->Wheels.Num()<2) return Frame;
        double Error=0;
        for (int I=0; I<2; ++I)
            Error+=FMath::Abs(Frame.Pose.front[I].yaw-Output->Wheels[I].SteeringAngle);
        if (Error<Best) { Best=Error; Result=Frame; }
        if (Best<1.e-5) break;
    }
    return Result;
}

TArray<double> UBuggyDrive::SteeringTelemetry() const
{
    const auto F=SteeringFrame();
    return {F.Request,F.Target,F.Angle,F.Pose.front[0].yaw,F.Pose.front[1].yaw,F.Pose.error,
        double(F.bFailed),double(F.bStopped),F.Setup.leftEPA,F.Setup.rightEPA,double(F.Setup.innerHole)};
}

void UBuggyDrive::LoadSteeringSetup()
{
    Bridge->Settings=LoadB74Setup();
    auto S=Bridge->Settings;
    ApplySettings(S.leftEPA,S.rightEPA,S.innerHole,false);
}

void UBuggyDrive::SetSteeringSetup(double L,double R,bool bInner)
{
    if (!TimedRun()) ApplySettings(L,R,bInner,true);
}

void UBuggyDrive::ApplySettings(double L,double R,bool bInner,bool bSave)
{
    if (!Bridge || !FMath::IsFinite(L) || !FMath::IsFinite(R)) return;
    const B74::Calibration C;
    L=FMath::Clamp(L,0.,100*(C.leftStop+C.center)/C.leftTravel);
    R=FMath::Clamp(R,0.,100*(C.rightStop-C.center)/C.rightTravel);
    {
        FScopeLock Guard(&Bridge->Lock);
        Bridge->Settings={L,R,bInner,Bridge->Settings.suspension};
    }
    SteeringAwakeTime=.45f;
    SetSteeringAwake(true);
    if (!bSave || FParse::Param(FCommandLine::Get(),TEXT("CarpetTest"))) return;
    if (!SaveB74Setup(Bridge->Settings))
        UE_LOG(LogTemp,Warning,TEXT("Unable to save B74 steering settings."));
}

void UBuggyDrive::SetSteeringAwake(bool bAwake)
{
    if (bAwake == bHoldingAwake) return;
    auto* Mesh = Cast<UPrimitiveComponent>(GetOwner()->GetRootComponent());
    if (!Mesh || !Mesh->GetBodyInstance()) return;
    FPhysicsCommand::ExecuteWrite(Mesh->GetBodyInstance()->GetPhysicsActor(), [&](const FPhysicsActorHandle& Handle) {
        auto& Body = Handle->GetGameThreadAPI();
        if (bAwake && Body.SleepType() == Chaos::ESleepType::NeverSleep) return;
        Body.SetSleepType(bAwake ? Chaos::ESleepType::NeverSleep : Chaos::ESleepType::MaterialSleep);
        bHoldingAwake = bAwake;
    });
}

FVector2D UBuggyDrive::GetRawSteering() const
{
    const auto* Pawn = Cast<APawn>(GetOwner());
    const auto* Player = Pawn ? Pawn->GetController<APlayerController>() : nullptr;
    const UPlayerInput* Input = Player ? Player->PlayerInput.Get() : nullptr;
    if (!Input) return FVector2D::ZeroVector;
    return FVector2D(Input->GetRawKeyValue(EKeys::D) - Input->GetRawKeyValue(EKeys::A),
        Input->GetRawKeyValue(EKeys::Gamepad_LeftX));
}

void UBuggyDrive::ToggleReverse(UEnhancedInputLocalPlayerSubsystem* Input)
{
    if (!Input || !ReverseKeys) return;
    bReverse = !bReverse;
    Movement->SetTargetGear(bReverse ? -1 : 1, true);
    if (bReverse)
    {
        ActiveInput = Input;
        Input->AddMappingContext(ReverseKeys, 50);
    }
    else
    {
        Input->RemoveMappingContext(ReverseKeys);
        ActiveInput.Reset();
    }
}

void UBuggyDrive::EndPlay(const EEndPlayReason::Type Reason)
{
    Radio.Reset();
    GlobalCreatePhysicsDelegate.Remove(PhysicsCreated);
    SetSteeringAwake(false);
    if (IsValid(Movement)) Movement->SteeringInputRate = DefaultSteering;
    if (ActiveInput.IsValid()) ActiveInput->RemoveMappingContext(ReverseKeys);
    Super::EndPlay(Reason);
}
