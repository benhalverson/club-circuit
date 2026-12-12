#include "BuggyDrive.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "UObject/ConstructorHelpers.h"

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
