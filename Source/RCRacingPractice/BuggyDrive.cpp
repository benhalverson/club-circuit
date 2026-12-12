#include "BuggyDrive.h"
#include "ChaosVehicleMovementComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "UObject/ConstructorHelpers.h"

UBuggyDrive::UBuggyDrive()
{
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

    // Chaos otherwise converts the held brake into reverse throttle below
    // WrongDirectionThreshold, even before the buggy has stopped.
    Movement->bReverseAsBrake = false;
    Movement->SetUseAutomaticGears(false);
    Movement->SetTargetGear(1, true);
    ReverseKeys = NewObject<UInputMappingContext>(this);
    ReverseKeys->MapKey(Throttle, EKeys::S);
    ReverseKeys->MapKey(Brake, EKeys::W);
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
    if (ActiveInput.IsValid()) ActiveInput->RemoveMappingContext(ReverseKeys);
    Super::EndPlay(Reason);
}
