#include "CarpetEditor.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "CarpetOverlay.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "ProceduralMeshComponent.h"
#include "Widgets/SBoxPanel.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCarpetJumpTest, "ClubCircuit.Carpet.Doubles",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCarpetJumpTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Tool = World->SpawnActor<ACarpetEditor>();
    SAssignNew(Tool->Overlay, SCarpetOverlay).Editor(Tool);
    auto& UI = *Tool->Overlay;
    auto& L = Tool->Layout;
    auto& Jumps = L.Jumps;
    Tool->LoadDoublePractice();
    const auto Original = Jumps[0];
    const FJumpGeometry Base(Original);
    TestTrue(TEXT("Drivable default with clear carpet between slopes"),
        Tool->CanDrive() && !Base.Hits({{90,0},{1,0},{18,13}}) &&
        Base.Sections[0].Last().Y == 0 && Base.Sections[1][0].Y == 0);

    auto Draft = Original;
    Draft.Profile.TakeoffHeight = 2.54;
    Draft.Profile.LipDegrees = 70;
    const FJumpGeometry Steep(Draft);
    const auto Lip = Steep.Sections[0][48] - Steep.Sections[0][47];
    TestTrue(TEXT("Shallow ramp preserves specified last face angle"),
        FMath::IsNearlyEqual(FMath::RadiansToDegrees(FMath::Atan2(Lip.Y,Lip.X)), 70., .001));
    Draft = Original;
    Draft.Profile.TakeoffLength += 20;
    TestTrue(TEXT("Takeoff independent"), Base.Sections[1] == FJumpGeometry(Draft).Sections[1]);
    Draft = Original;
    Draft.Profile.LandingHeight += 2;
    TestTrue(TEXT("Landing independent"), Base.Sections[0] == FJumpGeometry(Draft).Sections[0]);
    Draft = Original;
    Draft.Profile.Gap += 30;
    FJumpGeometry Shift(Draft);
    bool bTranslated = Shift.Sections[0] == Base.Sections[0];
    for (int32 I = 0; I < Shift.Sections[1].Num(); ++I)
        bTranslated &= (Shift.Sections[1][I] - Base.Sections[1][I]).Equals({30,0}, .0001);
    TestTrue(TEXT("Gap only translates landing"), bTranslated);

    Tool->ViewWidth = 1600;
    UI.bJumps = true;
    const FGeometry View = FGeometry::MakeRoot(FVector2f(1600,900), FSlateLayoutTransform());
    const FVector2D Pixel(800,450);
    FPointerEvent Press(0, Pixel, Pixel, {EKeys::LeftMouseButton}, EKeys::LeftMouseButton, 0, FModifierKeysState());
    UI.OnMouseButtonDoubleClick(View, Press);
    TestTrue(TEXT("Double click opens profile"), UI.Dialog == SCarpetOverlay::EDialog::Profile);
    TSharedPtr<SWidget> Graph;
    auto* Rows = UI.Form->GetChildren();
    for (int32 I = 0; I < Rows->Num(); ++I)
        if (Rows->GetChildAt(I)->GetTag() == TEXT("JumpProfileGraph")) Graph = Rows->GetChildAt(I);
    const auto DragLanding = [&](double Feet) {
        if (!TestTrue(TEXT("Side-view graph present"), Graph.IsValid())) return;
        const FGeometry Side = FGeometry::MakeRoot(FVector2f(648,200), FSlateLayoutTransform());
        const double Gap = UI.Draft.Profile.Gap / CmPerFoot;
        const double Scale = 600. / (4 + Gap + 5);
        auto Event = [&](double X) {
            const FVector2D At(24 + (4+X)*Scale, 176-144*10./12);
            return FPointerEvent(0, At, At, {EKeys::LeftMouseButton}, EKeys::LeftMouseButton, 0, FModifierKeysState());
        };
        Graph->OnMouseButtonDown(Side, Event(Gap));
        Graph->OnMouseMove(Side, Event(Feet));
        Graph->OnMouseButtonUp(Side, Event(Feet));
        TestTrue(TEXT("Dragged landing updates gap"), FMath::IsNearlyEqual(UI.Draft.Profile.Gap, Feet*CmPerFoot, .01));
    };
    DragLanding(2);
    TestTrue(TEXT("Intersecting slopes block apply with explanation"),
        !UI.DraftCheck.Problem.IsEmpty() && !Tool->ApplyProfile(0, UI.Draft));
    DragLanding(7);
    TestTrue(TEXT("Invalid slopes remain draggable"), UI.DraftCheck.Problem.IsEmpty());
    UI.Show(SCarpetOverlay::EDialog::None);
    TestTrue(TEXT("Cancel leaves history and profile untouched"),
        Jumps[0].Profile.Gap == Original.Profile.Gap && Tool->LayoutHistory.Past.IsEmpty());
    Draft.Width += 10;
    TestTrue(TEXT("Wide jump warns without blocking Apply"), Tool->ApplyProfile(0, Draft) &&
        !Tool->JumpCheck.Warning.IsEmpty() && Tool->CanDrive());
    auto Same = [&](const FCarpetJump& J) {
        return Jumps.Num() == 1 && FCarpetJump::StaticStruct()->CompareScriptStruct(&Jumps[0], &J, 0);
    };
    Tool->Undo();
    TestTrue(TEXT("Undo restores entire double"), Same(Original));
    Tool->Redo();
    TestTrue(TEXT("Redo restores profile, ID and approach"), Same(Draft));
    Tool->MoveHandle(ECarpetPath::Center, 0, {-1200,150});
    TestTrue(TEXT("Free stays put"), Same(Draft));
    Tool->ToggleAttachment(0);
    Tool->SetJumpYaw(0, 12);
    Tool->MoveHandle(ECarpetPath::Center, 0, {-1200,0});
    Tool->MoveJump(0, {0, 100}, true);
    TestTrue(TEXT("Follows spline frame with relative yaw"), Jumps[0].Position.Equals({0,0},.1) &&
        FMath::IsNearlyEqual(Jumps[0].Yaw, 12., .01) && Jumps[0].Width == Draft.Width);
    Tool->InsertHandle(ECarpetPath::Center, .25, {-600,0});
    TestTrue(TEXT("Split association"), FMath::IsNearlyEqual(Jumps[0].Attachment.Key, 1.+1./3, .001));
    Tool->DeleteHandle(ECarpetPath::Center, 1);
    TestTrue(TEXT("Merge association"), FMath::IsNearlyEqual(Jumps[0].Attachment.Key, 2./3, .001));
    const auto Attached = Jumps[0];
    Tool->DeleteHandle(ECarpetPath::Center, 0);
    TestTrue(TEXT("Disappearing segment warns and preserves position"), !Jumps[0].Attachment.bAttached &&
        Jumps[0].Position == Attached.Position && !Tool->Notice.IsEmpty());
    Tool->Undo();
    TestTrue(TEXT("Undo restores association"), Same(Attached));
    Tool->ToggleAttachment(0);
    TestTrue(TEXT("Detach leaves pose alone"), !Jumps[0].Attachment.bAttached &&
        Jumps[0].Position == Attached.Position && Jumps[0].Yaw == Attached.Yaw);
    Tool->MoveJump(0, {100,0}, true);
    Tool->SetJumpYaw(0, 90);
    TestTrue(TEXT("Approach follows pose"), Jumps[0].Spawn().Start.Equals({100,-500},.001));
    const auto* Mesh = Tool->Ramps->GetProcMeshSection(0);
    TestTrue(TEXT("Rotated mesh and collision share toe"), Mesh && Mesh->bEnableCollision &&
        FVector(Mesh->ProcVertexBuffer[0].Position).Equals(FVector(Jumps[0].World({-121.92,-Draft.Width*.5}),0), .01));
    const auto Dot = Tool->PlaceBarrier(5, {100, -40}, 0, false);
    TestTrue(TEXT("Dot blocks rotated ramp"), Tool->JumpCheck.Invalid.Contains(0) && !Tool->CanDrive());
    Tool->DeleteBarrier(Dot);
    const auto Rail = Tool->PlaceBarrier(0, {100, 200}, 0, false);
    TestTrue(TEXT("Rail blocks Apply"), !Tool->ApplyProfile(0, Jumps[0]));
    Tool->DeleteBarrier(Rail);
    Tool->PlaceStart({100,0}, 0);
    TestTrue(TEXT("Start blocked independently of approach"), Tool->JumpCheck.bStartBlocked &&
        !Tool->CanDrive() && FJumpValidation::ApproachError(L,0).IsEmpty());
    Tool->SetApproach(0, {100,5}, 0);
    TestTrue(TEXT("Approach cannot spawn inside jump"), !FJumpValidation::ApproachError(L,0).IsEmpty());
    Tool->SetApproach(0, {100,-500}, 90);
    Tool->PlaceBarrier(5, {100,-500}, 0, false);
    TestTrue(TEXT("Obstacle blocks approach"), !FJumpValidation::ApproachError(L,0).IsEmpty());
    const int32 Copy = Tool->AddJump({150,0},0);
    TestTrue(TEXT("Copy gets new identity and flags both overlaps"), Jumps[Copy].Id != Original.Id &&
        Tool->JumpCheck.Invalid.Num() == 2 && !Tool->ApplyProfile(Copy, Jumps[Copy]));
    Tool->MoveJump(Copy, {1200,0}, true);
    TestTrue(TEXT("Outside carpet blocks Apply"), !Tool->ApplyProfile(Copy, Jumps[Copy]));
    Tool->DeleteJump(Copy);
    TestTrue(TEXT("Deleted copy clears overlap"), Tool->JumpCheck.Invalid.IsEmpty());

    Tool->LoadDoublePractice();
    Tool->ToggleAttachment(0);
    Tool->SetJumpYaw(0, 5);
    Tool->SetApproach(0, {-525,28}, -2);
    Draft = Jumps[0];
    Draft.Profile.LandingCurvature = .75;
    Draft.Profile.LandingHeight = 28;
    Tool->ApplyProfile(0, Draft);
    const FString Slot(TEXT("DoubleAutomation"));
    const auto* Library = UCarpetLibrary::Read(Slot);
    TestTrue(TEXT("Write current layout"), L.Version == FCarpetLayout::CurrentVersion && Library && Library->Write(Slot, L));
    const auto* Read = UCarpetLibrary::Read(Slot);
    const auto* Saved = Read ? Read->Layouts.FindByPredicate([&](const auto& Item) { return Item.Id == L.Id; }) : nullptr;
    TestTrue(TEXT("All jump properties round trip"), Saved && Saved->Jumps.Num() == 1 &&
        FCarpetJump::StaticStruct()->CompareScriptStruct(&Saved->Jumps[0], &Draft, 0));
    for (int32 Version : {1,2})
    {
        auto Old = FCarpetLayout::NorCalCCW();
        Old.Jumps.Reset();
        Old.Barriers.Reset();
        Old.bNorCalWallRides = false;
        Old.Version = Version;
        TestTrue(TEXT("Legacy layouts readable"), Old.IsReadable());
        Tool->Install(Old, false);
        TestTrue(TEXT("Preserve preset and upgrade version"), L.Version == FCarpetLayout::CurrentVersion && L.Id == Old.Id &&
            L.Jumps.IsEmpty() && L.Stand.EyeHeight == Old.Stand.EyeHeight && Tool->CanDrive());
    }
    Tool->Overlay.Reset();
    World->DestroyWorld(false);
    return true;
}
#endif
