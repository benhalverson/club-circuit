#include "CarpetEditor.h"
#include "DriverStand.h"
#include "CarpetOverlay.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "ProceduralMeshComponent.h"

void ACarpetEditor::LoadDoublePractice()
{
    if (!Stand && !Preview) Install(FCarpetLayout::DoublePractice(), true);
}

void ACarpetEditor::RebuildJumps()
{
    bool bChanged = BuiltJumps.Num() != Layout.Jumps.Num();
    // Cooking the entire collision body on a start pose or unrelated spline
    // edit is expensive. Replace only the sections whose geometry changed.
    if (BuiltJumps.Num() > Layout.Jumps.Num())
    {
        Ramps->ClearAllMeshSections();
        BuiltJumps.Reset();
    }
    if (BuiltJumps.IsEmpty() && !Layout.Jumps.IsEmpty()) Ramps->SetPhysMaterialOverride(CarpetGrip);
    const auto& S = Layout.Sketch;
    for (int32 I = 0; I < Layout.Jumps.Num(); ++I)
    {
        auto& J = Layout.Jumps[I];
        auto& A = J.Attachment;
        if (A.bAttached)
        {
            if (S.Center.Num() < 2 || A.Key < 0 || A.Key >= S.Center.Num() ||
                (!S.bClosed && A.Key > S.Center.Num()-1))
            {
                A = {};
                Notice = TEXT("Jump detached because its section disappeared.");
            }
            else
            {
                FVector2D Forward;
                J.Position = Geometry.Frame(A.Key, Forward);
                J.Yaw = FVector(Forward, 0).Rotation().Yaw + A.RelativeYaw;
            }
        }
        FJumpGeometry::FitToRails(J,Layout.Barriers,Layout.Room);
        if (BuiltJumps.IsValidIndex(I))
        {
            auto& Previous = BuiltJumps[I];
            if (FCarpetJump::StaticStruct()->CompareScriptStruct(&Previous, &J, 0)) continue;
            Previous = J;
        }
        else BuiltJumps.Add(J);
        bChanged = true;
        // Reserve a second section for tabletop sides so changing one jump
        // never moves the mesh or materials of any of the other jumps.
        const int32 Top = I*2, Sides = Top+1;
        FJumpGeometry(J).AppendMesh(*Ramps, Top);
        Ramps->SetMaterial(Top, CarpetSurface);
        if (J.Type == ECarpetJumpType::CornerTabletop)
        {
            if (!Cast<UMaterialInstanceDynamic>(Ramps->GetMaterial(Sides)))
            {
                if (auto* Blue = Ramps->CreateDynamicMaterialInstance(Sides, StripeSurface))
                    Blue->SetVectorParameterValue(TEXT("Color"), FLinearColor(.006f,.045f,.42f));
            }
        }
        else if (const auto* Section = Ramps->GetProcMeshSection(Sides); Section && !Section->ProcVertexBuffer.IsEmpty())
            Ramps->ClearMeshSection(Sides);
    }
    if (bChanged)
    {
        JumpTape->ClearInstances();
        RedFaces->ClearInstances();
        for (const auto& J : Layout.Jumps)
        {
            if (J.Type == ECarpetJumpType::Double)
            {
                const auto& P = J.Profile;
                if (P.bRoundedLanding)
                {
                    const FJumpGeometry G(J);
                    const auto& Landing = G.Surfaces[1].Area;
                    const double T = P.FrontRun()/(P.FrontRun()+P.LandingLength);
                    const double Width = FVector2D::Distance(Landing.Point(T,0),Landing.Point(T,1));
                    JumpTape->AddInstance(FTransform(FRotator(0,J.Yaw,0), FVector(Landing.Point(T,.5),P.LandingHeight+.07),
                        FVector(FMath::Min(3.5,FMath::Min(P.FrontRun(),P.LandingLength)),Width,.12)/100.));
                }
                continue;
            }
            const FJumpGeometry G(J);
            const auto& Entry = G.Surfaces[0];
            const auto Lip = Entry.Vertex(Entry.Chords.Num()-1, .5);
            const auto Inset = FMath::Min(3.5, Entry.Area.U.Size())*.5;
            FVector Normal;
            const double Z = Entry.HeightAt(1.-Inset / Entry.Area.U.Size(), &Normal);
            const auto TapeCenter = Entry.Area.Point(1.-Inset/Entry.Area.U.Size(),.5);
            const double Width = FVector2D::Distance(Entry.Area.Point(1,0),Entry.Area.Point(1,1));
            JumpTape->AddInstance(FTransform(FRotationMatrix::MakeFromZX(Normal,FVector(Entry.Area.U,0)).ToQuat(),
                FVector(TapeCenter,Z)+Normal*.08, FVector(2*Inset,Width,.12)/100.));
            // The white edge around the marker in IMG_4794 stays visible
            // above the floor rail. Only exposed, level deck edges get tape.
            if (J.Type == ECarpetJumpType::CornerTabletop)
            {
                for (const auto& Edge : G.Edges)
                {
                    if (Edge.A.Z != J.Corner.Height || Edge.B.Z != J.Corner.Height) continue;
                    const auto Along = Edge.B - Edge.A;
                    const auto Inward = FVector::UpVector ^ Along.GetSafeNormal();
                    JumpTape->AddInstance(FTransform(Along.Rotation(), (Edge.A+Edge.B)*.5 + Inward*1.75 +
                        FVector(0,0,.08), FVector(Along.Size(),3.5,.12)/100.));
                }
            }
            if (J.Type == ECarpetJumpType::DropOff && J.Drop.bRedFace)
                RedFaces->AddInstance(FTransform(FRotator(0,J.Yaw,0),
                    FVector(FVector2D(Lip)+Entry.Area.U.GetSafeNormal()*.06, Lip.Z*.5), FVector(.1,Width,Lip.Z*.64)/100.));
        }
    }
    FJumpGeometry::ResolveMounts(Layout);
    RebuildBarriers(bChanged);
    JumpCheck.Validate(Layout, Geometry);
}

int32 ACarpetEditor::PlaceJump(ECarpetJumpType Type, FVector2D Position, bool bRight)
{
    if (Type > ECarpetJumpType::CornerTabletop) return INDEX_NONE;
    return AddJump(Position, INDEX_NONE, Type, bRight);
}

int32 ACarpetEditor::DuplicateJump(int32 Index, FVector2D Position)
{
    return Layout.Jumps.IsValidIndex(Index) ? AddJump(Position, Index) : INDEX_NONE;
}

int32 ACarpetEditor::AddJump(FVector2D Position, int32 Copy, ECarpetJumpType Type, bool bRight)
{
    if (Stand || Preview || Position.ContainsNaN()) return INDEX_NONE;
    FCarpetJump Jump;
    Jump.Type = Type;
    Jump.Corner.bRight = bRight;
    BeginEdit();
    if (Layout.Jumps.IsValidIndex(Copy))
    {
        Jump = Layout.Jumps[Copy];
        Jump.Id = FGuid::NewGuid();
        Jump.Attachment = {};
        const int32 Count = Layout.Barriers.Num();
        for (int32 I = 0; I < Count; ++I)
        {
            auto Child = Layout.Barriers[I];
            if (Child.Mount.JumpId != Layout.Jumps[Copy].Id) continue;
            Child.Id = FGuid::NewGuid();
            Child.Mount.JumpId = Jump.Id;
            Layout.Barriers.Add(Child);
        }
    }
    Jump.Position = Position;
    const int32 Index = Layout.Jumps.Add(Jump);
    RebuildJumps();
    return Index;
}

void ACarpetEditor::SetJumpPosition(int32 Index, FVector2D Position)
{
    MoveJump(Index, Position, true);
}

bool ACarpetEditor::OpenJumpProfile(int32 Index)
{
    return !Stand && !Preview && Overlay && Layout.Jumps.IsValidIndex(Index) && Overlay->OpenJumpProfile(Index);
}

void ACarpetEditor::CancelJumpProfile()
{
    if (Overlay) Overlay->CancelJumpProfile();
}

void ACarpetEditor::MoveJump(int32 Index, FVector2D Position, bool bBegin)
{
    if (Stand || Preview || !Layout.Jumps.IsValidIndex(Index) || Position.ContainsNaN()) return;
    if (bBegin) BeginEdit();
    auto& J = Layout.Jumps[Index];
    if (J.Attachment.bAttached)
    {
        double Distance;
        J.Attachment.Key = Geometry.Paths[0].NearestKey(Position, Distance);
        if (Layout.Sketch.bClosed && J.Attachment.Key >= Layout.Sketch.Center.Num()) J.Attachment.Key = 0;
    }
    else J.Position = Position;
    RebuildJumps();
}

void ACarpetEditor::ToggleAttachment(int32 Index)
{
    if (Stand || Preview || !Layout.Jumps.IsValidIndex(Index)) return;
    auto& J = Layout.Jumps[Index];
    if (!J.Attachment.bAttached && Layout.Sketch.Center.Num() < 2)
    {
        Notice = TEXT("Draw a centerline before attaching.");
        return;
    }
    BeginEdit();
    if (J.Attachment.bAttached) J.Attachment = {};
    else
    {
        J.Attachment.bAttached = true;
        MoveJump(Index, J.Position, false);
    }
}

void ACarpetEditor::SetJumpYaw(int32 Index, double Angle)
{
    if (Stand || Preview || !Layout.Jumps.IsValidIndex(Index) || !FMath::IsFinite(Angle)) return;
    auto& J = Layout.Jumps[Index];
    auto& Target = J.Attachment.bAttached ? J.Attachment.RelativeYaw : J.Yaw;
    Angle = FRotator::NormalizeAxis(Angle);
    if (Target == Angle) return;
    BeginEdit();
    Target = Angle;
    RebuildJumps();
}

void ACarpetEditor::DeleteJump(int32 Index)
{
    if (Stand || Preview || !Layout.Jumps.IsValidIndex(Index)) return;
    BeginEdit();
    Layout.Barriers.RemoveAll([&](const FCarpetBarrier& B) { return B.Mount.JumpId == Layout.Jumps[Index].Id; });
    Layout.Jumps.RemoveAt(Index);
    RebuildJumps();
}

FJumpValidation ACarpetEditor::CheckProfile(int32 Index, const FCarpetJump& Draft) const
{
    FJumpValidation Result;
    if (!Layout.Jumps.IsValidIndex(Index) || Layout.Jumps[Index].Id != Draft.Id || Layout.Jumps[Index].Type != Draft.Type)
    {
        Result.Problem = TEXT("Select a jump.");
        return Result;
    }
    auto Candidate = Layout;
    Candidate.Jumps[Index].Profile = Draft.Profile;
    Candidate.Jumps[Index].Width = Draft.Width;
    Candidate.Jumps[Index].Drop = Draft.Drop;
    Candidate.Jumps[Index].Corner = Draft.Corner;
    Candidate.Jumps[Index].bFillLane = Draft.bFillLane;
    FJumpGeometry::FitToRails(Candidate.Jumps[Index],Candidate.Barriers,Candidate.Room);
    Result.Problem = FJumpGeometry::ProfileError(Candidate.Jumps[Index]);
    if (!Result.Problem.IsEmpty()) return Result;
    FJumpGeometry::ResolveMounts(Candidate);
    Result.Validate(Candidate, Geometry);
    return Result;
}

ECarpetJumpType ACarpetEditor::GetJumpType(int32 Index) const
{
    return Layout.Jumps.IsValidIndex(Index) ? Layout.Jumps[Index].Type : ECarpetJumpType::Double;
}

FTransform ACarpetEditor::GetJumpPose(int32 Index, bool bApproach) const
{
    if (!Layout.Jumps.IsValidIndex(Index)) return FTransform::Identity;
    const auto& J = Layout.Jumps[Index];
    if (bApproach)
    {
        const auto Pose = J.Spawn();
        return Pose.bHasStart ? FTransform(FRotator(0,Pose.Yaw,0), FVector(Pose.Start,0)) : FTransform::Identity;
    }
    return FTransform(FRotator(0,J.Yaw,0), FVector(J.Position,0));
}

FDropOffProfile ACarpetEditor::GetDropOffProfile(int32 Index) const
{
    return Layout.Jumps.IsValidIndex(Index) ? Layout.Jumps[Index].Drop : FDropOffProfile();
}

bool ACarpetEditor::SetDropOffProfile(int32 Index, const FDropOffProfile& Profile)
{
    if (GetJumpType(Index) != ECarpetJumpType::DropOff) return false;
    auto Draft = Layout.Jumps[Index];
    Draft.Drop = Profile;
    return ApplyProfile(Index, Draft);
}

FCornerTabletopProfile ACarpetEditor::GetCornerTabletopProfile(int32 Index) const
{
    return Layout.Jumps.IsValidIndex(Index) ? Layout.Jumps[Index].Corner : FCornerTabletopProfile();
}

bool ACarpetEditor::SetCornerTabletopProfile(int32 Index, const FCornerTabletopProfile& Profile)
{
    if (GetJumpType(Index) != ECarpetJumpType::CornerTabletop) return false;
    auto Draft = Layout.Jumps[Index];
    Draft.Corner = Profile;
    return ApplyProfile(Index, Draft);
}

FJumpProfile ACarpetEditor::GetJumpProfile(int32 Index) const
{
    return Layout.Jumps.IsValidIndex(Index) ? Layout.Jumps[Index].Profile : FJumpProfile();
}

bool ACarpetEditor::SetJumpProfile(int32 Index, const FJumpProfile& Profile, double Width)
{
    if (!Layout.Jumps.IsValidIndex(Index) || GetJumpType(Index) != ECarpetJumpType::Double) return false;
    auto Draft = Layout.Jumps[Index];
    Draft.Profile = Profile;
    Draft.Width = Width;
    return ApplyProfile(Index, Draft);
}

bool ACarpetEditor::ApplyProfile(int32 Index, const FCarpetJump& Draft)
{
    if (Stand || Preview || !CheckProfile(Index, Draft).Problem.IsEmpty()) return false;
    BeginEdit();
    Layout.Jumps[Index].Profile = Draft.Profile;
    Layout.Jumps[Index].Width = Draft.Width;
    Layout.Jumps[Index].Drop = Draft.Drop;
    Layout.Jumps[Index].Corner = Draft.Corner;
    Layout.Jumps[Index].bFillLane = Draft.bFillLane;
    RebuildJumps();
    return true;
}

void ACarpetEditor::SetApproach(int32 Index, FVector2D Position, double Yaw)
{
    if (Stand || Preview || !Layout.Jumps.IsValidIndex(Index) || Position.ContainsNaN() || !FMath::IsFinite(Yaw)) return;
    BeginEdit();
    auto& J = Layout.Jumps[Index];
    J.Approach.bSet = true;
    J.Approach.Local = (Position - J.Position).GetRotated(-J.Yaw);
    AimApproach(Index, Yaw);
}

void ACarpetEditor::AimApproach(int32 Index, double Yaw)
{
    auto& J = Layout.Jumps[Index];
    J.Approach.RelativeYaw = FRotator::NormalizeAxis(Yaw - J.Yaw);
}

bool ACarpetEditor::TestJump(int32 Index)
{
    if (Stand || Preview || !Player || !BuggyClass || !VehicleInput || !JumpCheck.Problem.IsEmpty()) return false;
    Notice = FJumpValidation::ApproachError(Layout, Index);
    if (!Notice.IsEmpty()) return false;
    if (!BeginDrive(Layout.Jumps[Index].Spawn())) return false;
    Stand->bJumpPractice=true;
    Practice = Index;
    return true;
}

void ACarpetEditor::RetryJump()
{
    if (!Stand || ActiveRun) return;
    if (Practice==SectionPractice) RestartAt(SectionPose());
    else if (Layout.Jumps.IsValidIndex(Practice)) RestartAt(Layout.Jumps[Practice].Spawn());
}
