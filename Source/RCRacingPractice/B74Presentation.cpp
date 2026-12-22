#include "B74Presentation.h"
#include "BuggyDrive.h"
#include "B74Mass.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Engine/LocalPlayer.h"
#if WITH_EDITOR
#include "Slate/SceneViewport.h"
#endif
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Misc/PackageName.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
    const FName ChassisSocket(TEXT("Chassis"));
    constexpr const TCHAR* CornersByAxle[] = { TEXT("FL"), TEXT("FR"), TEXT("BL"), TEXT("BR") };

    // Parts share the chassis origin. Move a point in the reference mesh
    // to its new position after rotation about its own pivot.
    FTransform Pivot(const FVector& From, const FVector& To, const FQuat& Rotation)
    {
        return FTransform(Rotation, To - Rotation.RotateVector(From));
    }

    FVector Cm(B74::Point P) { return FVector(P.x,P.y,P.z)*.1; }
    FQuat Turn(const B74::Rotation& R) { return FQuat(Cm(R.axis)*10.,R.degrees*B74::Rad); }
    FTransform Rigid(const B74::Rotation& R,B74::Point Shift={})
    {
        return Pivot(Cm(R.origin),Cm(R.origin+Shift),Turn(R));
    }
    FTransform RigidRod(B74::Point A,B74::Point B,B74::Point NewA,B74::Point NewB)
    {
        return Pivot(Cm(A),Cm(NewA),FQuat::FindBetweenVectors(Cm(B-A),Cm(NewB-NewA)));
    }

    // A link's long axis runs across the car. Solve for the small lateral
    // scale needed to keep both ball ends seated on a linear Chaos suspension.
    FTransform LinkPose(const FVector& Base, const FVector& Tip, const FVector& Moved, double Roll = 0)
    {
        const FVector Rest = Tip - Base;
        const FVector Current = Moved - Base;
        const double LateralSquared = Current.SizeSquared() - Rest.X*Rest.X - Rest.Z*Rest.Z;
        const FVector Scale(1, FMath::Sqrt(FMath::Max(0., LateralSquared)) / FMath::Abs(Rest.Y), 1);
        const FQuat Swing = FQuat::FindBetweenVectors(Rest * Scale, Current);
        const FQuat Rotation = FQuat(Current.GetSafeNormal(), Roll) * Swing;
        return FTransform(Rotation, Base - Rotation.RotateVector(Base * Scale), Scale);
    }
}

void UB74PresentationSubsystem::PlayerControllerChanged(APlayerController* NewController)
{
    if (Controller.IsValid())
        Controller->OnPossessedPawnChanged.RemoveDynamic(this, &UB74PresentationSubsystem::OnPawnChanged);
    Controller = NewController;
    if (NewController)
        NewController->OnPossessedPawnChanged.AddDynamic(this, &UB74PresentationSubsystem::OnPawnChanged);
    OnPawnChanged(nullptr, NewController ? NewController->GetPawn() : nullptr);
}

void UB74PresentationSubsystem::Deinitialize()
{
    PlayerControllerChanged(nullptr);
    Super::Deinitialize();
}

void UB74PresentationSubsystem::OnPawnChanged(APawn* Previous, APawn* Current)
{
    if (Active.IsValid()) Active->DestroyComponent();
    Active.Reset();
    if (!Current || !Controller.IsValid()) return;
    auto* Mesh = Cast<USkeletalMeshComponent>(Current->GetRootComponent());
    if (!Mesh || !Mesh->GetSkeletalMeshAsset() ||
        Mesh->GetSkeletalMeshAsset()->GetPathName() != TEXT("/Game/ClubCircuit/B74/SK_B74.SK_B74")) return;
    auto* Presentation = NewObject<UB74PresentationComponent>(Current);
    Presentation->Player = Controller;
    Active = Presentation;
    Presentation->RegisterComponent();
}

UB74PresentationComponent::UB74PresentationComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bTickEvenWhenPaused = true;
    PrimaryComponentTick.TickGroup = TG_PostPhysics;

    // Explicit soft references keep the pieces available to the cooker while
    // allowing the template car and the editor to start without loading them.
    auto Reference = [this](const FString& Group)
    {
        FSoftObjectPath Path(FString::Printf(
            TEXT("/Game/ClubCircuit/B74/Hero/Meshes/SM_B74_%s.SM_B74_%s"), *Group, *Group));
        if (HasAnyFlags(RF_ClassDefaultObject)) Path.PostLoadPath(nullptr);
        Catalog.Add(FName(*Group), TSoftObjectPtr<UStaticMesh>(Path));
    };
    for (const TCHAR* Name : { TEXT("Chassis"), TEXT("Electronics"), TEXT("Battery"), TEXT("PackLeads"), TEXT("ShellCustom"),
            TEXT("Outdrive_F"), TEXT("Outdrive_B"), TEXT("Spacer"), TEXT("LinkMount_BL"), TEXT("LinkMount_BR"),
            TEXT("Plate_FL"), TEXT("Plate_FR"), TEXT("PlateStud_FL"), TEXT("PlateStud_FR"), TEXT("RackStud_FL"), TEXT("RackStud_FR"),
            TEXT("Horn"), TEXT("HornBall"), TEXT("ServoLink"), TEXT("CrankL"), TEXT("CrankR"),
            TEXT("Rack"), TEXT("Caster_FL"), TEXT("Caster_FR"), TEXT("WingCustom"), TEXT("ShellStock"), TEXT("WingStock"), TEXT("Tie_FL"), TEXT("Tie_FR") })
        Reference(Name);
    for (const TCHAR* Corner : CornersByAxle)
        for (const TCHAR* Group : { TEXT("Wheel"), TEXT("Arm"), TEXT("Hub"), TEXT("Link"),
                TEXT("Shaft"), TEXT("Spring"), TEXT("Shock"), TEXT("Rod"), TEXT("Collar"),
                TEXT("Axle"), TEXT("Stud"), TEXT("Nut"), TEXT("OuterStud") })
            Reference(FString::Printf(TEXT("%s_%s"), Group, Corner));
}

bool UB74PresentationComponent::BuildParts(USceneComponent* Parent,FName Socket)
{
    // Never hide the original mesh unless all pieces have been imported.
    for (const auto& Entry : Catalog)
    {
        if (!FPackageName::DoesPackageExist(Entry.Value.GetLongPackageName()) || !Entry.Value.LoadSynchronous())
        {
            UE_LOG(LogTemp, Warning, TEXT("B74 missing %s. Keeping the original mesh."), *Entry.Key.ToString());
            SetComponentTickEnabled(false);
            return false;
        }
    }
    for (const auto& Entry : Catalog)
    {
        FName Name(*(TEXT("B74_") + Entry.Key.ToString()));
        if (FindObjectFast<UObject>(GetOwner(), Name))
            Name = MakeUniqueObjectName(GetOwner(), UStaticMeshComponent::StaticClass(), Name);
        UStaticMeshComponent* Part = Entry.Key==TEXT("Spacer") ?
            NewObject<UInstancedStaticMeshComponent>(GetOwner(),Name) : NewObject<UStaticMeshComponent>(GetOwner(), Name);
        Part->SetupAttachment(Parent, Socket);
        Part->SetMobility(EComponentMobility::Movable);
        Part->SetStaticMesh(Entry.Value.Get());
        Part->SetCanEverAffectNavigation(false);
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Part->SetGenerateOverlapEvents(false);
        if (Entry.Key == TEXT("Electronics") || Entry.Key==TEXT("PackLeads")) Part->SetCullDistance(210.f);
        Part->RegisterComponent();
        Parts.Add(Entry.Key, Part);
    }
    for (int32 i = 0; i < 4; ++i)
    {
        const FString Suffix = FString(TEXT("_")) + CornersByAxle[i];
        auto Part = [&](const TCHAR* Group) { return Parts.FindChecked(FName(*(Group + Suffix))).Get(); };
        Corners[i] = { FName(*(TEXT("Phys_Wheel") + Suffix)), Part(TEXT("Wheel")), Part(TEXT("Arm")),
            Part(TEXT("Hub")), Part(TEXT("Link")), Part(TEXT("Shaft")), Part(TEXT("Spring")),
            Part(TEXT("Shock")), Part(TEXT("Rod")), Part(TEXT("Collar")), i < 2 ? Part(TEXT("Tie")) : nullptr,
            Part(TEXT("Axle")), Part(TEXT("Stud")), Part(TEXT("Nut")), Part(TEXT("OuterStud")),
            i<2?Part(TEXT("RackStud")):nullptr, i<2?Part(TEXT("Plate")):nullptr,
            i<2?Part(TEXT("PlateStud")):nullptr, i>=2?Part(TEXT("LinkMount")):nullptr };
    }
    return true;
}

void UB74PresentationComponent::PlacePack(const B74::Power& Power)
{
    auto* Pack=Parts.FindChecked(TEXT("Battery")).Get();
    Pack->SetRelativeLocation(FVector(.1*Power.battery.offset,0,0));
    // Scale along X about the fixed ESC solder cups, keeping both plugs attached.
    double Scale=1-Power.battery.offset/(211.95-154.6);
    Parts.FindChecked(TEXT("PackLeads"))->SetRelativeTransform(FTransform(FQuat::Identity,
        FVector((211.95-172.565)*.1*(1-Scale),0,0),FVector(Scale,1,1)));
    for (int I=0;I<4;++I)
    {
        const auto& Tile=Power.weights[I];
        FName Key(*FString::Printf(TEXT("Ballast%d"),I));
        auto* Mesh=Parts.FindRef(Key).Get();
        if (!Tile.grams)
        {
            if (Mesh) { Mesh->DestroyComponent(); Parts.Remove(Key); }
            continue;
        }
        if (!Mesh)
        {
            Mesh=NewObject<UStaticMeshComponent>(GetOwner());
            Mesh->SetupAttachment(Pack);
            Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube")));
            Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Mesh->RegisterComponent();
            Parts.Add(Key,Mesh);
        }
        auto P=B74::TileCenter(Power,Tile);
        Mesh->SetRelativeLocation(FVector(P.x-Power.battery.offset,P.y,P.z)*.1);
        Mesh->SetRelativeScale3D(FVector(12,10,Tile.Height())*.001);
    }
}

void UB74PresentationComponent::ShowPose(const B74::Pose& Pose,const B74::SuspensionSetup& Settings,bool Shell)
{
    PresentedSampleTime=-1;
    bShellOn=Shell;
    FitBodywork();
    PoseRig(Pose,Settings,true);
}

void UB74PresentationComponent::BeginPlay()
{
    Super::BeginPlay();
    auto* Driver = Cast<USkeletalMeshComponent>(GetOwner()->GetRootComponent());
    if (!Driver || !Player.IsValid()) return;

    if (!BuildParts(Driver,ChassisSocket)) return;
    Source = Driver;
    Drive = GetOwner()->FindComponentByClass<UBuggyDrive>();
    if (Drive.IsValid()) PlacePack(Drive->AppliedSetup().power);
    bSourceHidden = Driver->bHiddenInGame;
    bSourceShadow = Driver->bCastHiddenShadow;
    PreviousAnimationTick = Driver->VisibilityBasedAnimTickOption;
    Driver->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
    Driver->SetCastHiddenShadow(false);
    Driver->SetHiddenInGame(true, false);
    AddTickPrerequisiteComponent(Driver);

    UpdateRig();
    FitBodywork();

    Controls = NewObject<UEnhancedInputComponent>(Player.Get());
    Controls->Priority = 120;
    Controls->RegisterComponent();
    Keys = NewObject<UInputMappingContext>(this);
    auto Bind = [this](FKey Key, void (UB74PresentationComponent::*Callback)())
    {
        UInputAction* Action = NewObject<UInputAction>(Keys);
        Action->bTriggerWhenPaused = true;
        Keys->MapKey(Action, Key);
        Controls->BindAction(Action, ETriggerEvent::Started, this, Callback);
    };
    Bind(EKeys::K, &UB74PresentationComponent::ToggleSteering);
    Bind(EKeys::I, &UB74PresentationComponent::ToggleInspection);
    Bind(EKeys::B, &UB74PresentationComponent::ToggleShell);
    Bind(EKeys::V, &UB74PresentationComponent::ToggleAero);
    Bind(EKeys::MouseScrollUp, &UB74PresentationComponent::ZoomIn);
    Bind(EKeys::MouseScrollDown, &UB74PresentationComponent::ZoomOut);
    Player->PushInputComponent(Controls);
    if (auto* Input = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Player->GetLocalPlayer()))
        Input->AddMappingContext(Keys, 120);
#if WITH_EDITOR
    // Offscreen PIE defaults to the desktop work area, even with -ResX/-ResY.
    if (FParse::Param(FCommandLine::Get(), TEXT("B74Benchmark")))
        if (auto* Client = GetWorld()->GetGameViewport())
            if (FSceneViewport* Viewport = Client->GetGameViewport())
                Viewport->SetFixedViewportSize(2560, 1440);
#endif
}

void UB74PresentationComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    ExitInspection();
    if (SteeringPanel) ToggleSteering();
    if (IsValid(Controls))
    {
        if (Player.IsValid())
        {
            Player->PopInputComponent(Controls);
            if (auto* Input = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Player->GetLocalPlayer()))
                Input->RemoveMappingContext(Keys);
        }
        Controls->DestroyComponent();
    }
    if (Source.IsValid())
    {
        Source->VisibilityBasedAnimTickOption = PreviousAnimationTick;
        Source->SetCastHiddenShadow(bSourceShadow);
        Source->SetHiddenInGame(bSourceHidden, false);
    }
    for (auto& Entry : Parts)
        if (IsValid(Entry.Value)) Entry.Value->DestroyComponent();
    Parts.Reset();
    Super::EndPlay(Reason);
}

void UB74PresentationComponent::FitBodywork()
{
    for (const auto& Piece : Parts)
    {
        const FName Name = Piece.Key;
        const bool bShow = Name == TEXT("ShellCustom") ? bShellOn && bCustomAero :
            Name == TEXT("ShellStock") ? bShellOn && !bCustomAero :
            Name == TEXT("WingCustom") ? bCustomAero :
            Name == TEXT("WingStock") ? !bCustomAero : true;
        Piece.Value->SetHiddenInGame(!bShow);
        Piece.Value->SetForcedLodModel(bInspecting ? 1 : 0);
    }
}

void UB74PresentationComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* Tick)
{
    Super::TickComponent(DeltaTime, TickType, Tick);
    if (!Source.IsValid() || !Player.IsValid()) return;
    if (!bInspecting)
    {
        UpdateRig();
        if (SteeringPanel) UpdateSetup();
        return;
    }
    if (!GetWorld()->IsPaused() || Player->GetViewTarget() != Camera.Get())
    {
        ExitInspection();
        return;
    }
    if (Player->IsInputKeyDown(EKeys::LeftMouseButton))
    {
        float DX, DY;
        Player->GetInputMouseDelta(DX, DY);
        if (DX || DY) Orbit(-DX * 3.f, DY * 3.f, 0);
    }
}

void UB74PresentationComponent::UpdateRig()
{
    const auto Frame=Drive.IsValid()?Drive->SteeringFrame():FB74Frame{};
    PoseRig(Frame.Pose,Frame.Setup.suspension,Frame.bValid);
    PresentedSampleTime=Frame.SampleTime;
}

void UB74PresentationComponent::PoseRig(const B74::Pose& P,const B74::SuspensionSetup& Settings,bool bSolved)
{
    if (bSolved)
    {
        auto Set=[&](FName Name,const FTransform& Pose) { Parts.FindChecked(Name)->SetRelativeTransform(Pose); };
        Set(TEXT("Horn"),Rigid(P.horn));
        Set(TEXT("HornBall"),Pivot(Cm(B74::Ball),Cm(P.hornBall),Turn(P.horn)));
        Set(TEXT("ServoLink"),RigidRod(B74::Ball,B74::InputBall,P.hornBall,P.inputBall));
        Set(TEXT("CrankL"),Rigid(P.crank[0]));
        Set(TEXT("CrankR"),Rigid(P.crank[1]));
        Set(TEXT("Rack"),Rigid(P.rack,P.rackShift));
        Set(TEXT("Outdrive_F"),FTransform(Cm(Settings.Differential(0)-B74::Outdrive(0))));
        Set(TEXT("Outdrive_B"),FTransform(Cm(Settings.Differential(2)-B74::Outdrive(2))));
        auto* Rings=CastChecked<UInstancedStaticMeshComponent>(Parts.FindChecked(TEXT("Spacer")).Get());
        int Index=0;
        for (int I=0; I<2; ++I)
            Set(I?TEXT("Caster_FR"):TEXT("Caster_FL"),Rigid(P.front[I].camber,P.front[I].travel));
        for (int I=0;I<4;++I) Corners[I].FitStuds(I,P,Settings,*Rings,Index);
        while (Rings->GetInstanceCount()>Index) Rings->RemoveInstance(Rings->GetInstanceCount()-1);
    }
    for (int32 i = 0; i < 4; ++i)
    {
        FTransform Pose=FTransform::Identity;
        if (Source.IsValid()) Pose=Source->GetSocketTransform(Corners[i].Socket).GetRelativeTransform(Source->GetSocketTransform(ChassisSocket));
        Corners[i].Update(Pose,i,bSolved?&P.Wheel(i):nullptr,Settings);
    }
}

void UB74PresentationComponent::FCorner::FitStuds(int Index,const B74::Pose& Pose,const B74::SuspensionSetup& Settings,
    UInstancedStaticMeshComponent& Rings,int& Count) const
{
    // A 31382 is authored from Z=0 to 1 mm. Scale one instance to the
    // stack's height and anchor its top at the shoulder of the stud.
    auto Stack=[&](B74::Point End,B74::Point Axis,double Height)
    {
        if (Height<=0) return;
        FTransform Ring(FQuat::FindBetweenNormals(FVector::UpVector,Cm(Axis)*10.),
            Cm(End-Axis*Height),FVector(1,1,Height));
        FTransform Old;
        if (!Rings.GetInstanceTransform(Count,Old,false)) Rings.AddInstance(Ring);
        else if (!Ring.Equals(Old)) Rings.UpdateInstanceTransform(Count,Ring,false,true);
        ++Count;
    };
    const bool Front=Index<2;
    const auto& W=Settings.geometry.wheel[Index];
    const auto& U=Pose.Wheel(Index);
    const auto Ref=B74::Suspension(Index);
    const auto Inner=Settings.Mount(Index);
    const auto InnerAxis=(Front?B74::StudAxis:B74::X*(-1.))*(W.reverseInner?-1.:1.);
    const double InnerStack=Front?Settings.front[Index].washers:W.innerSpace;
    Stud->SetRelativeTransform(FTransform(Cm(Inner-Ref.base)));
    Nut->SetRelativeTransform(FTransform(Cm(Inner-Ref.base-InnerAxis*InnerStack)));
    Stack(Inner-InnerAxis*4.65,InnerAxis,InnerStack);

    const auto Outer=U.Carrier(Settings.Resolve(Index).upper);
    const FQuat HubTurn=Turn(U.steer)*Turn(U.camber);
    const FQuat StudTurn=Front?Turn(U.camber):HubTurn;
    const auto Axis=U.camber.Vector(Settings.OuterAxis(Index));
    const auto OuterAxis=(Front?Axis:U.steer.Vector(Axis))*(W.reverseOuter?-1.:1.);
    OuterStud->SetRelativeTransform(Pivot(Cm(Ref.upper),Cm(Outer),StudTurn));
    Stack(Outer-OuterAxis*4.65,OuterAxis,W.outerSpace);
    if (Front)
    {
        const auto& S=B74::Sides[Index];
        const auto Ball=U.Hub(Settings.PlateBall(Index));
        const auto PlateAxis=U.steer.Vector(Axis)*(W.reversePlate?-1.:1.);
        Plate->SetRelativeTransform(Pivot(Cm(S.outer),Cm(Ball-PlateAxis*W.plateSpace),HubTurn));
        PlateStud->SetRelativeTransform(Pivot(Cm(S.outer),Cm(Ball),HubTurn));
        RackStud->SetRelativeTransform(Pivot(Cm(S.inner),Cm(U.inner),Turn(Pose.rack)));
        Stack(Ball-PlateAxis*4.65,PlateAxis,W.plateSpace);
        const auto RackAxis=B74::Z*(W.reverseRack?1.:-1.);
        Stack(U.inner-RackAxis*4.65,RackAxis,W.rackSpace);
    }
    else
    {
        const auto Shift=Settings.LinkMountShift(Index);
        LinkMount->SetRelativeTransform(FTransform(HubTurn,Cm(U.Hub(Shift))));
        const auto Inboard=Settings.LinkMountAxis(Index);
        const auto Direction=U.steer.Vector(U.camber.Vector(Inboard));
        constexpr B74::Point Seats[][2]={
            {B74::CAD(-90.661,37.422,31.779),B74::CAD(-91.438,22.952,31.274)},
            {B74::CAD(90.654,37.250,31.779),B74::CAD(91.394,22.778,31.274)}
        };
        for (const auto Base:Seats[Index-2])
            Stack(U.Hub(Base+Inboard*W.linkSpace),Direction,W.linkSpace);
    }
}

void UB74PresentationComponent::FCorner::Update(const FTransform& WheelPose,int Index,const B74::Upright* Solved,const B74::SuspensionSetup& Settings) const
{
    const bool bFront=Index<2;
    const double Side=Index%2?1.:-1.;
    // CAD coordinates in mm. +Y is forward in the assembly. Use the measured
    // pivots on the reference chassis and animate only the presentation layer.
    auto CAD = [Side](double X, double Y, double Z)
    {
        return FVector(Y - 172.565, X * Side, Z + 8.5) * .1;
    };
    const FVector Center(bFront ? 14.15 : -14.15, (bFront ? 11.715 : 10.43) * Side, 3.25);
    const FVector Travel = Solved ? Cm(Solved->center)-Center : WheelPose.GetTranslation()-Center;
    const FQuat Steer = Solved ? Turn(Solved->steer)*Turn(Solved->camber) : FQuat::Identity;
    const FQuat Bone=WheelPose.GetRotation();
    const FVector Axis=Bone.GetAxisY();
    const FQuat Spin=Solved ? Steer*FQuat(FVector::UpVector,-FMath::Atan2(-Axis.X,Axis.Y))*Bone : Bone;
    // A scene component stores the relative rotation as an FRotator.
    // Near ±90° pitch that conversion snaps the spinning wheel upright.
    // Pivot around the hub using the same rotation the component will show.
    Wheel->SetRelativeTransform(Pivot(Center,Center+Travel,Spin.Rotator().Quaternion()));
    // Hex and axle adjustments move the wheel within the upright. Transform
    // the authored hub from its own attachment points, not the tire center.
    const FTransform Upright=Solved?FTransform(Steer,Cm(Solved->Hub({}))):Pivot(Center,Center+Travel,Steer);
    Hub->SetRelativeTransform(Upright);
    const auto AxleShift=B74::Z*(Settings.geometry.wheel[Index].axle-3);
    Axle->SetRelativeTransform(FTransform(Steer,Upright.TransformPosition(Cm(AxleShift))));

    const auto G=B74::Suspension(Index);
    const FVector Inner=Cm(G.hinge),Outer=Cm(G.lower),Pin=Cm(G.pin)*10.;
    const FVector Lever = FVector::VectorPlaneProject(Outer - Inner, Pin);
    const FVector MovedLever = FVector::VectorPlaneProject(Outer + Travel - Inner, Pin);
    const FQuat Swing = FQuat::FindBetweenVectors(Lever, MovedLever);
    const auto Fitted=Settings.Resolve(Index);
    const FTransform ArmPose = Solved ? Pivot(Cm(Fitted.installation.origin),Cm(Fitted.hinge),
        Turn(Solved->arm)*Turn(Fitted.installation)) : Pivot(Inner, Inner, Swing);
    Arm->SetRelativeTransform(ArmPose);

    const FVector Outdrive=Cm(B74::Outdrive(Index)),Knuckle=Cm(B74::AxleJoint(Index));
    const double Roll = (Steer.Inverse() * Spin).GetTwistAngle(FVector::RightVector);
    const FVector LinkTip=Cm(G.upper);
    if (Solved)
    {
        const auto Joints=B74::FittedShaft(Index,Settings,*Solved);
        const FVector Offset=Cm(Joints.inner)-Outdrive;
        auto ShaftPose=LinkPose(Outdrive,Knuckle,Cm(Joints.outer)-Offset,Joints.ShaftRoll(Roll*Side));
        ShaftPose.AddToTranslation(Offset);
        Shaft->SetRelativeTransform(ShaftPose);
        FVector Shift=Cm(Settings.Mount(Index)-G.base);
        auto LinkTransform=LinkPose(Cm(G.base),LinkTip,Cm(Solved->Carrier(Fitted.upper))-Shift);
        LinkTransform.AddToTranslation(Shift);
        Link->SetRelativeTransform(LinkTransform);
        if (bFront)
        {
            const auto& S=B74::Sides[Index];
            const auto RackOffset=Cm(Solved->inner-S.inner);
            auto TiePose=LinkPose(Cm(S.inner),Cm(S.outer),Cm(Solved->Hub(Settings.PlateBall(Index)))-RackOffset);
            TiePose.AddToTranslation(RackOffset);
            Tie->SetRelativeTransform(TiePose);
        }
    }
    else
    {
        Shaft->SetRelativeTransform(LinkPose(Outdrive,Knuckle,Upright.TransformPosition(Knuckle),Roll*Side));
        Link->SetRelativeTransform(LinkPose(Cm(G.base),LinkTip,LinkTip+Travel));
    }

    const FVector Top = bFront ? CAD(26., 316.65, 60.83) : CAD(33.60, 51.98, 62.74);
    const FVector Bottom = bFront ? CAD(60.9, 333.65, 9.66) : CAD(72.05, 46.44, 8.42);
    const auto& Package=Settings.shocks[Index/2];
    const auto Anchor=Package.Anchors(Index,Fitted);
    const FVector Mount=Cm(Anchor.top);
    const FVector Foot = Solved?Cm(Solved->arm.Move(Anchor.foot)):ArmPose.TransformPosition(Cm(Anchor.foot));
    const FQuat Lean = FQuat::FindBetweenVectors(Bottom - Top, Foot - Mount);
    const FTransform Barrel = Pivot(Top, Mount, Lean);
    const FTransform Plunger = Pivot(Bottom, Foot, Lean);
    Shock->SetRelativeTransform(Barrel);
    Rod->SetRelativeTransform(Plunger);

    // Springs are exported on local Z about their midpoints. Only the coil
    // pitch changes between the fixed preload collar and the moving cup.
    const FVector Upper = bFront ? CAD(37.62, 322.36, 43.76) : CAD(45.91, 50.26, 45.35);
    const FVector Lower = bFront ? CAD(46.79, 326.86, 30.35) : CAD(64.71, 47.62, 18.79);
    FTransform Seat=Barrel;
    Seat.AddToTranslation((Foot-Mount).GetSafeNormal()*(.1*Settings.corner[Index].collar));
    Collar->SetRelativeTransform(Seat);
    const FVector A = Seat.TransformPosition(Upper);
    const FVector B = Plunger.TransformPosition(Lower)+(Mount-Foot).GetSafeNormal()*(.1*(Package.cup+Package.eyelet-(bFront?2:0)));
    const FVector Scale(1., 1., (A-B).Size() / (bFront ? 1.686 : 3.264));
    Spring->SetRelativeTransform(FTransform(FQuat::FindBetweenVectors(FVector::UpVector, A-B), (A+B)*.5, Scale));
}

void UB74PresentationComponent::ToggleInspection()
{
    if (SteeringPanel) return;
    if (bInspecting)
    {
        ExitInspection();
        return;
    }
    if (!Player.IsValid() || !Source.IsValid() || GetWorld()->IsPaused() ||
        Source->GetComponentVelocity().SizeSquared() > 9.) return;

    // The orbit camera is independent of the vehicle camera and the stand.
    // Pause the solo simulation so inspection cannot affect the next pass.
    Camera = GetWorld()->SpawnActor<ACameraActor>();
    if (!Camera.IsValid()) return;
    if (!Player->SetPause(true))
    {
        Camera->Destroy();
        return;
    }
    bInspecting = true;
    bPreviousMoveableCamera = GetWorld()->bIsCameraMoveableWhenPaused;
    GetWorld()->bIsCameraMoveableWhenPaused = true;
    PreviousView = Player->GetViewTarget();
    Controls->bBlockInput = true;
    auto* Lens = Camera->GetCameraComponent();
    Lens->SetConstraintAspectRatio(false);
    Lens->bOverrideAspectRatioAxisConstraint = true;
    Lens->SetAspectRatioAxisConstraint(AspectRatio_MaintainXFOV);
    Player->SetViewTarget(Camera.Get());
    Orbit(0, 0, 0);
    FitBodywork();

    if (auto* Viewport = GetWorld()->GetGameViewport())
    {
        const TWeakObjectPtr<UB74PresentationComponent> Vehicle(this);
        SAssignNew(Overlay, SVerticalBox)
        .Visibility(EVisibility::HitTestInvisible)
        + SVerticalBox::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(0, 0, 0, 28)
        [
            SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
            .BorderBackgroundColor(FLinearColor(.012f, .019f, .027f, .93f))
            .Padding(FMargin(20, 11))
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 22, 0)
                [
                    SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
                    .ColorAndOpacity(FLinearColor(.31f, .84f, 1.f))
                    .Text_Lambda([Vehicle]
                    {
                        if (!Vehicle.IsValid()) return FText();
                        return FText::FromString(Vehicle->bCustomAero ? TEXT("B74.2   /   SWITCHBACK")
                                                                      : TEXT("B74.2   /   STOCK"));
                    })
                ]
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                [
                    SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
                    .Text_Lambda([Vehicle]
                    {
                        const bool bFitted = Vehicle.IsValid() && Vehicle->bShellOn;
                        return FText::FromString(FString::Printf(
                            TEXT("Drag   Orbit      Scroll   Zoom      B   %s      V   Swap kit      I   Resume"),
                            bFitted ? TEXT("Remove shell") : TEXT("Fit shell")));
                    })
                ]
            ]
        ];
        Viewport->AddViewportWidgetContent(Overlay.ToSharedRef(), 20);
    }
}

void UB74PresentationComponent::Orbit(float YawDelta, float PitchDelta, float ZoomSteps)
{
    if (!bInspecting || !Camera.IsValid() || !Source.IsValid() || !Player.IsValid()) return;
    Azimuth = FRotator::NormalizeAxis(Azimuth + YawDelta);
    Elevation = FMath::Clamp(Elevation + PitchDelta, 3.f, 89.f);
    Distance = FMath::Clamp(Distance * FMath::Pow(.88f, ZoomSteps), 22.f, 125.f);

    const FTransform Chassis = Source->GetSocketTransform(ChassisSocket);
    const FVector Target = Chassis.TransformPosition(FVector(-.8, 0., 2.8));
    const FVector Direction = Chassis.TransformVectorNoScale(FRotator(Elevation, Azimuth, 0).Vector());
    // Keep the near plane clear of the closest tire. Use optical zoom for
    // the final few steps so close-ups do not slice through the car.
    // Allow for the full wheelbase in overhead views and ultrawide windows.
    int32 Width, Height;
    Player->GetViewportSize(Width, Height);
    const float Aspect = FMath::Max(1.f, (9.f * Width) / (16.f * FMath::Max(1, Height)));
    const float Lift = FMath::Sin(FMath::DegreesToRadians(Elevation));
    const float FramedDistance = Distance * Aspect * (1.f + .4f * Lift * Lift * Lift);
    const float Radius = FMath::Max(39.f, FramedDistance);
    Camera->GetCameraComponent()->SetFieldOfView(40.f * FramedDistance / Radius);
    Camera->SetActorLocationAndRotation(Target + Direction * Radius, (-Direction).Rotation());
    if (!Player->ShouldPerformFullTickWhenPaused()) Player->UpdateCameraManager(0);
}

void UB74PresentationComponent::ToggleAero()
{
    if (!bInspecting) return;
    bCustomAero = !bCustomAero;
    FitBodywork();
}

void UB74PresentationComponent::ToggleShell()
{
    if (!bInspecting) return;
    bShellOn = !bShellOn;
    FitBodywork();
}

void UB74PresentationComponent::ExitInspection()
{
    if (!bInspecting) return;
    bInspecting = false;
    bShellOn = true;
    if (IsValid(Controls)) Controls->bBlockInput = false;
    if (Overlay && GetWorld()->GetGameViewport())
        GetWorld()->GetGameViewport()->RemoveViewportWidgetContent(Overlay.ToSharedRef());
    Overlay.Reset();
    GetWorld()->bIsCameraMoveableWhenPaused = bPreviousMoveableCamera;
    if (Player.IsValid())
    {
        if (Player->GetViewTarget() == Camera.Get())
            Player->SetViewTarget(PreviousView.IsValid() ? PreviousView.Get() : GetOwner());
        Player->SetPause(false);
    }
    if (Camera.IsValid()) Camera->Destroy();
    Camera.Reset();
    PreviousView.Reset();
    FitBodywork();
}

void UB74PresentationComponent::ToggleSteering()
{
    if (SteeringPanel)
    {
        if (auto* Viewport=GetWorld()->GetGameViewport())
            Viewport->RemoveViewportWidgetContent(SteeringPanel.ToSharedRef());
        SteeringPanel.Reset();
        if (Player.IsValid() && Player->GetViewTarget()==SteeringCamera.Get())
            Player->SetViewTarget(BeforeSteering.IsValid()?BeforeSteering.Get():GetOwner());
        if (SteeringCamera.IsValid()) SteeringCamera->Destroy();
        bShellOn=true;
        FitBodywork();
        return;
    }
    auto* Viewport=GetWorld()->GetGameViewport();
    if (!Viewport || !Drive.IsValid() || bInspecting || !Player.IsValid()) return;
    bSetupKeyHeld=false;
    BeforeSteering=Player->GetViewTarget();
    SteeringCamera=GetWorld()->SpawnActor<ACameraActor>();
    if (!SteeringCamera.IsValid()) return;
    SteeringCamera->GetCameraComponent()->SetFieldOfView(56.f);
    SteeringCamera->GetCameraComponent()->SetConstraintAspectRatio(false);
    Player->SetViewTarget(SteeringCamera.Get());
    bShellOn=false;
    FitBodywork();
    const TWeakObjectPtr<UBuggyDrive> D=Drive;
    SAssignNew(SteeringPanel,SVerticalBox)
    .Visibility(EVisibility::HitTestInvisible)
    +SVerticalBox::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(20,130,0,0)
    [
        SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
        .BorderBackgroundColor(FLinearColor(.012f,.019f,.027f,1.f)).Padding(16)
        [
            SNew(SVerticalBox)
            +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,8)
            [
                SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold",13))
                .ColorAndOpacity(FLinearColor(.31f,.84f,1.f))
                .Text(FText::FromString(TEXT("B74.2   /   STEERING")))
            ]
            +SVerticalBox::Slot().AutoHeight()
            [
            SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular",12))
            .ColorAndOpacity(FLinearColor(.71f,.9f,1.f))
            .Text_Lambda([D] {
                if (!D.IsValid()) return FText();
                const auto F=D->SteeringFrame();
                const auto& P=F.Pose;
                return FText::FromString(FString::Printf(TEXT(
                    "ProTek 160T    7.4 V    •    PTK-7819-BK\nProvisional calibration\n\n"
                    "Left EPA     %.1f%%    [1 / 2]\nRight EPA   %.1f%%    [3 / 4]\nHole           %s    [5]\n\n"
                    "Command   %+.1f%%\nTarget   %+.2f°     Shaft   %+.2f°\nHorn   %+.2f°     Rack   %+.2f mm\n"
                    "Cranks   %+.2f°   /   %+.2f°\nWheels   %+.2f°   /   %+.2f°\nError   %.4f mm    %s\n\n"
                    "%s      [K] Close"),
                    F.Setup.leftEPA,F.Setup.rightEPA,F.Setup.innerHole?TEXT("16.5 mm"):TEXT("20 mm"),
                    F.Request*100,F.Target,F.Angle,P.horn.degrees,P.rackShift.y,P.crank[0].degrees,
                    P.crank[1].degrees,P.front[0].yaw,P.front[1].yaw,P.error,
                    F.bFailed?TEXT("SOLVE FAILED"):F.bStopped?TEXT("STOP"):TEXT(""),
                    D->TimedRun()?TEXT("Locked during timed run"):TEXT("[0] Reset")));
            })
            ]
        ]
    ];
    Viewport->AddViewportWidgetContent(SteeringPanel.ToSharedRef(),25);
}

void UB74PresentationComponent::UpdateSetup()
{
    if (!Drive.IsValid() || !SteeringCamera.IsValid() || Player->GetViewTarget()!=SteeringCamera.Get())
    {
        ToggleSteering();
        return;
    }
    const auto Chassis=Source->GetSocketTransform(ChassisSocket);
    SteeringCamera->SetActorLocationAndRotation(Chassis.TransformPosition(FVector(10,-4,48)),
        Chassis.GetRotation()*FRotator(-90,0,0).Quaternion());
    auto S=Drive->SteeringFrame().Setup;
    auto Pressed=[this](FKey Key) { return Player->IsInputKeyDown(Key); };
    if (bSetupKeyHeld)
    {
        bSetupKeyHeld=Pressed(EKeys::One) || Pressed(EKeys::Two) || Pressed(EKeys::Three)
            || Pressed(EKeys::Four) || Pressed(EKeys::Five) || Pressed(EKeys::Zero);
        return;
    }
    if (Pressed(EKeys::One)) S.leftEPA-=1;
    else if (Pressed(EKeys::Two)) S.leftEPA+=1;
    else if (Pressed(EKeys::Three)) S.rightEPA-=1;
    else if (Pressed(EKeys::Four)) S.rightEPA+=1;
    else if (Pressed(EKeys::Five)) S.innerHole=!S.innerHole;
    else if (Pressed(EKeys::Zero)) S={};
    else return;
    bSetupKeyHeld=true;
    Drive->SetSteeringSetup(S.leftEPA,S.rightEPA,S.innerHole);
}
