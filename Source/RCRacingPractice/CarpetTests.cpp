#include "CarpetLayout.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "CarpetEditor.h"
#include "CarpetOverlay.h"
#include "Components/SplineComponent.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCarpetGeometryTest, "ClubCircuit.Carpet.Geometry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCarpetGeometryTest::RunTest(const FString& Parameters)
{
    FCarpetLayout L;
    FCarpetGeometry G;
    auto* Center = NewObject<USplineComponent>();
    auto* Left = NewObject<USplineComponent>();
    auto* Right = NewObject<USplineComponent>();
    auto Build = [&]() { G.Build(L, Center, Left, Right); };
    auto& S = L.Sketch;
    TestTrue(TEXT("Room in cm"), L.Room.Equals({2590.8, 1219.2}, .00001));
    Build();
    TestFalse(TEXT("Blank draft"), G.CanDrive());
    for (double X : {-900., -300., 300., 900.}) S.InsertCenter(S.Center.Num(), {X, 0}, L.Lane);
    Build();
    const auto Section = G.Measure(1.5);
    TestTrue(TEXT("8 ft between markings"), Section && FMath::IsNearlyEqual(Section->Width(), 243.84, .001));
    TestFalse(TEXT("Missing start"), G.CanDrive());
    S.bHasStart = true;
    S.Start = FVector2D(0, 180);
    Build();
    TestFalse(TEXT("Outside lane"), G.CanDrive());
    S.Start.Y = 0;
    Build();
    TestTrue(TEXT("Drive open section"), G.CanDrive());
    const auto Opposite = G.Paths[2].Points;
    S.Left[1].Local = G.ToLocal(1, {-245, -180});
    G.InsertEdge(S, ECarpetPath::Left, 1.5, {0, -160});
    Build();
    TestTrue(TEXT("Independent adjustment"), G.Paths[1].Handles[1].Equals({-245, -180}, .001));
    TestTrue(TEXT("Independent insertion"), S.Left.Num() == 5 && Opposite == G.Paths[2].Points);
    const auto Widened = G.Measure(1.5);
    TestTrue(TEXT("Measured width at inserted point"), Widened && FMath::IsNearlyEqual(Widened->Width(), 281.92, .01));
    S.Center.Last().Y += 150;
    Build();
    TestTrue(TEXT("Unrelated segment edit"), G.Paths[1].Handles[1].Equals({-245, -180}, .001));
    S.Center[1].Y = 120;
    Build();
    TestTrue(TEXT("Local adjustment retained"), G.ToLocal(1, G.Paths[1].Handles[1]).Equals({55, -180}, .001));
    S.Left.RemoveAt(2);
    S.InsertCenter(2, {0, 60}, L.Lane);
    S.RemoveCenter(2);
    Build();
    TestTrue(TEXT("Remove insert pair"), S.Left.Num() == 4 && S.Right.Num() == 4 && G.CanDrive());
    S.Left[1].Local.Y = 180;
    Build();
    TestTrue(TEXT("Crossed boundaries"), !G.CanDrive() && !G.Conflicts.IsEmpty());
    S.Left[1].Local.Y = -1000;
    Build();
    TestTrue(TEXT("Outside room"), !G.CanDrive() && !G.Conflicts.IsEmpty());
    S.Center[1] = S.Center[0];
    S.Left[1].Local = S.Left[0].Local;
    Build();
    TestFalse(TEXT("Collapsed section"), G.CanDrive());
    S.Center = {{-400,-300},{400,300},{400,-300},{-400,300}};
    Build();
    TestFalse(TEXT("Self-intersection"), G.CanDrive());
    L = FCarpetLayout::Demo();
    Build();
    TestTrue(*FString::Printf(TEXT("Demo hairpins and right angles %s"), *G.Problem), G.CanDrive());
    for (double Y : {-450., -150., 150., 450.})
    {
        double Distance;
        const auto Lane = G.Measure(G.Paths[0].NearestKey({0, Y}, Distance));
        TestTrue(TEXT("Demo straight measures 8 ft"), Distance < .01 && Lane && FMath::IsNearlyEqual(Lane->Width(), 243.84, .01));
    }
    for (const auto& Path : G.Paths)
        TestTrue(TEXT("Continuous seam"), Path.Points[0].Equals(Path.Points.Last(), .001));
    TestTrue(TEXT("Unreal loops"), Center->IsClosedLoop() && Left->IsClosedLoop() && Right->IsClosedLoop());
    S.Right[3].Local += FVector2D(3, 5);
    S.Right[5].Local += FVector2D(-2, 4);
    S.Right[7].Local += FVector2D(2, 3);
    S.Right[38].Local.Y += 10;
    Build();
    TestTrue(TEXT("Reshaped entrance, apex, exit and widened corner"), G.CanDrive());
    const FVector2D Seam = (G.Paths[1].Handles[0] + G.Paths[1].Handles.Last()) * .5;
    G.InsertEdge(S, ECarpetPath::Left, S.Left.Num() - .5, Seam);
    S.bClosed = false;
    Build();
    TestTrue(TEXT("Opened seam remains saveable"), L.IsReadable() && G.Paths[1].Handles.Num() == S.Center.Num());
    S.bClosed = true;
    Build();
    TestTrue(TEXT("Closing restores the inserted handle"), G.Paths[1].Handles.Last().Equals(Seam, .01));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCarpetInteractionTest, "ClubCircuit.Carpet.Interaction",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCarpetInteractionTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Tool = World->SpawnActor<ACarpetEditor>();
    Tool->ViewWidth = 1600;
    SAssignNew(Tool->Overlay, SCarpetOverlay).Editor(Tool);
    auto& UI = *Tool->Overlay;
    const FGeometry View = FGeometry::MakeRoot(FVector2f(1600, 900), FSlateLayoutTransform());
    const TSet<FKey> Buttons = {EKeys::LeftMouseButton};
    auto Mouse = [&](FVector2D Position) {
        const FVector2D Pixel = Position + FVector2D(800, 450);
        return FPointerEvent(0, Pixel, Pixel, Buttons, EKeys::LeftMouseButton, 0, FModifierKeysState());
    };
    auto Drag = [&](FVector2D From, FVector2D To) {
        UI.OnMouseButtonDown(View, Mouse(From));
        UI.OnMouseMove(View, Mouse((From + To) * .5));
        UI.OnMouseMove(View, Mouse(To));
        UI.OnMouseButtonUp(View, Mouse(To));
    };
    auto Click = [&](FVector2D P) { Drag(P, P); };
    const FText FirstHint = UI.ToolHint();
    Click({-600, 0});
    TestFalse(TEXT("Hint advances after first click"), UI.ToolHint().EqualTo(FirstHint));
    const FCharacterEvent Help(TEXT('?'), FModifierKeysState(), 0, false);
    using EDialog = SCarpetOverlay::EDialog;
    TestTrue(TEXT("Question mark opens drawing guide"), UI.OnKeyChar(View, Help).IsEventHandled() && UI.Dialog == EDialog::Help);
    UI.OnKeyChar(View, FCharacterEvent(TEXT('?'), FModifierKeysState(), 0, true));
    Click({0, 100});
    TestTrue(TEXT("Help blocks drawing and ignores repeats"), UI.Dialog == EDialog::Help && Tool->Current().Sketch.Center.Num() == 1);
    UI.OnKeyChar(View, Help);
    TestTrue(TEXT("Question mark closes guide"), UI.Dialog == EDialog::None && UI.Selected == 0);
    UI.Show(EDialog::New);
    TestTrue(TEXT("Help leaves name entry alone"), !UI.OnKeyChar(View, Help).IsEventHandled() && UI.Dialog == EDialog::New);
    UI.Show(EDialog::None);
    Click({600, 0});
    const auto& S = Tool->Current().Sketch;
    TestEqual(TEXT("Click-to-place"), S.Center.Num(), 2);
    UI.Path = ECarpetPath::Left;
    const auto& Edge = Tool->Samples().Path(UI.Path).Handles;
    const auto Other = Tool->Samples().Path(ECarpetPath::Right).Handles;
    Click({0, -122});
    UI.OnMouseButtonDoubleClick(View, Mouse({0, -122}));
    TestEqual(TEXT("Double click inserts only one point"), Edge.Num(), 3);
    Drag({0, -122}, {85, -175});
    TestTrue(TEXT("Move edge freely"), Edge.Num() == 3 && Edge[1].Equals({85, -175}, .01));
    TestTrue(TEXT("Opposite edge fixed"), Other == Tool->Samples().Path(ECarpetPath::Right).Handles);
    Tool->Undo();
    TestTrue(TEXT("One undo per drag"), Edge.Num() == 3 && Edge[1].Equals({0, -122}, .01));
    Tool->Redo();
    Click({85, -175});
    UI.OnKeyDown(View, FKeyEvent(EKeys::Delete, FModifierKeysState(), 0, false, 0, 0));
    TestEqual(TEXT("Delete selection"), Edge.Num(), 2);
    Tool->Undo();
    TestEqual(TEXT("Undo deletion"), Edge.Num(), 3);
    Tool->Undo();
    Tool->Undo();
    TestEqual(TEXT("Undo insertion"), Edge.Num(), 2);
    Tool->Redo();
    TestEqual(TEXT("Redo insertion"), Edge.Num(), 3);
    UI.bStart = true;
    Drag({-350, 0}, {-350, 75});
    TestTrue(TEXT("Drag sets heading"), S.Start.Equals({-350, 0}) && FMath::IsNearlyEqual(S.Yaw, 90., .01));
    TestTrue(TEXT("Open section drivable"), Tool->Samples().CanDrive());
    Tool->Overlay.Reset();
    World->DestroyWorld(false);
    return true;
}
#endif
