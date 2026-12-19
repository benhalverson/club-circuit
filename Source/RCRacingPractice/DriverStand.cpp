#include "DriverStand.h"
#include "BuggyDrive.h"
#include "B74Board.h"
#include "StandOverlay.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Kismet/GameplayStatics.h"

namespace
{
    const FString SlotName(TEXT("DriverStand"));
    const FName ChassisBone(TEXT("Chassis"));

    void ReserveShortcut(UPlayerInput* Input, FKey Key, const TCHAR* Command, bool bReserve, bool& bChanged)
    {
        if (!Input) return;
        for (FKeyBind& Binding : Input->DebugExecBindings)
        {
            if (Binding.Key == Key && Binding.Command == Command)
            {
                if (bReserve) bChanged = !Binding.bDisabled;
                if (bChanged) Binding.bDisabled = bReserve;
                return;
            }
        }
    }
}

ADriverStand::ADriverStand()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostPhysics;
    GetCameraComponent()->SetConstraintAspectRatio(false);
    GetCameraComponent()->bOverrideAspectRatioAxisConstraint = true;
    GetCameraComponent()->AspectRatioAxisConstraint = AspectRatio_MaintainXFOV;
}

UEnhancedInputLocalPlayerSubsystem* ADriverStand::InputSystem() const
{
    return Controller.IsValid() ? ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(
        Controller->GetLocalPlayer()) : nullptr;
}

void ADriverStand::ReserveViewShortcuts(bool bReserve)
{
    // Keep PIE's debug view modes from changing the track and setup board materials.
    UPlayerInput* Input = Controller->PlayerInput;
    ReserveShortcut(Input, EKeys::F1, TEXT("viewmode wireframe"), bReserve, bDisabledWireframeShortcut);
    ReserveShortcut(Input, EKeys::F2, TEXT("viewmode unlit"), bReserve, bDisabledUnlitShortcut);
    ReserveShortcut(Input, EKeys::F3, TEXT("viewmode lit"), bReserve, bDisabledLitShortcut);
    ReserveShortcut(Input, EKeys::F4, TEXT("viewmode lit_detaillighting"), bReserve, bDisabledDetailLightingShortcut);
}

void ADriverStand::AttachPlayer(APlayerController* Player)
{
    Controller = Player;
    Floor = GetActorTransform();
    LevelKey = GetLevel()!=GetWorld()->PersistentLevel ? TEXT("/Game/ClubCircuit/Lvl_B74_NorCal_Test") :
        UWorld::RemovePIEPrefix(GetWorld()->GetOutermost()->GetName());
    if (!StoreLayoutSettings)
    {
        if (UGameplayStatics::DoesSaveGameExist(SlotName, 0))
            Save = Cast<UStandSaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName, 0));
        if (!Save) Save = NewObject<UStandSaveGame>();
        const FStandSettings* Saved = Save->Levels.Find(LevelKey);
        Settings = Saved ? *Saved : Defaults;
    }
    ApplyPosition();
    bPreviousAutoCamera = Player->bAutoManageActiveCameraTarget;
    Player->bAutoManageActiveCameraTarget = false;
    Player->SetViewTarget(this);

    EnableInput(Player);
    auto* Input = CastChecked<UEnhancedInputComponent>(InputComponent);
    Shortcuts = NewObject<UInputMappingContext>(this);
    UInputAction* View = NewObject<UInputAction>(Shortcuts);
    UInputAction* Edit = NewObject<UInputAction>(Shortcuts);
    UInputAction* Reverse = NewObject<UInputAction>(Shortcuts);
    Shortcuts->MapKey(Reverse, EKeys::R);
    Input->BindAction(Reverse, ETriggerEvent::Started, this, &ADriverStand::ToggleReverse);
    Shortcuts->MapKey(View, EKeys::Tab);
    Shortcuts->MapKey(Edit, EKeys::F2);
    Input->BindAction(View, ETriggerEvent::Started, this, &ADriverStand::ToggleView);
    Input->BindAction(Edit, ETriggerEvent::Started, this, &ADriverStand::ToggleSettings);
    ReserveViewShortcuts(true);

    AdjustmentKeys = NewObject<UInputMappingContext>(this);
    UInputAction* Move = NewObject<UInputAction>(AdjustmentKeys);
    for (const FKey& Key : {EKeys::Left, EKeys::Right, EKeys::Up, EKeys::Down, EKeys::PageUp, EKeys::PageDown})
    {
        AdjustmentKeys->MapKey(Move, Key);
    }
    InputSystem()->AddMappingContext(Shortcuts, 100);

    if (UGameViewportClient* Viewport = GetWorld()->GetGameViewport())
    {
        SAssignNew(Overlay, SStandOverlay).Stand(this);
        Viewport->AddViewportWidgetContent(Overlay.ToSharedRef(), 10);
    }
}

void ADriverStand::ChangePawn(APawn* Pawn)
{
    if (ChaseLabel.IsValid()) ChaseLabel->SetVisibility(bLabelWasVisible);
    ChaseLabel.Reset();
    ChassisMesh.Reset();
    TrackedPawn = Pawn;
    DriveControls = Pawn ? Pawn->FindComponentByClass<UBuggyDrive>() : nullptr;
    if (DriveControls.IsValid()) DriveControls->SetStandEditing(bEditing);
    if (Pawn)
    {
        ChassisMesh = Pawn->FindComponentByClass<USkeletalMeshComponent>();
        // The baseline buggy carries its loaded setup on the chase-camera label.
        // Reuse the same text in both views and hide the duplicate world-space label.
        ChaseLabel = Pawn->FindComponentByClass<UTextRenderComponent>();
        if (ChaseLabel.IsValid())
        {
            SetupLabel = ChaseLabel->Text;
            if (DriveControls.IsValid())
            {
                const auto Setup=DriveControls->AppliedSetup();
                const auto& P=Setup.power;
                const auto Values=B74Snapshot(Setup);
                auto Diff=[&](FString End)
                {
                    End+=TEXT(" diff ");
                    FString Type=Values.FindRef(End+TEXT("type"));
                    return Type==TEXT("Gear")?Values.FindRef(End+TEXT("oil")):Type;
                };
                FString Center=Values.FindRef(TEXT("Center drive"));
                if (Setup.drivetrain.CenterDiff()) Center+=TEXT(" ")+Diff(TEXT("Center"));
                SetupLabel=FText::FromString(FString::Printf(
                    TEXT("B74.2  /  NOR-CAL  /  4WD\n%s %.1fT %.1f°  |  %s\n%.0f / %.0f  |  %.3f:1  |  %s\nDiff F %s  /  R %s\nF %s\nR %s"),
                    *FString(UTF8_TO_TCHAR(P.motor.make.c_str())).Left(24),P.motor.wind,P.motor.timing,
                    *FString(UTF8_TO_TCHAR(P.esc.model.c_str())).Left(28),P.gear.pinion,P.gear.spur,P.gear.Ratio(),*Center,
                    *Diff(TEXT("Front")),*Diff(TEXT("Rear")),
                    *Values.FindRef(TEXT("Front tread")),*Values.FindRef(TEXT("Rear tread"))));
            }
            bLabelWasVisible = ChaseLabel->IsVisible();
            ChaseLabel->SetVisibility(false);
        }
        else SetupLabel = FText::GetEmpty();
    }
    Controller->SetViewTarget((bStandView || !Pawn) ? static_cast<AActor*>(this) : Pawn);
}

void ADriverStand::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!Controller.IsValid())
    {
        APlayerController* Player = GetWorld()->GetFirstPlayerController();
        if (!Player || !Player->GetLocalPlayer() || !Player->PlayerInput) return;
        AttachPlayer(Player);
    }
    APawn* Pawn = Controller->GetPawn();
    if (Pawn != TrackedPawn.Get() || TrackedPawn.IsStale()) ChangePawn(Pawn);
    if (bEditing) AdjustPosition(DeltaSeconds);
    GetCameraComponent()->SetFieldOfView(Settings.HorizontalFOV);
    if (bStandView && Pawn)
    {
        const FVector Target = ChassisMesh.IsValid() && ChassisMesh->DoesSocketExist(ChassisBone)
            ? ChassisMesh->GetSocketTransform(ChassisBone).TransformPosition(FVector(0, 0, 4))
            : Pawn->GetActorLocation();
        Track(Target, DeltaSeconds);
    }
}

void ADriverStand::Track(const FVector& Chassis, float DeltaSeconds)
{
    int32 Width, Height;
    Controller->GetViewportSize(Width, Height);
    if (Width <= 0 || Height <= 0) return;
    const FVector Direction = (Chassis - GetActorLocation()).GetSafeNormal();
    if (Direction.IsNearlyZero()) return;
    const FRotator Current = GetActorRotation();
    const FVector Local = Current.UnrotateVector(Direction);
    FRotator Desired = Direction.Rotation();
    if (Local.X > UE_SMALL_NUMBER)
    {
        const double HalfFOV = FMath::Tan(FMath::DegreesToRadians(Settings.HorizontalFOV * .5));
        const double LimitX = HalfFOV * Settings.RegionWidth;
        const double LimitY = HalfFOV * Height / Width * Settings.RegionHeight;
        const double X = Local.Y / Local.X, Y = Local.Z / Local.X;
        if (FMath::Abs(X) <= LimitX && FMath::Abs(Y) <= LimitY) return;

        // Solve for the level-roll orientation which projects the target onto
        // the nearest edge. The unclipped screen coordinate stays unchanged.
        const FVector Ray = FVector(1, FMath::Clamp(X, -LimitX, LimitX),
            FMath::Clamp(Y, -LimitY, LimitY)).GetSafeNormal();
        const double Pitch = FMath::Asin(FMath::Clamp(Direction.Z / FMath::Sqrt(1 - Ray.Y * Ray.Y), -1., 1.))
            - FMath::Atan2(Ray.Z, Ray.X);
        const double Horizontal = Ray.X * FMath::Cos(Pitch) - Ray.Z * FMath::Sin(Pitch);
        Desired.Pitch = FMath::RadiansToDegrees(Pitch);
        Desired.Yaw -= FMath::RadiansToDegrees(FMath::Atan2(Ray.Y, Horizontal));
    }
    const double Alpha = 1. - FMath::Exp(-7. * DeltaSeconds);
    SetActorRotation(FRotator(Current.Pitch + Alpha * FMath::FindDeltaAngleDegrees(Current.Pitch, Desired.Pitch),
        Current.Yaw + Alpha * FMath::FindDeltaAngleDegrees(Current.Yaw, Desired.Yaw), 0));
}

void ADriverStand::ToggleReverse()
{
    if (DriveControls.IsValid()) DriveControls->ToggleReverse(InputSystem());
}

void ADriverStand::ToggleView()
{
    bStandView = !bStandView;
    APawn* Pawn = Controller->GetPawn();
    Controller->SetViewTarget((bStandView || !Pawn) ? static_cast<AActor*>(this) : Pawn);
}

void ADriverStand::ToggleSettings()
{
    bEditing = !bEditing;
    if (DriveControls.IsValid()) DriveControls->SetStandEditing(bEditing);
    ReserveShortcut(Controller->PlayerInput, EKeys::PageUp, TEXT("NextDebugTarget"), bEditing, bDisabledPageUpShortcut);
    ReserveShortcut(Controller->PlayerInput, EKeys::PageDown, TEXT("PreviousDebugTarget"), bEditing, bDisabledPageDownShortcut);
    if (bEditing)
    {
        InputSystem()->AddMappingContext(AdjustmentKeys, 101);
        bPreviousCursor = Controller->bShowMouseCursor;
        Controller->SetInputMode(FInputModeGameAndUI().SetHideCursorDuringCapture(false));
        Controller->bShowMouseCursor = true;
    }
    else
    {
        if (auto* System = InputSystem()) System->RemoveMappingContext(AdjustmentKeys);
        if (!StoreLayoutSettings) Controller->SetInputMode(FInputModeGameOnly());
        Controller->bShowMouseCursor = bPreviousCursor;
        bMoving = false;
        SaveSettings();
    }
}

void ADriverStand::ApplyPosition()
{
    Settings.Offset.X = FMath::Clamp(Settings.Offset.X, -TravelHalfExtent.X, TravelHalfExtent.X);
    Settings.Offset.Y = FMath::Clamp(Settings.Offset.Y, -TravelHalfExtent.Y, TravelHalfExtent.Y);
    Settings.EyeHeight = FMath::Clamp(Settings.EyeHeight, 50.f, 400.f);
    const FRotator Facing(0, Floor.Rotator().Yaw, 0);
    SetActorLocation(Floor.GetLocation() + Facing.RotateVector(
        FVector(Settings.Offset.Y, Settings.Offset.X, Settings.EyeHeight)));
}

void ADriverStand::AdjustPosition(float DeltaSeconds)
{
    auto Axis = [this](const FKey& Positive, const FKey& Negative) {
        return int32(Controller->IsInputKeyDown(Positive)) - int32(Controller->IsInputKeyDown(Negative));
    };
    const FVector2D Motion(Axis(EKeys::Right, EKeys::Left), Axis(EKeys::Up, EKeys::Down));
    const int32 Lift = Axis(EKeys::PageUp, EKeys::PageDown);
    if (!Motion.IsZero() || Lift)
    {
        Settings.Offset += Motion.GetSafeNormal() * (90. * DeltaSeconds);
        Settings.EyeHeight += Lift * 45.f * DeltaSeconds;
        ApplyPosition();
        bDirty = bMoving = true;
    }
    else if (bMoving)
    {
        bMoving = false;
        SaveSettings();
    }
}

void ADriverStand::SaveSettings()
{
    if (!bDirty) return;
    if (StoreLayoutSettings)
    {
        bDirty = !StoreLayoutSettings(Settings);
        return;
    }
    if (!Save) return;
    if (FStandSettings::StaticStruct()->CompareScriptStruct(&Settings, &Defaults, 0))
        Save->Levels.Remove(LevelKey);
    else
        Save->Levels.Add(LevelKey, Settings);
    if (UGameplayStatics::SaveGameToSlot(Save, SlotName, 0)) bDirty = false;
    else UE_LOG(LogTemp, Warning, TEXT("Could not save driver stand for %s"), *LevelKey);
}

void ADriverStand::ResetSettings()
{
    Settings = Defaults;
    ApplyPosition();
    SetActorRotation(Floor.Rotator());
    bDirty = true;
    SaveSettings();
}

void ADriverStand::EndPlay(const EEndPlayReason::Type Reason)
{
    SaveSettings();
    if (Overlay && GetWorld()->GetGameViewport())
        GetWorld()->GetGameViewport()->RemoveViewportWidgetContent(Overlay.ToSharedRef());
    Overlay.Reset();
    if (Controller.IsValid())
    {
        if (bEditing) ToggleSettings();
        if (auto* System = InputSystem()) System->RemoveMappingContext(Shortcuts);
        ReserveViewShortcuts(false);
        Controller->bAutoManageActiveCameraTarget = bPreviousAutoCamera;
        if (Controller->GetPawn()) Controller->SetViewTarget(Controller->GetPawn());
    }
    if (ChaseLabel.IsValid()) ChaseLabel->SetVisibility(bLabelWasVisible);
    Super::EndPlay(Reason);
}
