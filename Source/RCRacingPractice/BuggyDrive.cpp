#include "BuggyDrive.h"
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
        bool bBaseline = false;
        double Clock = 0;

        virtual void ProcessSteering(const FControlInputs& Input) override
        {
            auto& Steering = PVehicle->GetSteering();
            const auto& Geometry = Steering.Setup();
            if (Geometry.SteeringType != Chaos::ESteerType::Ackermann ||
                Geometry.WheelBase <= 0 || Geometry.TrackWidth <= 0)
            {
                UChaosWheeledVehicleSimulation::ProcessSteering(Input);
                return;
            }

            // UE's fixed 10 cm rack travel exceeds the B74 linkage range.
            // Use the configured inside lock and one common rear-axle turn
            // center. Keep full travel at parking and hairpin speeds.
            const float Speed = FMath::Abs(VehicleState.ForwardSpeed);
            const float Scale = Steering.GetSteeringFromVelocity(Chaos::CmSToMPH(FMath::Max(0.f, Speed - 200.f)));
            const float Request = FMath::Clamp(Input.SteeringInput * Scale, -1.f, 1.f);
            for (int32 I = 0; I < PVehicle->Wheels.Num(); ++I)
            {
                auto& Wheel = PVehicle->Wheels[I];
                float Angle = Wheel.SteeringEnabled ? Request * Wheel.MaxSteeringAngle : 0.f;
                if (Angle * PVehicle->GetSuspension(I).GetLocalRestingPosition().Y < 0)
                {
                    // cot(outside) = cot(inside) + track / wheelbase.
                    const float Slope = FMath::Tan(FMath::DegreesToRadians(Angle));
                    Angle = FMath::RadiansToDegrees(FMath::Atan(
                        Slope / (1.f + FMath::Abs(Slope) * Geometry.TrackWidth / Geometry.WheelBase)));
                }
                Wheel.SetSteeringAngle(Angle);
            }
        }

        virtual void ApplyInput(const FControlInputs& Input, float Dt) override
        {
            UChaosWheeledVehicleSimulation::ApplyInput(Input, Dt);
            // UpdateState has already traced every wheel, but no forces or
            // wheel rotation for this step have been integrated yet.
            if (Recorder)
            {
                FScopeLock Guard(&Recorder->Lock);
                if (Recorder->Pending.Num() >= 256) Recorder->Pending.Reset();
                auto& Step = Recorder->Pending.AddDefaulted_GetRef();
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
            // A linear trigger gives proportional unloaded torque up to redline.
            if (!bBaseline && VehicleState.bVehicleInAir && PVehicle->Wheels.Num() == 4 && PVehicle->HasEngine())
                PVehicle->GetEngine().SetThrottle(Input.ThrottleInput);
        }

        virtual void ApplyWheelFrictionForces(float Dt) override
        {
            auto& Wheels = PVehicle->Wheels;
            if (bBaseline || Dt <= 0 || Wheels.Num() != 4 || !PVehicle->HasEngine() || !PVehicle->HasTransmission() ||
                Wheels.ContainsByPredicate([](const auto& Wheel) { return Wheel.InContact(); }))
            {
                UChaosWheeledVehicleSimulation::ApplyWheelFrictionForces(Dt);
                return;
            }

            // Chaos 5.9 integrates unloaded drive only up to MaxSpinRotation
            // and skips unloaded braking. Keep its zero-load bookkeeping,
            // then replace just that spin increment with the net axle impulse.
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
        static void Install(UChaosVehicleMovementComponent& Component, const TSharedPtr<FJumpRecorder, ESPMode::ThreadSafe>& Recorder)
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
                Replacement->Recorder = Recorder;
                Replacement->bBaseline = Recorder.IsValid() && FParse::Param(FCommandLine::Get(), TEXT("JumpBaseline"));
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
    FSimulationAccess::Install(*Movement, Recorder);
    PhysicsCreated = GlobalCreatePhysicsDelegate.AddWeakLambda(this, [this](UActorComponent* Created) {
        if (Created == Movement) FSimulationAccess::Install(*Movement, Recorder);
    });
    AddTickPrerequisiteActor(GetOwner());
    DefaultSteering = Movement->SteeringInputRate;
    Movement->SteeringInputRate.InputCurveFunction = EInputFunctionType::LinearFunction;
    Movement->SteeringInputRate.FallRate = 6.f;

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
    const auto* Player = Pawn ? Pawn->GetController<APlayerController>() : nullptr;
    // Both devices share the same linear travel and return. Only slow the
    // digital ramp at speed so a tap remains a small correction.
    const bool bKeyboard = Player && (Player->IsInputKeyDown(EKeys::A) || Player->IsInputKeyDown(EKeys::D)
        || Player->IsInputKeyDown(EKeys::Left) || Player->IsInputKeyDown(EKeys::Right));
    Movement->SteeringInputRate.RiseRate = bKeyboard ?
        FMath::GetMappedRangeValueClamped(FVector2f(300, 500), FVector2f(4.f, 2.4f), Pawn->GetVelocity().Size2D()) : 6.f;

    // At rest the solver can put the chassis back to sleep between substeps,
    // before Chaos publishes the last wheel angles. Keep this body's servo
    // awake through steering changes, including the full return to center.
    const float Request = Movement->GetSteeringInput();
    if (Request != PreviousSteering)
    {
        PreviousSteering = Request;
        SteeringAwakeTime = 1.f / Movement->SteeringInputRate.RiseRate + 1.f / Movement->SteeringInputRate.FallRate;
    }
    else SteeringAwakeTime = FMath::Max(0.f, SteeringAwakeTime - DeltaTime);
    SetSteeringAwake(SteeringAwakeTime > 0.f);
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
    GlobalCreatePhysicsDelegate.Remove(PhysicsCreated);
    SetSteeringAwake(false);
    if (IsValid(Movement)) Movement->SteeringInputRate = DefaultSteering;
    if (ActiveInput.IsValid()) ActiveInput->RemoveMappingContext(ReverseKeys);
    Super::EndPlay(Reason);
}
