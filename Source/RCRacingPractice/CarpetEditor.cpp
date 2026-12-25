#include "CarpetEditor.h"
#include "Engine/LevelStreamingDynamic.h"
#include "CarpetOverlay.h"
#include "CarpetWallRide.h"
#include "BuggyDrive.h"
#include "B74Board.h"
#include "Kismet/GameplayStatics.h"
#include "ProceduralMeshComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SplineComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Materials/MaterialInterface.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "UObject/ConstructorHelpers.h"

ACarpetGameMode::ACarpetGameMode()
{
    DefaultPawnClass = nullptr;
    SpectatorClass = nullptr;
}

void ACarpetGameMode::BeginPlay()
{
    Super::BeginPlay();
    GetWorld()->SpawnActor<ACarpetEditor>();
}

ACarpetEditor::ACarpetEditor()
{
    PrimaryActorTick.bCanEverTick = true;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Room")));
    Center = CreateDefaultSubobject<USplineComponent>(TEXT("Center"));
    Left = CreateDefaultSubobject<USplineComponent>(TEXT("Left"));
    Right = CreateDefaultSubobject<USplineComponent>(TEXT("Right"));
    for (auto* Path : {Center.Get(), Left.Get(), Right.Get()}) Path->SetupAttachment(RootComponent);

    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> CarpetMaterial(TEXT("/Game/ClubCircuit/M_OfficeCarpet"));
    static ConstructorHelpers::FObjectFinder<UPhysicalMaterial> Grip(TEXT("/Game/ClubCircuit/PM_OfficeCarpet"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> White(TEXT("/Game/ClubCircuit/M_LaneMark"));
    Carpet = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Office carpet"));
    Carpet->SetupAttachment(RootComponent);
    Carpet->SetStaticMesh(Cube.Object);
    CarpetSurface = CarpetMaterial.Object;
    CarpetGrip = Grip.Object;
    Carpet->SetCollisionProfileName(TEXT("BlockAll"));
    Carpet->SetRelativeLocation(FVector(0, 0, -5));

    Walls = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Perimeter walls"));
    Containment = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Perimeter containment"));
    Rails = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Track rails"));
    Dots = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Track dots"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Green(TEXT("/Game/ClubCircuit/Stand/M_CornerDot"));
    for (auto* Mesh : {Walls.Get(), Containment.Get(), Rails.Get(), Dots.Get()})
    {
        Mesh->SetupAttachment(RootComponent);
        Mesh->SetStaticMesh(Cube.Object);
        Mesh->SetCollisionProfileName(TEXT("BlockAll"));
        Mesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
    }
    Dots->SetStaticMesh(Cylinder.Object);
    Dots->SetMaterial(0, Green.Object);
    Rails->SetMaterial(0, White.Object);
    JumpTape = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Jump tape"));
    RedFaces = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Drop face markings"));
    for (auto* Detail : {JumpTape.Get(), RedFaces.Get()})
    {
        Detail->SetupAttachment(RootComponent);
        Detail->SetStaticMesh(Cube.Object);
        Detail->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Detail->SetCastShadow(false);
    }
    JumpTape->SetMaterial(0, White.Object);
    RedFaces->SetMaterial(0, White.Object);
    Containment->SetVisibility(false);
    Containment->SetCastShadow(false);
    Walls->SetCollisionEnabled(ECollisionEnabled::NoCollision);

    Ramps = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Carpet doubles"));
    WallRides = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Carpet wall rides"));
    for (auto* Surface : {Ramps.Get(), WallRides.Get()})
    {
        Surface->SetupAttachment(RootComponent);
        Surface->SetCollisionProfileName(TEXT("BlockAll"));
        Surface->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
        Surface->bUseComplexAsSimpleCollision = true;
    }

    Paint = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Lane markings"));
    Paint->SetupAttachment(RootComponent);
    Paint->SetStaticMesh(Cube.Object);
    StripeSurface = White.Object;
    Paint->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Paint->SetCastShadow(false);
    static ConstructorHelpers::FClassFinder<APawn> B74(TEXT("/Game/ClubCircuit/B74/BP_B74_NorCal"));
    static ConstructorHelpers::FObjectFinder<UInputMappingContext> Controls(TEXT("/Game/VehicleTemplate/Input/IMC_Vehicle_Default"));
    BuggyClass = B74.Class;
    VehicleInput = Controls.Object;
}

void ACarpetEditor::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!Player)
    {
        auto* PC = GetWorld()->GetFirstPlayerController();
        if (!PC || !PC->PlayerInput || !PC->GetLocalPlayer() || !GetWorld()->GetGameViewport()) return;
        Player = PC;
        const auto SettingsSlot = LibrarySlot()+TEXT("_Practice");
        if (UGameplayStatics::DoesSaveGameExist(SettingsSlot,0))
        {
            const auto* Settings = Cast<UPracticePreferences>(UGameplayStatics::LoadGameFromSlot(SettingsSlot, 0));
            if (Settings && FMath::IsFinite(Settings->MarshalDelay))
                Delay = FMath::RoundToDouble(FMath::Clamp(Settings->MarshalDelay,0.,30.)*2.)*.5;
        }
        Carpet->SetMaterial(0, CarpetSurface);
        Carpet->SetPhysMaterialOverride(CarpetGrip);
        Paint->SetMaterial(0, StripeSurface);
        RedFaces->SetVectorParameterValueOnMaterials(TEXT("Color"), FVector(.85,.012,.008));
        Player->bAutoManageActiveCameraTarget = false;
        Overhead = GetWorld()->SpawnActor<ACameraActor>();
        auto* Camera = Overhead->GetCameraComponent();
        Camera->SetProjectionMode(ECameraProjectionMode::Orthographic);
        Camera->SetConstraintAspectRatio(false);
        Camera->bOverrideAspectRatioAxisConstraint = true;
        Camera->AspectRatioAxisConstraint = AspectRatio_MaintainXFOV;
        Camera->SetAutoCalculateOrthoPlanes(false);
        Camera->SetOrthoNearClipPlane(1);
        Camera->SetOrthoFarClipPlane(10000);
        EnableInput(Player);
        Shortcuts = NewObject<UInputMappingContext>(this);
        auto* Exit = NewObject<UInputAction>(Shortcuts);
        Shortcuts->MapKey(Exit, EKeys::E);
        CastChecked<UEnhancedInputComponent>(InputComponent)->BindAction(
            Exit, ETriggerEvent::Started, this, &ACarpetEditor::ReturnToEditor);
        auto* Retry = NewObject<UInputAction>(Shortcuts);
        Shortcuts->MapKey(Retry, EKeys::T);
        CastChecked<UEnhancedInputComponent>(InputComponent)->BindAction(
            Retry, ETriggerEvent::Started, this, &ACarpetEditor::RetryJump);
        auto* SetupKey=NewObject<UInputAction>(Shortcuts);
        Shortcuts->MapKey(SetupKey,EKeys::F3);
        CastChecked<UEnhancedInputComponent>(InputComponent)->BindAction(
            SetupKey,ETriggerEvent::Started,this,&ACarpetEditor::OpenDrivingBoard);
        SAssignNew(Overlay, SCarpetOverlay).Editor(this);
        GetWorld()->GetGameViewport()->AddViewportWidgetContent(Overlay.ToSharedRef(), 20);
        NewLayout(TEXT("Untitled"), {85, 40}, 8);
        bDirty = false;
        SetEditView();
    }
    if (Board) return;
    if (!Stand) UpdateCamera();
    else if (!IsValid(Buggy)) ReturnToEditor();
    else if (Straight) UpdatePass();
    else
    {
        UpdateTiming();
        UpdateRecovery();
    }
}

void ACarpetEditor::UpdateCamera()
{
    int32 W, H;
    Player->GetViewportSize(W, H);
    if (W < 1 || H < 1) return;
    const double Span = Layout.Room.X + (Layout.bNorCalWallRides ? Layout.Lane : 0.);
    // Pan refers to the center of the unobstructed carpet. Keep the camera,
    // picking and the spline overlay in the same frame as the toolbars resize.
    const FVector2D Bars = Overlay->EditorMargins();
    const double Available = FMath::Max(.25 * H, H - Bars.X - Bars.Y);
    ViewWidth = FMath::Max(Span * 1.12, Layout.Room.Y * 1.08 * W / Available) / Zoom;
    ViewOffset.Y = (Bars.Y - Bars.X) * .5 * ViewWidth / W;
    Overhead->GetCameraComponent()->SetOrthoWidth(ViewWidth);
    Overhead->SetActorLocationAndRotation(FVector(ViewCenter(), 3000), FRotator(-90, -90, 0));
}

void ACarpetEditor::SetEditView()
{
    Player->SetViewTarget(Overhead);
    Player->bShowMouseCursor = true;
    Player->SetInputMode(FInputModeGameAndUI().SetWidgetToFocus(Overlay)
        .SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock).SetHideCursorDuringCapture(false));
}

void ACarpetEditor::Rebuild()
{
    Geometry.Build(Layout, Center, Left, Right);
    UpdateEdgeSignature();
    Carpet->SetRelativeScale3D(FVector(Layout.Room / 100., .1));
    // Shared dividers replace paint on the Nor-Cal floor. Spline guides
    // remain available in the editor.
    Paint->ClearInstances();
    TimingLoop = FTimingLoop::Resolve(Layout.Sketch, Geometry);
    if (Layout.Sketch.bClosed && Layout.Sketch.bTimingLoop && !TimingLoop && Geometry.Problem.IsEmpty())
        Geometry.Problem = TEXT("Timing lines must span the lane. Correct the lane edges or remove timing.");
    Paint->SetVisibility(!Layout.bNorCalWallRides || TimingLoop.IsSet());
    if (TimingLoop)
    {
        auto Stripe = [&](const FCarpetSection& Line, double Width) {
            const FVector Delta(Line.Right-Line.Left, 0);
            Paint->AddInstance(FTransform(Delta.Rotation(), FVector((Line.Left+Line.Right)*.5, .22),
                FVector(Delta.Size()/100., Width, .002)));
        };
        Stripe(TimingLoop->Line, .09);
        for (const auto& Split : TimingLoop->Sectors) Stripe(Split.Line, .04);
    }
    if (!Layout.bNorCalWallRides)
    {
        TArray<FTransform> Stripes;
        for (int32 K : {1, 2})
        {
            const auto& P = Geometry.Paths[K].Points;
            for (int32 I = 1; I < P.Num(); ++I)
            {
                const FVector Delta(P[I] - P[I - 1], 0);
                Stripes.Emplace(Delta.Rotation(), FVector((P[I] + P[I-1]) * .5, .1),
                    FVector((Delta.Size() + 1.) / 100., .04, .002));
            }
        }
        Paint->AddInstances(Stripes, false, false, false);
    }
    RebuildJumps();
}

void ACarpetEditor::Install(FCarpetLayout NewLayout, bool bUnsaved)
{
    if (Layout.bNorCalWallRides != NewLayout.bNorCalWallRides) BuiltRoom = FVector2D::ZeroVector;
    Layout = MoveTemp(NewLayout);
    Layout.Version = FCarpetLayout::CurrentVersion;
    WallRides->ClearAllMeshSections();
    if (Layout.bNorCalWallRides)
    {
        WallRides->SetPhysMaterialOverride(CarpetGrip);
        CarpetWallRide::Build(*WallRides, Layout);
        WallRides->SetMaterial(0, CarpetSurface);
        WallRides->SetMaterial(1, StripeSurface);
    }
    LayoutHistory = FCarpetHistory();
    bDirty = bUnsaved;
    FitView();
    Notice.Reset();
    if (Overlay) Overlay->ResetSelection(true);
    Rebuild();
    if (Player) UpdateCamera();
}

bool ACarpetEditor::NewLayout(const FString& Name, FVector2D RoomFeet, double LaneFeet)
{
    FCarpetLayout Candidate;
    Candidate.Name = Name.TrimStartAndEnd();
    Candidate.Id = FGuid::NewGuid();
    Candidate.Room = RoomFeet * CmPerFoot;
    Candidate.Lane = LaneFeet * CmPerFoot;
    if (Stand || Preview || !Candidate.IsReadable()) return false;
    Install(MoveTemp(Candidate), true);
    return true;
}

void ACarpetEditor::LoadDemo()
{
    if (!Stand && !Preview) Install(FCarpetLayout::Demo(), true);
}

void ACarpetEditor::LoadNorCalCCW()
{
    if (!Stand && !Preview) Install(FCarpetLayout::NorCalCCW(), true);
}

FString ACarpetEditor::LibrarySlot() const
{
    return FParse::Param(FCommandLine::Get(), TEXT("CarpetTest")) ? TEXT("CarpetTest") : TEXT("CarpetLayouts");
}

bool ACarpetEditor::OpenLayout(FGuid Id)
{
    if (Stand || Preview) return false;
    const auto* Library = UCarpetLibrary::Read(LibrarySlot());
    if (Library)
        for (const auto& Item : Library->Layouts)
            if (Item.Id == Id)
            {
                Install(Item, false);
                return true;
            }
    Notice = TEXT("Could not open layout");
    return false;
}

bool ACarpetEditor::SaveLayout(const FString& CopyName)
{
    if (Stand || Preview) return false;
    FCarpetLayout Candidate = Layout;
    if (!CopyName.IsEmpty())
    {
        Candidate.Name = CopyName.TrimStartAndEnd();
        Candidate.Id = FGuid::NewGuid();
    }
    const auto* Library = UCarpetLibrary::Read(LibrarySlot());
    if (!Library || !Library->Write(LibrarySlot(), Candidate))
    {
        Notice = TEXT("Save failed");
        return false;
    }
    Layout = MoveTemp(Candidate);
    bDirty = false;
    Notice = TEXT("Saved");
    return true;
}

bool ACarpetEditor::StoreStand(const FStandSettings& Settings)
{
    Layout.Stand = Settings;
    const auto* Library = UCarpetLibrary::Read(LibrarySlot());
    if (Library)
    {
        for (auto Entry : Library->Layouts)
            if (Entry.Id == Layout.Id)
            {
                // Stand changes must not commit unsaved track edits.
                Entry.Stand = Settings;
                if (Library->Write(LibrarySlot(), Entry)) return true;
                Notice = TEXT("Stand save failed");
                bDirty = true;
                return false;
            }
        return true; // New layout, saved together on first Save.
    }
    Notice = TEXT("Stand save failed");
    bDirty = true;
    return false;
}

FCarpetSnapshot ACarpetEditor::Snapshot() const
{
    if (Preview) return {FCarpetSketch(), Preview->Rails, FString(), Preview->LeftCount, {}};
    return {Layout.Sketch, Layout.Barriers, Layout.FittedEdges, 0, Layout.Jumps};
}

void ACarpetEditor::BeginEdit()
{
    auto& H = History();
    if (H.Past.Num() >= 128) H.Past.RemoveAt(0);
    H.Past.Add(Snapshot());
    H.Future.Reset();
    if (Preview) return;
    Notice.Reset();
    bDirty = true;
}

void ACarpetEditor::Restore(bool bUndo)
{
    auto& H = History();
    auto& Source = bUndo ? H.Past : H.Future;
    if (Stand || Source.IsEmpty()) return;
    (bUndo ? H.Future : H.Past).Add(Snapshot());
    auto State = Source.Pop();
    if (Overlay) Overlay->ResetSelection();
    Pieces() = MoveTemp(State.Barriers);
    if (Preview)
    {
        Preview->LeftCount = State.LeftCount;
        ValidatePreview();
        return;
    }
    Layout.Jumps = MoveTemp(State.Jumps);
    Layout.Sketch = MoveTemp(State.Sketch);
    Layout.FittedEdges = MoveTemp(State.FittedEdges);
    bDirty = true;
    Notice.Reset();
    Rebuild();
}

void ACarpetEditor::Undo() { Restore(true); }
void ACarpetEditor::Redo() { Restore(false); }

void ACarpetEditor::AddCenter(FVector2D Position)
{
    if (Stand || Preview) return;
    BeginEdit();
    Layout.Sketch.InsertCenter(Layout.Sketch.Center.Num(), Position, Layout.Lane, .5, Layout.Jumps);
    Rebuild();
}

void ACarpetEditor::PlaceStart(FVector2D Position, double Yaw)
{
    if (Stand || Preview || Position.ContainsNaN() || !FMath::IsFinite(Yaw)) return;
    BeginEdit();
    auto& S = Layout.Sketch;
    S.bHasStart = true;
    S.Start = Position;
    S.Yaw = Yaw;
    Rebuild();
}

void ACarpetEditor::AimStart(double Yaw)
{
    if (Stand || Preview || !FMath::IsFinite(Yaw)) return;
    Layout.Sketch.Yaw = Yaw;
    DriveCheck.Validate(Layout);
    JumpCheck.Validate(Layout, Geometry);
}

void ACarpetEditor::ToggleLoop()
{
    auto& S = Layout.Sketch;
    if (Stand || Preview || S.Center.Num() < 3) return;
    BeginEdit();
    S.bClosed = !S.bClosed;
    if (Overlay) Overlay->ResetSelection();
    Rebuild();
}

void ACarpetEditor::MoveHandle(ECarpetPath Path, int32 Index, FVector2D Position)
{
    if (Stand || Preview) return;
    auto& S = Layout.Sketch;
    if (Path == ECarpetPath::Center) S.Center[Index] = Position;
    else
    {
        auto& H = S.Edge(Path)[Index];
        H.Local = Geometry.ToLocal(H.Key, Position);
    }
    Rebuild();
}

void ACarpetEditor::InsertHandle(ECarpetPath Path, double Key, FVector2D Position)
{
    if (Stand || Preview) return;
    BeginEdit();
    if (Path == ECarpetPath::Center)
        Layout.Sketch.InsertCenter(FMath::FloorToInt(Key) + 1, Position, Layout.Lane, FMath::Frac(Key), Layout.Jumps);
    else Geometry.InsertEdge(Layout.Sketch, Path, Key, Position);
    Rebuild();
}

void ACarpetEditor::DeleteHandle(ECarpetPath Path, int32 Index)
{
    if (Stand || Preview) return;
    BeginEdit();
    if (Path == ECarpetPath::Center)
    {
        if (Layout.Sketch.RemoveCenter(Index, Layout.Jumps))
            Notice = TEXT("Jump detached because its section was removed.");
    }
    else Layout.Sketch.Edge(Path).RemoveAt(Index);
    Rebuild();
}

bool ACarpetEditor::CanDrive() const
{
    return !Board && !Stand && StartReady();
}

bool ACarpetEditor::StartReady() const
{
    return !Preview && Geometry.CanDrive() && (!TimingLoop || !TimingLoop->OverlapCount) && DriveCheck.Problem.IsEmpty() &&
        JumpCheck.Problem.IsEmpty() && !JumpCheck.bStartBlocked && BuggyClass && VehicleInput;
}

bool ACarpetEditor::Drive()
{
    if (!CanDrive()) return false;
    if (!BeginDrive(Layout.Sketch)) return false;
    if (TimingLoop)
    {
        auto* DriveComponent = Buggy->FindComponentByClass<UBuggyDrive>();
        if (!DriveComponent) { ReturnToEditor(); return false; }
        Clock.Start(*TimingLoop, Geometry);
        PhysicsStart.Reset();
        WorldStart = GetWorld()->GetTimeSeconds();
        Summary.Reset();
        ActiveRun = NewObject<UPracticeRun>(this);
        ActiveRun->Begin(Layout, DriveComponent->StartTiming());
        ActiveRun->SetupFields = DriveComponent->AppliedSetupSnapshot();
        ActiveRun->MarshalDelay = Delay;
    }
    return true;
}

bool ACarpetEditor::SetLapRange(double Minimum, double Maximum)
{
    const FPracticeRange Range{Minimum, Maximum};
    if (Stand || Preview || !Range.IsValid()) return false;
    BeginEdit();
    Layout.Sketch.LapRange = Range;
    return true;
}

bool ACarpetEditor::PlaceTimingLoop(FVector2D Position, bool bReverse)
{
    return EditTimingLine(Position, [bReverse](FCarpetSketch& Sketch, double Key) {
        Sketch.bTimingLoop = true;
        Sketch.bReverseLoop = bReverse;
        Sketch.LoopKey = Key;
    });
}

void ACarpetEditor::ReverseTimingLoop()
{
    if (Stand || Preview || !TimingLoop) return;
    BeginEdit();
    Layout.Sketch.bReverseLoop = !Layout.Sketch.bReverseLoop;
    Rebuild();
}

int32 ACarpetEditor::PlaceSectorLine(FVector2D Position)
{
    const bool Placed = EditTimingLine(Position, [](FCarpetSketch& Sketch, double Key) {
        Sketch.SectorKeys.Add(Key);
    });
    return Placed ? SectorLineCount()-1 : INDEX_NONE;
}

bool ACarpetEditor::MoveSectorLine(int32 Index, FVector2D Position, bool bBegin)
{
    if (!Layout.Sketch.SectorKeys.IsValidIndex(Index)) return false;
    return EditTimingLine(Position, [Index](FCarpetSketch& Sketch, double Key) {
        Sketch.SectorKeys[Index] = Key;
    }, bBegin);
}

bool ACarpetEditor::EditTimingLine(FVector2D Position, TFunctionRef<void(FCarpetSketch&, double)> Edit, bool bBegin)
{
    if (Stand || Preview || Position.ContainsNaN() || !Layout.Sketch.bClosed ||
        !Geometry.Problem.IsEmpty() || !Geometry.InLane(Position, true)) return false;
    auto Candidate = Layout.Sketch;
    Edit(Candidate, FPracticeCourse{Layout,Geometry}.NearestKey(Position));
    const auto Lines = FTimingLoop::Resolve(Candidate, Geometry);
    if (!Lines || (Lines->OverlapCount && (!TimingLoop || Lines->OverlapCount >= TimingLoop->OverlapCount)))
        return false;
    if (bBegin) BeginEdit();
    Layout.Sketch = MoveTemp(Candidate);
    Rebuild();
    return true;
}

bool ACarpetEditor::DeleteSectorLine(int32 Index)
{
    if (Stand || Preview || !Layout.Sketch.SectorKeys.IsValidIndex(Index)) return false;
    BeginEdit();
    Layout.Sketch.SectorKeys.RemoveAt(Index);
    if (Overlay) Overlay->ResetSelection();
    Rebuild();
    return true;
}

void ACarpetEditor::DeleteTimingLoop()
{
    if (Stand || Preview || !Layout.Sketch.bTimingLoop) return;
    BeginEdit();
    Layout.Sketch.ClearLoop();
    if (Overlay) Overlay->ResetSelection();
    Rebuild();
}

void ACarpetEditor::UpdateTiming()
{
    if (!ActiveRun || !IsValid(Buggy)) return;
    auto* DriveComponent = Buggy->FindComponentByClass<UBuggyDrive>();
    if (!DriveComponent) return;
    for (auto Sample : DriveComponent->TakeTimingSamples())
    {
        if (ActiveRun->IsEnded() || RecoveryPose) break;
        if (!PhysicsStart) PhysicsStart = Sample.Time;
        Sample.Time -= PhysicsStart.GetValue();
        Clock.Step(Sample, {Layout,Geometry}, *ActiveRun);
    }
}

FString ACarpetEditor::PracticeStatus() const
{
    if (Straight && IsValid(Buggy))
    {
        auto Pass=Buggy->FindComponentByClass<UBuggyDrive>()->PassStatus();
        const TCHAR* Goal=Pass.mode==B74::Acceleration?TEXT("Drive to 10 m"):
            Pass.mode==B74::Braking?TEXT("Auto brake at 7 m"):TEXT("Auto coast at 7 m");
        return FString::Printf(TEXT("%s   %.2f m   %.2f m/s"),Goal,Pass.lastX,Pass.lastSpeed);
    }
    if (!ActiveRun) return Practice!=INDEX_NONE ? TEXT("Section practice · Untimed") : FString();
    if (!Notice.IsEmpty() && ActiveRun->IsEnded()) return Notice;
    const double Now = GetWorld()->GetTimeSeconds();
    const FString State = Clock.Status(Now-WorldStart, *ActiveRun);
    if (!RecoveryPose) return State + RecoveryNotice;
    return State + (Now < ReleaseTime ? FString::Printf(TEXT("   Marshal %.1f s"), ReleaseTime-Now) :
        FString(TEXT("   Release controls to resume")));
}

bool ACarpetEditor::EndRun()
{
    if (!ActiveRun) return true;
    if (!ActiveRun->IsEnded())
    {
        UpdateTiming();
        Clock.Finish(*ActiveRun, GetWorld()->GetTimeSeconds()-WorldStart);
    }
    if (!UGameplayStatics::SaveGameToSlot(ActiveRun, ActiveRun->Slot(), 0))
    {
        Notice = TEXT("Run save failed. Check free space and retry End Run.");
        return false;
    }
    SavedRun = ActiveRun->Slot();
    Summary = ActiveRun->Summary();
    ActiveRun = nullptr;
    Notice = TEXT("Run saved");
    return true;
}

bool ACarpetEditor::SpawnBuggy(const FCarpetSketch& S)
{
    // The measured straight is its own level. The hidden editor layout can
    // have a jump at the same XY, but its collision is disabled for this pass.
    const auto Height = Straight ? TOptional<double>(0.) : FJumpValidation::StartHeight(Layout, S);
    if (!Height) return false;
    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Buggy = GetWorld()->SpawnActor<APawn>(BuggyClass, FVector(S.Start, *Height + 1.1), FRotator(0, S.Yaw, 0), Spawn);
    return Buggy != nullptr;
}

bool ACarpetEditor::BeginDrive(const FCarpetSketch& Pose)
{
    if (!SpawnBuggy(Pose)) return false;
    const double HalfLong = Layout.Room.GetMax() / 2, HalfShort = Layout.Room.GetMin() / 2;
    const double Travel = HalfShort * .15;
    const double Setback = HalfShort + Travel + 45;
    const FVector Foot = Layout.Room.X >= Layout.Room.Y ? FVector(0, Setback, 0) : FVector(-Setback, 0, 0);
    Stand = GetWorld()->SpawnActor<ADriverStand>(Foot, (-Foot - FVector(0, 0, 170)).Rotation());
    if (!Stand)
    {
        Buggy->Destroy();
        Buggy = nullptr;
        return false;
    }
    Stand->TravelHalfExtent = FVector2D(HalfLong, Travel);
    Stand->Settings = Layout.Stand;
    Stand->StoreLayoutSettings = [this](const FStandSettings& Settings) { return StoreStand(Settings); };
    PossessBuggy();
    return true;
}

void ACarpetEditor::PossessBuggy()
{
    auto* System = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Player->GetLocalPlayer());
    System->AddMappingContext(VehicleInput, 0);
    System->AddMappingContext(Shortcuts, 110);
    Player->Possess(Buggy);
    if (auto* Controls = Buggy->FindComponentByClass<UBuggyDrive>()) AddTickPrerequisiteComponent(Controls);
    Player->SetViewTarget(Stand);
    Player->SetInputMode(FInputModeGameAndUI().SetHideCursorDuringCapture(false));
    Player->bShowMouseCursor = true;
    Overlay->SetDriving(true);
}

void ACarpetEditor::CompareLanding()
{
    if (!Layout.Jumps.IsValidIndex(Practice) || !IsValid(Buggy)) return;
    const auto* Drive=Buggy->FindComponentByClass<UBuggyDrive>();
    if (!Drive) return;
    const auto Result=Drive->LandingResult();
    if (!Result.landed || Result.elapsed<1.5)
    {
        LandingSummary=TEXT("No complete landing. Allow 1.5 seconds after touchdown.");
        return;
    }
    FString Jump;
    auto Profile=Layout.Jumps[Practice];
    Profile.Id.Invalidate(); // repeated installations generate new IDs
    FCarpetJump::StaticStruct()->ExportText(Jump,&Profile,nullptr,nullptr,PPF_None,nullptr);
    auto Hardware=B74Snapshot(Drive->AppliedSetup());
    const TArray<double> Values={Result.speed,Result.grip,Result.compression[0],Result.compression[1],
        Result.rebound,Result.hits,Result.peakG,Result.pitch,Result.recovery*1000,Result.settled*1000};
    const TCHAR* Labels[]={TEXT("Takeoff m/s"),TEXT("Grip"),TEXT("Front mm"),TEXT("Rear mm"),
        TEXT("Rebound mm"),TEXT("Bump stops"),TEXT("Peak g"),TEXT("Pitch °"),TEXT("Contact ms"),TEXT("Settle ms")};
    LandingSummary=TEXT("Landing · previous / current / Δ");
    for (int I=0;I<Values.Num();++I)
    {
        auto Show=[I](double V){return I>=8 && V<0?FString(TEXT("—")):FString::Printf(TEXT("%.2f"),V);};
        LandingSummary+=FString::Printf(TEXT("\n%s   "),Labels[I]);
        if (LastLanding.IsEmpty()) LandingSummary+=TEXT("— / ")+Show(Values[I]);
        else
        {
            LandingSummary+=Show(LastLanding[I])+TEXT(" / ")+Show(Values[I]);
            if (I<8 || (LastLanding[I]>=0 && Values[I]>=0))
                LandingSummary+=FString::Printf(TEXT(" / %+.2f"),Values[I]-LastLanding[I]);
        }
    }
    if (!LastLanding.IsEmpty())
    {
        if (Jump!=LastJump || FMath::Abs(Result.speed-LastLanding[0])>.05 || FMath::Abs(Result.grip-LastLanding[1])>.001)
            LandingSummary+=TEXT("\nJump, speed or grip differs");
        int Changes=0;
        for (const auto& Pair:Hardware)
            if (Pair.Value!=LastHardware.FindRef(Pair.Key))
            {
                ++Changes;
                LandingSummary+=TEXT("\n")+Pair.Key+TEXT(": ")+LastHardware.FindRef(Pair.Key)+TEXT(" → ")+Pair.Value;
            }
        if (Changes>1) LandingSummary+=TEXT("\nMultiple setup changes");
    }
    LastHardware=MoveTemp(Hardware);
    LastLanding=Values;
    LastJump=Jump;
}

void ACarpetEditor::ReturnToEditor()
{
    if (!Stand) return;
    const bool bTimed = ActiveRun != nullptr;
    if (!EndRun()) return;
    CompareLanding();
    if (!Straight && Practice==INDEX_NONE) RecordDrive();
    if (Straight) RecordPass();
    auto* System = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Player->GetLocalPlayer());
    System->RemoveMappingContext(VehicleInput);
    System->RemoveMappingContext(Shortcuts);
    Stand->Destroy();
    Stand = nullptr;
    Practice = INDEX_NONE;
    RecoveryPose.Reset();
    RecoveryNotice.Reset();
    Player->UnPossess();
    if (IsValid(Buggy)) Buggy->Destroy();
    Buggy = nullptr;
    if (Straight) UnloadStraight();
    Overlay->SetDriving(false);
    SetEditView();
    if (bTimed) Overlay->ShowSummary();
}

void ACarpetEditor::EndPlay(const EEndPlayReason::Type Reason)
{
    RemoveBoard();
    if (Straight) RecordPass();
    if (Stand)
    {
        if (auto* System = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Player->GetLocalPlayer()))
        {
            System->RemoveMappingContext(VehicleInput);
            System->RemoveMappingContext(Shortcuts);
        }
        Stand->Destroy();
    }
    if (Overlay && GetWorld()->GetGameViewport())
        GetWorld()->GetGameViewport()->RemoveViewportWidgetContent(Overlay.ToSharedRef());
    Overlay.Reset();
    Super::EndPlay(Reason);
}
