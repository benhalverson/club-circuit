#include "CarpetLayout.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "CarpetEditor.h"
#include "CarpetOverlay.h"
#include "Components/SplineComponent.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Widgets/Input/SButton.h"

namespace
{
    TSharedPtr<SWidget> FindTaggedWidget(SWidget& Root, FName Tag)
    {
        if (Root.GetTag() == Tag) return Root.AsShared();
        auto* Children = Root.GetChildren();
        for (int32 I = 0; I < Children->Num(); ++I)
            if (auto Match = FindTaggedWidget(*Children->GetChildAt(I), Tag)) return Match;
        return nullptr;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCarpetGeometryTest, "ClubCircuit.Carpet.Geometry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCarpetGeometryTest::RunTest(const FString& Parameters)
{
    FCarpetLayout L;
    FCarpetGeometry G;
    auto* Center = NewObject<USplineComponent>();
    auto* Left = NewObject<USplineComponent>();
    auto* Right = NewObject<USplineComponent>();
    auto Build = [&]() {
        G.Build(L, Center, Left, Right);
        // Run the same exact predicates without pruning. Include the position
        // and order of markers and both sides of each measured cross section.
        FCarpetGeometry Full = G;
        for (auto& Path : Full.Paths) Path.Bounds.Reset();
        Full.Validate(L);
        TestTrue(TEXT("Indexed validation matches exhaustive scan"),
            G.Problem == Full.Problem && G.Conflicts == Full.Conflicts && G.bStartInside == Full.bStartInside);
        for (double Key : G.Paths[0].Keys)
        {
            const auto A = G.Measure(Key), B = Full.Measure(Key);
            if (A.IsSet() != B.IsSet() || (A && (A->Left != B->Left || A->Right != B->Right)))
            {
                AddError(FString::Printf(TEXT("Indexed width mismatch at key %f"), Key));
                break;
            }
        }
    };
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
    S.Start = G.Paths[1].Points[20];
    Build(); // Ray begins on a sampled vertex, including in the full scan.
    S.Start = FVector2D::ZeroVector;
    Build();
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
    L = FCarpetLayout::NorCalCCW();
    Build();
    TestTrue(TEXT("Nor-Cal opens as a fresh editable copy"), L.IsReadable() && L.Id != FCarpetLayout::NorCalCCW().Id);
    TestTrue(*FString::Printf(TEXT("Nor-Cal is drivable %s"), *G.Problem), G.CanDrive());
    TestTrue(TEXT("Nor-Cal has three closed splines"), Center->IsClosedLoop() && Left->IsClosedLoop() && Right->IsClosedLoop());
    TestTrue(TEXT("Nor-Cal starts facing left on the back straight"),
        S.Start.Equals(FVector2D(21.5, -16) * CmPerFoot, .01) && S.Yaw == 180);
    // The overhead editor draws positive Y down, so counterclockwise has negative area.
    const auto& Route = G.Path(ECarpetPath::Center).Points;
    double TwiceArea = 0;
    for (int32 I = 1; I < Route.Num(); ++I)
        TwiceArea += Route[I - 1] ^ Route[I];
    TestTrue(TEXT("Nor-Cal runs counterclockwise"), TwiceArea < 0);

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
    S.bClosed = false;
    S.RemoveCenter(2);
    Build();
    TestTrue(TEXT("Editing an open loop keeps its seam dormant"),
        S.Left.Last().Key == S.Center.Num() - .5 && G.Paths[1].Handles.Num() == S.Center.Num());
    S.bClosed = true;
    Build();
    TestTrue(TEXT("Reclosing after deletion restores the seam"), G.Paths[1].Handles.Last().Equals(Seam, .01));

    // Longer than the demo, with a deliberately overlapping return leg.
    S = FCarpetSketch();
    S.bHasStart = true;
    for (int32 I = 0; I < 100; ++I)
        S.InsertCenter(I, {-990. + 20 * I, 100 * FMath::Sin(I * .06)}, L.Lane);
    Build();
    TestTrue(TEXT("Long winding lane"), G.CanDrive());
    S.Center[75] = S.Center[25];
    Build();
    TestFalse(TEXT("Long crossing lane"), G.CanDrive());

    S = FCarpetSketch();
    S.bHasStart = true;
    S.Start = {300, 0};
    for (double X : {-800., 0.}) S.InsertCenter(S.Center.Num(), {X, 0}, L.Lane);
    auto SetEdgeOffsets = [&](double Start, double End) {
        for (auto* Side : {&S.Left, &S.Right})
        {
            (*Side)[0].Local.X = Start;
            (*Side)[1].Local.X = End;
        }
        Build();
    };
    SetEdgeOffsets(900, 800);
    TestTrue(TEXT("Detached open strip"), G.bStartInside && !G.CanDrive() && !G.Conflicts.IsEmpty());
    S.Start = {-300, 0};
    SetEdgeOffsets(100, 0);
    TestTrue(TEXT("Missing partial coverage"), G.bStartInside && !G.CanDrive());
    for (int32 End : {0, 1})
    {
        SetEdgeOffsets(End ? 0 : 5, End ? -5 : 0);
        TestFalse(TEXT("Uncovered end shorter than one sampling step"), G.CanDrive());
        S.Right[End].Local.X *= -1;
        Build();
        TestFalse(TEXT("Staggered cap leaves one edge short"), G.CanDrive());
    }
    S = FCarpetSketch();
    for (double X : {0., 40.}) S.InsertCenter(S.Center.Num(), {X, 0}, L.Lane);
    S.Left[0].Local.X = .0001;
    Build();
    TestTrue(TEXT("Width tolerance includes the boundary"), G.Measure(0).IsSet());
    for (int32 End : {0, 2})
    {
        S = FCarpetSketch();
        S.bHasStart = true;
        S.Start = {End ? -300. : 300., 0};
        for (double X : {-600., 0., 600.}) S.InsertCenter(S.Center.Num(), {X, 0}, L.Lane);
        Build();
        G.InsertEdge(S, ECarpetPath::Left, End ? 1.5 : .5, {-S.Start.X, -121.92});
        G.InsertEdge(S, ECarpetPath::Right, End ? .5 : 1.5, {S.Start.X, 140});
        S.RemoveCenter(End);
        Build();
        TestTrue(TEXT("End deletion removes only the discarded segment's controls"),
            S.Left.Num() == 2 && S.Right.Num() == 3 && S.Right[1].Key == .5 && G.CanDrive());
    }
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
    auto HelpButton = FindTaggedWidget(UI, TEXT("CarpetHelp"));
    if (TestTrue(TEXT("Help button present"), HelpButton && HelpButton->GetType() == TEXT("SButton")))
        StaticCastSharedPtr<SButton>(HelpButton)->SimulateClick();
    TestTrue(TEXT("Child button still opens Help"), UI.Dialog == EDialog::Help);
    UI.Show(EDialog::None);
    auto Redo = FindTaggedWidget(UI, TEXT("CarpetRedo"));
    if (TestTrue(TEXT("Redo button present"), Redo.IsValid()))
    {
        Redo->UpdateAllAttributes();
        TestFalse(TEXT("Redo disabled after new edit"), Redo->IsEnabled());
    }
    for (const TCHAR* Tag : {TEXT("CarpetToolbar"), TEXT("CarpetFooter")})
    {
        auto Panel = FindTaggedWidget(UI, Tag);
        if (!TestTrue(Tag, Panel.IsValid())) continue;
        TestTrue(TEXT("Panel absorbs left click"), Panel->OnMouseButtonDown(View, Mouse({0,0})).IsEventHandled());
        TestTrue(TEXT("Panel absorbs double click"), Panel->OnMouseButtonDoubleClick(View, Mouse({0,0})).IsEventHandled());
        FPointerEvent Middle(0, FVector2D::ZeroVector, FVector2D::ZeroVector, {EKeys::MiddleMouseButton},
            EKeys::MiddleMouseButton, 0, FModifierKeysState());
        TestTrue(TEXT("Panel prevents pan"), Panel->OnMouseButtonDown(View, Middle).IsEventHandled());
        FPointerEvent Wheel(0, FVector2D::ZeroVector, FVector2D::ZeroVector, {}, EKeys::MouseScrollUp,
            1, FModifierKeysState());
        TestTrue(TEXT("Panel prevents zoom"), Panel->OnMouseWheel(View, Wheel).IsEventHandled());
        TestTrue(TEXT("Panel hover preserves measurement"), Panel->OnMouseMove(View, Mouse({0,0})).IsEventHandled());
    }
    UI.ResetSelection(true);
    auto DoubleClickAndRelease = [&](FVector2D P) {
        UI.OnMouseButtonDoubleClick(View, Mouse(P));
        UI.OnMouseButtonUp(View, Mouse(P));
    };
    for (double Scale : {1., 2.})
    {
        Tool->ViewWidth = 1600 * Scale;
        const FVector2D Near(-600 / Scale + 5, 0);
        Click(Near);
        DoubleClickAndRelease(Near);
        TestTrue(TEXT("Double click near handle selects it"), S.Center.Num() == 2 && UI.Selected == 0);
    }
    Tool->ViewWidth = 1600;
    Click({-591, 0});
    DoubleClickAndRelease({-590, 0});
    TestTrue(TEXT("Small motion between clicks retains handle"), UI.Selected == 0 && S.Center.Num() == 2);
    DoubleClickAndRelease({-600, 0});
    TestTrue(TEXT("Exact handle selects without inserting"), UI.Selected == 0 && S.Center.Num() == 2);
    Click({0, 350});
    Tool->ToggleLoop();
    Click({700, -380});
    TestTrue(TEXT("Empty click deselects on loop"), S.Center.Num() == 3 && UI.Selected == INDEX_NONE);
    const auto& Path = Tool->Samples().Paths[0];
    const auto SegmentPoint = Path.Points[20];
    UI.OnMouseButtonDoubleClick(View, Mouse(SegmentPoint));
    TestEqual(TEXT("Closed segment accepts deliberate insertion"), S.Center.Num(), 4);
    Tool->Undo();
    Tool->ToggleLoop();
    Tool->DeleteHandle(ECarpetPath::Center, 0);
    TestEqual(TEXT("Removed endpoint with inserted edge point"), S.Left.Num(), 2);
    Tool->Undo();
    TestEqual(TEXT("Undo endpoint restores edge"), S.Left.Num(), 4);
    Tool->Redo();
    TestEqual(TEXT("Redo endpoint deletion"), S.Left.Num(), 2);

    Tool->Layout = FCarpetLayout::Demo();
    Tool->Rebuild();
    Tool->ViewWidth = 3200;
    const auto From = S.Center[4] / 2.;
    UI.OnMouseButtonDown(View, Mouse(From));
    TestEqual(TEXT("Demo drag selects center handle"), UI.Selected, 4);
    TArray<double> Times;
    for (int32 I = 0; I < 55; ++I)
    {
        const auto Event = Mouse(From + FVector2D(1 + I % 4, 0));
        const double Before = FPlatformTime::Seconds();
        UI.OnMouseMove(View, Event);
        if (I >= 5) Times.Add((FPlatformTime::Seconds() - Before) * 1000);
    }
    UI.OnMouseButtonUp(View, Mouse(From));
    TestTrue(TEXT("Drag changes geometry"), S.Center[4].Equals(From * 2 + FVector2D(6,0), .01));
    Times.Sort();
    const double Median = (Times[(Times.Num()-1)/2] + Times[Times.Num()/2]) * .5;
    const double P95 = Times[FMath::CeilToInt(.95 * Times.Num()) - 1];
    AddInfo(FString::Printf(TEXT("Demo drag ms median %.3f p95 %.3f"), Median, P95));
    if (FParse::Param(FCommandLine::Get(), TEXT("CarpetBenchmark")))
        TestTrue(TEXT("Demo drag time budget"), Median <= 8 && P95 <= 16.67);
    UI.ResetSelection(); UI.BarrierMode=1;
    Click({0,0});
    TestTrue(TEXT("Rail placed through editor"),!Tool->Layout.Barriers.IsEmpty());
    const auto RailId=Tool->Layout.Barriers.Last().Id;
    Tool->Undo();
    TestFalse(TEXT("Undo removes placed rail"),Tool->Layout.Barriers.ContainsByPredicate([&](const FCarpetBarrier& B){return B.Id==RailId;}));
    Tool->Redo();
    TestTrue(TEXT("Redo restores stable rail identity"),Tool->Layout.Barriers.ContainsByPredicate([&](const FCarpetBarrier& B){return B.Id==RailId;}));
    UI.ResetSelection(); UI.BarrierMode=2;
    Click({100,100});
    TestEqual(TEXT("Independent dot placed"),Tool->Layout.Barriers.Last().Kind,5);
    Tool->Overlay.Reset();
    World->DestroyWorld(false);
    return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
#include "Components/InstancedStaticMeshComponent.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCarpetBarrierTest, "ClubCircuit.Carpet.Barriers",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCarpetBarrierTest::RunTest(const FString& Parameters)
{
    FCarpetBarrier B;
    TestTrue(TEXT("4 ft is fixed length"), FMath::IsNearlyEqual((B.Points()[1]-B.Points()[0]).Size(),121.92,.001));
    B.Kind=1;
    TestTrue(TEXT("8 ft is fixed length"), FMath::IsNearlyEqual((B.Points()[1]-B.Points()[0]).Size(),243.84,.001));
    for (int32 K=2;K<=4;++K) {
        B.Kind=K; B.bMirror=false; const auto A=B.Points(); B.bMirror=true; const auto M=B.Points();
        TestTrue(TEXT("Bend mirrors without stretching"), FMath::IsNearlyEqual(A.Last().X,M.Last().X,.001) &&
            FMath::IsNearlyEqual(A.Last().Y,-M.Last().Y,.001));
    }
    auto* World=UWorld::CreateWorld(EWorldType::Game,false);
    auto* Tool=World->SpawnActor<ACarpetEditor>();
    Tool->Layout=FCarpetLayout::Demo();
    Tool->Rebuild();
    TestEqual(TEXT("Four visible perimeter walls"),Tool->Walls->GetInstanceCount(),4);
    TestEqual(TEXT("Four containment walls"),Tool->Containment->GetInstanceCount(),4);
    FTransform Wall;
    Tool->Containment->GetInstanceTransform(0,Wall);
    TestTrue(TEXT("Containment five meters tall"),FMath::IsNearlyEqual(Wall.GetScale3D().Z,5.,.001));
    TestEqual(TEXT("Camera passes through containment"),Tool->Containment->GetCollisionResponseToChannel(ECC_Camera),ECR_Ignore);
    Tool->PreviewRails();
    TestTrue(TEXT("Fit generates catalog pieces"),!Tool->RailPreview.IsEmpty());
    FCarpetBarrier Dot; Dot.Kind=5; Dot.Position={0,0};
    Tool->Layout.Barriers.Add(Dot);
    Tool->ApplyRails();
    TestTrue(TEXT("Fit retains independent dot"),Tool->Layout.Barriers.ContainsByPredicate([&](const FCarpetBarrier& V){return V.Id==Dot.Id;}));
    const auto Before=Tool->Layout.Barriers;
    Tool->Layout.Sketch.Center[0].X+=10;
    Tool->Rebuild();
    TestTrue(TEXT("Edge edits require explicit refit"),Tool->Layout.FittedEdges!=Tool->EdgeSignature());
    TestEqual(TEXT("Edge edits preserve placed pieces"),Tool->Layout.Barriers.Num(),Before.Num());
    Tool->Layout.Version=1;
    TestTrue(TEXT("Version one readable"),Tool->Layout.IsReadable());
    Tool->Layout.Version=2;
    const FString Slot=TEXT("CarpetBarrierAutomation");
    const auto* Library=UCarpetLibrary::Read(Slot);
    TestTrue(TEXT("Barrier layout saves"),Library && Library->Write(Slot,Tool->Layout));
    const auto* Loaded=UCarpetLibrary::Read(Slot);
    const auto* Saved=Loaded?Loaded->Layouts.FindByPredicate([&](const FCarpetLayout& L){return L.Id==Tool->Layout.Id;}):nullptr;
    TestTrue(TEXT("Barrier identities survive save"),Saved && Saved->Barriers.Num()==Before.Num() && Saved->Barriers[0].Id==Dot.Id);
    World->DestroyWorld(false);
    return true;
}
#endif
