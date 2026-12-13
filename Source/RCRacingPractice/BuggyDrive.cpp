#include "BuggyDrive.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "Components/PrimitiveComponent.h"
#include "PhysicsEngine/BodyInstance.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
    class FBuggySimulation final : public UChaosWheeledVehicleSimulation
    {
    public:
        virtual void ApplyWheelFrictionForces(float Dt) override
        {
            auto& Wheels = PVehicle->Wheels;
            if (Dt <= 0 || Wheels.Num() != 4 || !PVehicle->HasEngine() || !PVehicle->HasTransmission() ||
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
        static void Install(UChaosVehicleMovementComponent& Component)
        {
#if WITH_EDITOR
            if (FParse::Param(FCommandLine::Get(), TEXT("CarpetTest")) &&
                FParse::Param(FCommandLine::Get(), TEXT("JumpBaseline"))) return;
#endif
            if (Component.GetClass() != UChaosWheeledVehicleMovementComponent::StaticClass()) return;
            auto* Body = Cast<UPrimitiveComponent>(Component.GetOwner()->GetRootComponent());
            if (!Body || !Body->GetBodyInstance()) return;
            FPhysicsCommand::ExecuteWrite(Body->GetBodyInstance()->GetPhysicsActor(), [&](const FPhysicsActorHandle&) {
                auto& Slot = Component.*(&FSimulationAccess::VehicleSimulationPT);
                if (!Slot || !Slot->PVehicle) return;
                // Before the pawn's first simulation, retain the configured
                // engine, transmission, tires, springs and constraint handles.
                auto Replacement = MakeUnique<FBuggySimulation>();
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
    FSimulationAccess::Install(*Movement);
    AddTickPrerequisiteActor(GetOwner());
    DefaultSteering = Movement->SteeringInputRate;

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
    auto& Rate = Movement->SteeringInputRate;
    if (Player && (Player->IsInputKeyDown(EKeys::A) || Player->IsInputKeyDown(EKeys::D)))
    {
        // A digital key requests full lock. Ramp the wheel angle directly so
        // taps register early without the squared curve's late surge.
        const float Speed = Pawn->GetVelocity().Size2D(); // cm/s, including slides
        Rate.InputCurveFunction = EInputFunctionType::LinearFunction;
        Rate.RiseRate = FMath::GetMappedRangeValueClamped(FVector2f(300, 500), FVector2f(1.6f, .85f), Speed);
        Rate.FallRate = 6.f;
        KeyboardReturnTime = 1.f / Rate.FallRate;
    }
    else if (KeyboardReturnTime > 0.f)
    {
        // Keep the linear response until Chaos has centered the wheels.
        // A different input device takes back its normal curve immediately.
        KeyboardReturnTime -= DeltaTime;
        if (KeyboardReturnTime <= 0.f || !FMath::IsNearlyZero(Movement->GetSteeringInput()))
        {
            Rate = DefaultSteering;
            KeyboardReturnTime = 0.f;
        }
    }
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
    if (IsValid(Movement) && KeyboardReturnTime > 0.f) Movement->SteeringInputRate = DefaultSteering;
    if (ActiveInput.IsValid()) ActiveInput->RemoveMappingContext(ReverseKeys);
    Super::EndPlay(Reason);
}
