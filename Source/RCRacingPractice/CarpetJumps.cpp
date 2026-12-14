#include "CarpetEditor.h"
#include "DriverStand.h"
#include "CarpetOverlay.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "ProceduralMeshComponent.h"

void ACarpetEditor::LoadDoublePractice()
{
    if (!Stand && !Preview) Install(FCarpetLayout::DoublePractice(), true);
}

void ACarpetEditor::RebuildJumps()
{
    if (Layout.Jumps.IsEmpty() && !Ramps->GetNumSections()) { JumpCheck = {}; return; }
    // Cooking the entire collision body on a start pose or unrelated spline
    // edit is expensive. Replace only the sections whose geometry changed.
    if (BuiltJumps.Num() > Layout.Jumps.Num())
    {
        Ramps->ClearAllMeshSections();
        BuiltJumps.Reset();
    }
    if (BuiltJumps.IsEmpty()) Ramps->SetPhysMaterialOverride(CarpetGrip);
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
        if (BuiltJumps.IsValidIndex(I))
        {
            auto& Previous = BuiltJumps[I];
            if (Previous.Position == J.Position && Previous.Yaw == J.Yaw && Previous.Width == J.Width &&
                FJumpProfile::StaticStruct()->CompareScriptStruct(&Previous.Profile, &J.Profile, 0)) continue;
            Previous = J;
        }
        else BuiltJumps.Add(J);
        FJumpGeometry(J).AppendMesh(*Ramps, I, J);
        Ramps->SetMaterial(I, CarpetSurface);
    }
    JumpCheck.Validate(Layout, Geometry);
}

int32 ACarpetEditor::AddJump(FVector2D Position, int32 Copy)
{
    if (Stand || Preview || Position.ContainsNaN()) return INDEX_NONE;
    FCarpetJump Jump;
    if (Layout.Jumps.IsValidIndex(Copy))
    {
        Jump = Layout.Jumps[Copy];
        Jump.Id = FGuid::NewGuid();
        Jump.Attachment = {};
    }
    BeginEdit();
    Jump.Position = Position;
    const int32 Index = Layout.Jumps.Add(Jump);
    RebuildJumps();
    return Index;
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
    Layout.Jumps.RemoveAt(Index);
    RebuildJumps();
}

FJumpValidation ACarpetEditor::CheckProfile(int32 Index, const FCarpetJump& Draft) const
{
    FJumpValidation Result;
    if (!Layout.Jumps.IsValidIndex(Index) || Layout.Jumps[Index].Id != Draft.Id)
    {
        Result.Problem = TEXT("Select a jump.");
        return Result;
    }
    auto Candidate = Layout;
    Candidate.Jumps[Index].Profile = Draft.Profile;
    Candidate.Jumps[Index].Width = Draft.Width;
    Result.Validate(Candidate, Geometry);
    return Result;
}

FJumpProfile ACarpetEditor::GetJumpProfile(int32 Index) const
{
    return Layout.Jumps.IsValidIndex(Index) ? Layout.Jumps[Index].Profile : FJumpProfile();
}

bool ACarpetEditor::SetJumpProfile(int32 Index, const FJumpProfile& Profile, double Width)
{
    if (!Layout.Jumps.IsValidIndex(Index)) return false;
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
    if (!Stand || !Layout.Jumps.IsValidIndex(Practice)) return;
    // A new pawn also resets Chaos suspension history, gears and wheel speeds.
    Player->UnPossess();
    if (IsValid(Buggy)) Buggy->Destroy();
    Player->FlushPressedKeys();
    if (!SpawnBuggy(Layout.Jumps[Practice].Spawn()))
    {
        ReturnToEditor();
        return;
    }
    Player->Possess(Buggy);
}
