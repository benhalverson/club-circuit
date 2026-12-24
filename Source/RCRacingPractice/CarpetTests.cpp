#include "CarpetLayout.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "CarpetEditor.h"
#include "CarpetOverlay.h"
#include "PracticeUI.h"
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
        S.Start.Equals(FVector2D(64, 4) * CmPerFoot - L.Room * .5, .01) && S.Yaw == 180);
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
        S.bTimingLoop = true;
        S.LoopKey = End ? .25 : 1.25;
        S.SectorKeys = {.5,1.5};
        S.RemoveCenter(End);
        Build();
        TestTrue(TEXT("Open endpoint removal keeps the surviving split"),
            S.LoopKey == .25 && S.SectorKeys.Num() == 1 && S.SectorKeys[0] == .5);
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
    for (FVector2f Pixels : {FVector2f(1200,602), FVector2f(1519,959), FVector2f(1920,1080),
        FVector2f(2560,1440), FVector2f(3840,2160)})
    {
        const float DPI = Pixels.Y / 1080.f;
        const FGeometry Docked = FGeometry::MakeRoot(Pixels / DPI, FSlateLayoutTransform(DPI));
        const float Scale = PracticeUI::ControlScale(Docked, 844.f) * DPI;
        TestTrue(TEXT("Profile text has a physical minimum without clipping the dialog"),
            Scale >= 1.279f && Scale * 844.f <= Pixels.X + .1f);
    }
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
    Tool->ViewOffset = {0, 72};
    TestTrue(TEXT("The center of the visible carpet picks the pan target"),
        UI.World(View, Mouse({0, -72})).Equals(Tool->Pan, .001));
    Tool->ViewOffset = FVector2D::ZeroVector;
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
    UI.OnKeyChar(View, Help);
    const FKeyEvent CloseHelp(EKeys::Escape, FModifierKeysState(), 0, false, 0, 0);
    TestTrue(TEXT("Escape closes help and keeps selection"), UI.OnKeyDown(View,CloseHelp).IsEventHandled()
        && UI.Dialog==EDialog::None && UI.Selected==0);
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
    UI.ResetSelection(); UI.BarrierMode = SCarpetOverlay::EBarrierMode::Rails;
    Click({0,0});
    TestTrue(TEXT("Rail placed through editor"),!Tool->Layout.Barriers.IsEmpty());
    const auto RailId=Tool->Layout.Barriers.Last().Id;
    Tool->Undo();
    TestFalse(TEXT("Undo removes placed rail"),Tool->Layout.Barriers.ContainsByPredicate([&](const FCarpetBarrier& B){return B.Id==RailId;}));
    Tool->Redo();
    TestTrue(TEXT("Redo restores stable rail identity"),Tool->Layout.Barriers.ContainsByPredicate([&](const FCarpetBarrier& B){return B.Id==RailId;}));
    UI.ResetSelection(); UI.BarrierMode = SCarpetOverlay::EBarrierMode::Dots;
    Click({100,100});
    TestEqual(TEXT("Independent dot placed"),Tool->Layout.Barriers.Last().IsDot(), true);
    Tool->PreviewRails();
    TestTrue(TEXT("Preview clears committed selection"), UI.Selected == INDEX_NONE &&
        UI.BarrierMode == SCarpetOverlay::EBarrierMode::Rails);
    const auto Committed = Tool->Layout.Barriers;
    UI.OnKeyDown(View, FKeyEvent(EKeys::Delete, FModifierKeysState(), 0, false, 0, 0));
    const int32 Count = Tool->Preview->Rails.Num();
    if (TestTrue(TEXT("Preview pieces available"), Count > 0))
    {
        Click(Tool->Preview->Rails[0].Point(.5) / 2.);
        UI.OnKeyDown(View, FKeyEvent(EKeys::Delete, FModifierKeysState(), 0, false, 0, 0));
        TestEqual(TEXT("Delete only affects preview"), Tool->Preview->Rails.Num(), Count - 1);
        Tool->Undo();
        TestEqual(TEXT("Undo stays in preview"), Tool->Preview->Rails.Num(), Count);
    }
    Tool->CancelPreview();
    TestTrue(TEXT("Committed rails and dots protected"), Tool->Layout.Barriers.Num() == Committed.Num() &&
        Tool->Layout.Barriers[0].Id == RailId && Tool->Layout.Barriers.Last().Id == Committed.Last().Id);
    Tool->LoadDemo();
    Tool->ViewWidth = 3200;
    UI.bTiming = true;
    Click({-175,225});
    if (!TestTrue(TEXT("Place timing stripe"), Tool->HasTimingLoop())) return false;
    UI.bSectors = true;
    Click({-280,225});
    Click({0,-225});
    if (!TestEqual(TEXT("Place sector lines"), Tool->SectorLineCount(), 2)) return false;
    TestTrue(TEXT("Reject duplicate line and loop on split"),
        Tool->PlaceSectorLine({0,-450}) == INDEX_NONE && !Tool->PlaceTimingLoop({0,-450},false));
    const auto Original = S.SectorKeys;
    Drag({-280,225},{-325,225});
    TestTrue(TEXT("Dragging changes just the chosen split"),
        S.SectorKeys[0] != Original[0] && S.SectorKeys[1] == Original[1]);
    Tool->Undo();
    TestTrue(TEXT("One undo restores the drag"),S.SectorKeys == Original);
    Tool->Redo();
    UI.OnKeyDown(View,FKeyEvent(EKeys::R,FModifierKeysState(),0,false,0,0));
    TestTrue(TEXT("R renumbers the splits"),Tool->TimingLoop && Tool->TimingLoop->Sectors.Num()==2 &&
        Tool->TimingLoop->Sectors[0].EditorIndex == 1 && S.bReverseLoop);
    Click({0,-225});
    UI.OnKeyDown(View,FKeyEvent(EKeys::Delete,FModifierKeysState(),0,false,0,0));
    TestTrue(TEXT("Delete only the selected split"),Tool->HasTimingLoop() && Tool->SectorLineCount()==1);
    Tool->ToggleLoop();
    TestTrue(TEXT("Open circuit keeps dormant split"),!Tool->HasTimingLoop() && Tool->SectorLineCount()==1);
    Tool->ToggleLoop();
    TestTrue(TEXT("Reclosing restores timing"),Tool->HasTimingLoop() && Tool->SectorLineCount()==1);
    Tool->DeleteTimingLoop();
    TestTrue(TEXT("Deleting the loop removes timing"),!Tool->HasTimingLoop() && Tool->SectorLineCount()==0);
    Tool->Undo();
    TestTrue(TEXT("Undo restores timing and sector"),Tool->HasTimingLoop() && Tool->SectorLineCount()==1);
    // A reshaped lane can bring previously clear lines together. Reopen
    // without undo history and repair the split without losing the loop.
    Tool->LoadNorCalCCW();
    auto Back = [&](double Feet) { return FVector2D(Feet,4)*CmPerFoot - Tool->Layout.Room*.5; };
    if (!TestTrue(TEXT("Place timing on Nor-Cal"),Tool->PlaceTimingLoop(Back(57),false) &&
        Tool->PlaceSectorLine(Back(44))==0 && Tool->PlaceSectorLine(Back(38))==1)) return false;
    auto Reshaped = Tool->Layout;
    Reshaped.Sketch.SectorKeys[1] = Reshaped.Sketch.SectorKeys[0]+.0001;
    Tool->Install(Reshaped,false);
    TestTrue(TEXT("Conflicting splits remain selectable and block driving"),Tool->TimingLoop &&
        Tool->TimingLoop->OverlapCount==1 && !Tool->CanDrive() && Tool->LayoutHistory.Past.IsEmpty());
    TestTrue(TEXT("Stale selection cannot create another split"),
        !Tool->MoveSectorLine(2,Back(28),true) && Tool->SectorLineCount()==2);
    TestTrue(TEXT("Move the conflicting split and preserve the other lines"),
        Tool->MoveSectorLine(1,Back(38),true) && Tool->TimingLoop && !Tool->TimingLoop->OverlapCount &&
        Tool->SectorLineCount()==2 && Tool->CanDrive());
    Tool->Undo();
    TestTrue(TEXT("Deleting just the conflicting split also restores driving"),
        Tool->DeleteSectorLine(1) && Tool->HasTimingLoop() && Tool->SectorLineCount()==1 && Tool->CanDrive());
    Tool->Overlay.Reset();
    World->DestroyWorld(false);
    return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
#include "Components/InstancedStaticMeshComponent.h"
#include "ProceduralMeshComponent.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCarpetBarrierTest, "ClubCircuit.Carpet.Barriers",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCarpetBarrierTest::RunTest(const FString& Parameters)
{
    using Kind = EBarrierKind;
    FCarpetBarrier B;
    TestTrue(TEXT("4 ft is fixed length"), FMath::IsNearlyEqual((B.Point(1)-B.Point(0)).Size(), 121.92, .001));
    B.SetType(Kind::EightFeet);
    TestTrue(TEXT("8 ft is fixed length"), FMath::IsNearlyEqual((B.Point(1)-B.Point(0)).Size(), 243.84, .001));
    for (auto Type : {Kind::Bend45, Kind::Bend90, Kind::Bend135})
    {
        B.SetType(Type);
        B.bMirror = false;
        const auto A = B.Point(1);
        B.bMirror = true;
        TestTrue(TEXT("Bend mirrors without stretching"), B.Point(1).Equals({A.X, -A.Y}, .001));
    }

    auto* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Tool = World->SpawnActor<ACarpetEditor>();
    SAssignNew(Tool->Overlay, SCarpetOverlay).Editor(Tool);
    auto& L = Tool->Layout;
    L.Id = FGuid::NewGuid();
    L.Name = TEXT("Rail tests");
    for (double X : {-243.84, 243.84}) Tool->AddCenter({X, 0});
    Tool->PlaceStart({0, 0}, 0);
    TestEqual(TEXT("Four visible perimeter walls"), Tool->Walls->GetInstanceCount(), 4);
    TestEqual(TEXT("Four containment walls"), Tool->Containment->GetInstanceCount(), 4);
    FTransform Wall;
    Tool->Containment->GetInstanceTransform(0, Wall);
    TestTrue(TEXT("Containment five meters tall"), FMath::IsNearlyEqual(Wall.GetScale3D().Z, 5., .001));
    TestEqual(TEXT("Camera passes through containment"), Tool->Containment->GetCollisionResponseToChannel(ECC_Camera), ECR_Ignore);
    auto CheckWidth = [&](double Feet) {
        const auto Width = Tool->RailClearance({0, 0});
        TestTrue(*FString::Printf(TEXT("Finite rail clearance %.2f ft"), Feet),
            Width && FMath::IsNearlyEqual(Width.GetValue() / CmPerFoot, Feet, .005));
    };
    Tool->PlaceBarrier(int32(Kind::EightFeet), {0, 126.92}, 0, false);
    Tool->PlaceBarrier(int32(Kind::Bend90), {-29.95, -130}, 0, false);
    CheckWidth(7.28);
    Tool->EditBarrier(1, int32(Kind::EightFeet), {0, -126.92}, 0, false);
    CheckWidth(8.);
    Tool->EditBarrier(1, int32(Kind::FourFeet), {0, -110}, 90, false);
    CheckWidth((121.92 + 110 - 61.06) / CmPerFoot);
    Tool->EditBarrier(1, int32(Kind::FourFeet), {0, -100}, 45, false);
    CheckWidth((121.92 + 100 - 5 * FMath::Sqrt(2.)) / CmPerFoot);
    Tool->EditBarrier(1, int32(Kind::EightFeet), {1292 - 121.92, 0}, 0, false);
    TestTrue(TEXT("Rail cap with 3.3 cm clearance"), Tool->CanDrive());
    Tool->PlaceBarrier(int32(Kind::Dot), {0, L.Room.Y * .5 - 10}, 0, false);
    TestTrue(TEXT("15 cm dot warns and blocks drive"), Tool->DriveCheck.Invalid.Contains(2) && !Tool->CanDrive());
    Tool->EditBarrier(2, int32(Kind::Dot), {32, 0}, 0, false);
    TestTrue(TEXT("Dot touches nose"), !Tool->CanDrive() && Tool->DriveCheck.bStartBlocked);
    Tool->PlaceStart({0, 0}, 90);
    TestTrue(TEXT("Dot clear after rotation"), Tool->CanDrive());
    Tool->EditBarrier(2, int32(Kind::Dot), {300, 0}, 0, false);
    Tool->EditBarrier(1, int32(Kind::FourFeet), {0, -22}, 0, false);
    TestTrue(TEXT("Rotated nose hits rail"), !Tool->CanDrive() && !Tool->Drive());
    Tool->PlaceStart({0, 0}, 0);
    TestTrue(TEXT("Parallel rail clear"), Tool->CanDrive());

    auto Same = [](const TArray<FCarpetBarrier>& A, const TArray<FCarpetBarrier>& Other) {
        if (A.Num() != Other.Num()) return false;
        for (int32 I = 0; I < A.Num(); ++I)
            if (A[I].Id != Other[I].Id || A[I].Type() != Other[I].Type() || A[I].Position != Other[I].Position ||
                A[I].Yaw != Other[I].Yaw || A[I].bMirror != Other[I].bMirror) return false;
        return true;
    };
    const auto Before = L.Barriers;
    Tool->PreviewRails();
    auto Apply = FindTaggedWidget(*Tool->Overlay, TEXT("CarpetApply"));
    auto Enabled = [&]() { Apply->UpdateAllAttributes(); return Apply->IsEnabled() && Tool->CanApplyRails(); };
    if (!TestTrue(TEXT("Exact open fit"), Apply && Tool->Preview->Rails.Num() == 4 && Enabled()))
    {
        World->DestroyWorld(false);
        return false;
    }
    CheckWidth(8.);
    TestTrue(TEXT("Preview locks layout"), !Tool->Drive() && !Tool->SaveLayout(TEXT("")) &&
        Tool->PlaceBarrier(int32(Kind::Dot), {0, 0}, 0, false) == INDEX_NONE);
    const auto First = Tool->Preview->Rails[0];
    auto Shift = [&](FVector2D D) { Tool->EditBarrier(0, int32(First.Type()), First.Position + D, First.Yaw, false); };
    Tool->DeleteBarrier(0);
    TestTrue(TEXT("Reinsert at the open end"), Tool->PlaceBarrier(int32(First.Type()), First.Position, First.Yaw, false) == 0 && Enabled());
    Tool->EditBarrier(0, int32(Kind::Bend135), First.Position, 45, true);
    TestTrue(TEXT("Preview swap, rotate and mirror"), Tool->Preview->Rails[0].Type() == Kind::Bend135 &&
        Tool->Preview->Rails[0].bMirror && Tool->Preview->Rails[0].Yaw == 45 && !Enabled());
    Tool->Undo();
    Shift({-.1, 0});
    TestTrue(TEXT("1 mm joint accepted"), Enabled());
    Shift({-.101, 0});
    TestTrue(TEXT("Gap disables Apply"), !Enabled() && Tool->Preview->Validation.Gaps.Num() == 1);
    Tool->ApplyRails();
    TestTrue(TEXT("API rejects invalid fit"), Tool->Preview && Same(Before, L.Barriers));
    Tool->NextConflict();
    TestTrue(TEXT("Conflict navigation follows the endpoint"), Tool->Pan.Equals(Tool->Preview->Validation.Gaps[0].To, .01));
    Shift({10, 0});
    TestTrue(TEXT("Overlap blocks Apply"), !Enabled() && Tool->Preview->Validation.Overlaps.Num() == 1);
    Shift({0, -600});
    TestTrue(TEXT("Outside blocks Apply"), !Enabled() && Tool->Preview->Validation.Outside == 1);
    Tool->Undo();
    TestTrue(TEXT("Local undo"), Tool->Preview->Validation.Overlaps.Num() == 1);
    Tool->Redo();
    TestTrue(TEXT("Local redo"), Tool->Preview->Validation.Outside == 1);
    Tool->CancelPreview();
    TestTrue(TEXT("Cancel restores exact state"), Same(Before, L.Barriers) && Tool->Rails->IsVisible());
    Tool->PreviewRails();
    Shift({0, 5});
    Shift({0, 0});
    TestTrue(TEXT("Fix final conflict"), Enabled());
    Tool->ApplyRails();
    const auto After = L.Barriers;
    TestTrue(TEXT("Fit retains independent dot"), After.Num() == 5 && After[0].Id == Before[2].Id);
    Tool->Undo();
    TestTrue(TEXT("Single undo restores all properties"), Same(Before, L.Barriers) && L.FittedEdges.IsEmpty());
    Tool->Redo();
    TestTrue(TEXT("Redo restores fit and IDs"), Same(After, L.Barriers) && L.FittedEdges == Tool->EdgeSignature());
    L.Sketch.Center[0].X += 10;
    Tool->Rebuild();
    TestTrue(TEXT("Edge edits require explicit refit"), L.FittedEdges != Tool->EdgeSignature() && Same(After, L.Barriers));
    L.Version = 1;
    TestTrue(TEXT("Version one readable"), L.IsReadable());
    L.Version = 2;
    const FString Slot = TEXT("CarpetBarrierAutomation");
    const auto* Library = UCarpetLibrary::Read(Slot);
    TestTrue(TEXT("Barrier layout saves"), Library && Library->Write(Slot, L));
    const auto* Loaded = UCarpetLibrary::Read(Slot);
    const auto* Saved = Loaded ? Loaded->Layouts.FindByPredicate([&](const FCarpetLayout& Item) { return Item.Id == L.Id; }) : nullptr;
    TestTrue(TEXT("Every barrier property survives save"), Saved && Same(After, Saved->Barriers));

    L.Barriers.Reset();
    L.Sketch.Center.Last().X = 1295;
    Tool->PlaceStart({1286, 0}, 0);
    TestTrue(TEXT("Inside lane but through wall"), Tool->Geometry.CanDrive() && !Tool->CanDrive() && !Tool->Drive());
    Tool->PlaceStart(L.Room * .5 - FVector2D(21, 21), 45);
    TestTrue(TEXT("Rotated footprint at corner"), Tool->DriveCheck.bStartBlocked);

    TArray<FVector2D> Corner{{-121.92, -35}};
    for (int32 I = 0; I <= 90; ++I) Corner.Add(FVector2D(0, -35).GetRotated(I));
    Corner.Add({35, 243.84});
    TArray<FCarpetBarrier> Chain;
    CarpetRail::Fit(Corner, 5., false, Chain);
    CarpetRail::Connect(Chain, false, L.Room);
    if (TestEqual(TEXT("Catalog corner count"), Chain.Num(), 3))
    {
        TestTrue(TEXT("Offset arc and tangent straights"), Chain[0].Type() == Kind::FourFeet &&
            Chain[1].Type() == Kind::Bend90 && Chain[2].Type() == Kind::EightFeet &&
            Chain[1].Point(0).Equals({0, -30}, .05) && Chain[2].Point(0).Equals({30, 0}, .05) &&
            Chain[2].Point(1).Equals({30, 243.84}, .05));
        Chain.AddDefaulted_GetRef().Position = {-500, 0};
        CarpetRail::FValidation Check;
        Check.Validate(Chain, 3, L, Tool->Geometry);
        TestTrue(TEXT("Adjacent straights and bend have no conflicts"), Check.IsValid());
        L.Sketch.bClosed = true;
        Check.Validate(Chain, 3, L, Tool->Geometry);
        TestEqual(TEXT("Both seams required"), Check.Gaps.Num(), 2);
    }

    L = FCarpetLayout();
    for (double X : {365.76, -365.76}) L.Sketch.InsertCenter(L.Sketch.Center.Num(), {X, 0}, L.Lane);
    Tool->Rebuild();
    Tool->PreviewRails();
    if (TestEqual(TEXT("Three straights per edge"), Tool->Preview->Rails.Num(), 6))
    {
        const auto Middle = Tool->Preview->Rails[1];
        Tool->DeleteBarrier(1);
        const int32 Added = Tool->PlaceBarrier(int32(Kind::EightFeet), Middle.Position, 0, false);
        Tool->EditBarrier(Added, int32(Kind::EightFeet), Middle.Position, 180, false);
        TestTrue(TEXT("Reverse run accepts replacement after rotating"), Added == 1 && Tool->CanApplyRails());
        Tool->Undo();
        Tool->Undo();
        Tool->Undo();
        // Spread the two neighbours 0.8 mm each, still within tolerance on both ends.
        for (int32 I : {0, 2})
        {
            const auto& P = Tool->Preview->Rails[I];
            Tool->EditBarrier(I, int32(P.Type()), P.Position + FVector2D(I ? -.08 : .08, 0), P.Yaw, false);
        }
        TestTrue(TEXT("Both ends within 1 mm"), Tool->CanApplyRails());
        Tool->MoveBarrier(1, Middle.Position + FVector2D(0, 6), true);
        Tool->MoveBarrier(1, Middle.Position, false);
        TestTrue(TEXT("Drag preserves two valid connections"), Tool->CanApplyRails());
        Tool->EditBarrier(0, int32(Kind::EightFeet), {843.94, 100}, 180, false);
        Tool->EditBarrier(2, int32(Kind::EightFeet), {356.06, 100}, 180, false);
        Tool->MoveBarrier(1, {600, 100}, true);
        TestTrue(TEXT("Snap preserves two exact 1 mm joints"), Tool->CanApplyRails());
    }
    Tool->CancelPreview();

    TArray<FCarpetBarrier> ShortRun;
    CarpetRail::Fit({{0, 0}, {8.5 * CmPerFoot, 0}}, 5, false, ShortRun);
    TestTrue(TEXT("Straight edge does not turn into a series of bends"),
        ShortRun.Num() == 1 && ShortRun[0].Type() == Kind::EightFeet);

    CarpetRail::FValidation Joints;
    TArray<FCarpetBarrier> TwoRuns;
    auto AddPiece = [&](Kind Type, FVector2D Start, double Yaw) {
        auto& P = TwoRuns.AddDefaulted_GetRef();
        P.SetType(Type);
        P.Yaw = Yaw;
        P.Position = Start - P.LocalPoint(0).GetRotated(Yaw);
        return P.Point(1);
    };
    auto End = AddPiece(Kind::FourFeet, {-121.92, 0}, 0);
    AddPiece(Kind::FourFeet, End, 89);
    AddPiece(Kind::FourFeet, {500, 0}, 0);
    Joints.Validate(TwoRuns, 2, L, Tool->Geometry);
    TestEqual(TEXT("Near perpendicular straights overlap beyond the joint"), Joints.Overlaps.Num(), 1);
    TwoRuns[1].Configure(int32(Kind::Bend45), End, 90, true);
    Joints.Validate(TwoRuns, 2, L, Tool->Geometry);
    TestEqual(TEXT("Perpendicular mirrored bend crosses the straight"), Joints.Overlaps.Num(), 1);
    TwoRuns.Reset();
    End = AddPiece(Kind::Bend135, {0, 0}, 0);
    AddPiece(Kind::Bend135, End, 180);
    End = {500, 0};
    for (int32 Yaw : {0, 90, 180, 270}) End = AddPiece(Kind::Bend90, End, Yaw);
    L.Sketch.bClosed = true;
    Joints.Validate(TwoRuns, 2, L, Tool->Geometry);
    TestTrue(TEXT("Both intentional joints of two bends are valid"), Joints.IsValid());

    Tool->LoadNorCalCCW();
    TestEqual(TEXT("Preset jumps clear of each other and the barriers"), Tool->JumpCheck.Problem, FString());
    TestTrue(TEXT("Photo preset ready to drive"), Tool->CanDrive());
    TestEqual(TEXT("Three doubles"), L.Jumps.FilterByPredicate([](const FCarpetJump& J) {
        return J.Type == ECarpetJumpType::Double;
    }).Num(), 3);
    TestEqual(TEXT("Green corner markers"), Tool->Dots->GetInstanceCount(), 21);
    TestTrue(TEXT("Shared rails replace lane paint"), Tool->Rails->GetInstanceCount() > 0 && !Tool->Paint->IsVisible());
    auto Floor = [&](double X, double Y) { return FVector2D(X, Y) * CmPerFoot - L.Room * .5; };
    auto HasPiece = [&](Kind Type, FVector2D From, FVector2D To) {
        return L.Barriers.ContainsByPredicate([&](const auto& Piece) {
            return Piece.Type() == Type && Piece.Point(0).Equals(From, 2) && Piece.Point(1).Equals(To, 2);
        });
    };
    TestTrue(TEXT("Rounded approach ends in one diagonal"),
        HasPiece(Kind::Bend45, Floor(75.56, 34.39), Floor(76.26, 34.10)) &&
        HasPiece(Kind::EightFeet, Floor(76.26, 34.10), Floor(81.91, 28.45)));
    TestTrue(TEXT("Island sides meet at a rounded nose in front of the double"),
        HasPiece(Kind::EightFeet, Floor(68.68, 16.17), Floor(71.74, 23.56)) &&
        HasPiece(Kind::Bend135, Floor(71.74, 23.56), Floor(73.56, 23.56)) &&
        HasPiece(Kind::EightFeet, Floor(73.56, 23.56), Floor(76.62, 16.17)));
    TestTrue(TEXT("Short opposing rail stops before the front straight"),
        HasPiece(Kind::FourFeet, Floor(62.75, 27.75), Floor(62.75, 31.75)));
    for (const auto Marker : {Floor(81.91, 28.45), Floor(70.33, 17.17), Floor(74.97, 17.17),
        Floor(72.65, 22.56), Floor(62.75, 27.75), Floor(62.75, 31.75)})
        TestTrue(TEXT("Green marker at the hairpin, island or opposing rail"), HasPiece(Kind::Dot, Marker, Marker));
    const auto* Bank = Tool->WallRides->GetProcMeshSection(0);
    TestTrue(TEXT("Raised bank has collision"), Bank && Bank->bEnableCollision && Bank->SectionLocalBox.Max.Z > 90);
    for (int32 I = 0; I < Tool->WallRides->GetNumSections(); ++I)
        TestTrue(TEXT("Bank, stripe and guard stay on the left"),
            Tool->WallRides->GetProcMeshSection(I)->SectionLocalBox.Max.X < 0);
    const double FlatEdge = -L.Room.X * .5;
    TestTrue(TEXT("Entire flat lane remains inside the wall ride"), Bank &&
        FMath::IsNearlyEqual(double(Bank->SectionLocalBox.Max.X), FlatEdge, .01) &&
        FMath::IsNearlyEqual(double(Bank->SectionLocalBox.Min.X), FlatEdge - L.Lane, .01));
    TestTrue(TEXT("High line reaches the stand end of the room"), Bank &&
        FMath::IsNearlyEqual(double(Bank->SectionLocalBox.Max.Y), L.Room.Y * .5, .01) &&
        Bank->ProcVertexBuffer.ContainsByPredicate([&](const FProcMeshVertex& V) {
            return V.Position.X <= FlatEdge - L.Lane + .01 && V.Position.Y >= 14 * CmPerFoot;
        }));
    TestEqual(TEXT("No wall across the left bank"), Tool->Walls->GetInstanceCount(), 3);
    TestEqual(TEXT("No hidden barrier across the left bank"), Tool->Containment->GetInstanceCount(), 3);
    for (const auto Tip : {FVector2D(8.15, 33), FVector2D(16.2, 38.4)})
    {
        const auto ExpectedTip = Tip * CmPerFoot - L.Room * .5;
        TestTrue(TEXT("Rail and green marker reach the annotated divider tip"),
            L.Barriers.ContainsByPredicate([&](const auto& B) { return B.IsDot() && B.Position.Equals(ExpectedTip, 4); }) &&
            L.Barriers.ContainsByPredicate([&](const auto& B) { return !B.IsDot() && B.Point(1).Equals(ExpectedTip, 4); }));
    }
    for (int32 I = 0; I < L.Jumps.Num(); ++I)
    {
        const auto& Jump = L.Jumps[I];
        double Distance;
        const double Key = Tool->Geometry.Paths[0].NearestKey(Jump.Position, Distance);
        FVector2D Forward;
        Tool->Geometry.Frame(Key, Forward);
        if (Jump.Type == ECarpetJumpType::CornerTabletop)
        {
            const auto Entry = Jump.World({-Jump.Corner.EntryLength*.5,0});
            const auto MidKey = Tool->Geometry.Paths[0].NearestKey(Entry, Distance);
            Tool->Geometry.Frame(MidKey, Forward);
            TestTrue(TEXT("Table entry carries CCW traffic clear of its inside rail"),
                Distance + 18 + Jump.Corner.RailInset + CarpetRail::Width*.5 < Jump.Corner.EntryWidth*.5 &&
                (Forward | FVector2D(1,0).GetRotated(Jump.Yaw)) > .98);
        }
        else TestTrue(TEXT("Lip aligned with CCW traffic"), Distance < 15 && (Forward | FVector2D(1,0).GetRotated(Jump.Yaw)) > .98);
        TestTrue(TEXT("Practice approach is clear"), FJumpValidation::ApproachError(L,I).IsEmpty());
    }
    // Check the usable width against collision as well as the editable lane.
    const auto& Path = Tool->Geometry.Paths[0];
    double Offset;
    const double Approach = Path.NearestKey(Floor(48, 38.7), Offset);
    const double Exit = Path.NearestKey(Floor(58.17, 25.38), Offset);
    double MinWidth = DBL_MAX, MinClearance = DBL_MAX;
    for (int32 I = 0; I < Path.Points.Num(); ++I)
    {
        if (Path.Keys[I] < Approach || Path.Keys[I] > Exit) continue;
        const auto Lane = Tool->Geometry.Measure(Path.Keys[I]);
        MinWidth = FMath::Min(MinWidth, Lane ? Lane->Width() : 0.);
        MinClearance = FMath::Min(MinClearance, (L.Room * .5 - Path.Points[I].GetAbs()).GetMin());
    }
    for (const auto& Piece : L.Barriers)
    {
        const CarpetRail::FShape Shape(Piece);
        double Clearance = DBL_MAX;
        for (int32 I = 0; I < Path.Points.Num(); ++I)
        {
            const double Distance = Shape.Distance(Path.Points[I]);
            Clearance = FMath::Min(Clearance, Distance);
            if (Path.Keys[I] >= Approach && Path.Keys[I] <= Exit)
                MinClearance = FMath::Min(MinClearance, Distance);
        }
        const auto Feet = (Piece.Position + L.Room * .5) / CmPerFoot;
        TestTrue(*FString::Printf(TEXT("Centerline clearance at %.2f, %.2f ft is %.2f cm (need 23 cm)"),
            Feet.X, Feet.Y, Clearance), Clearance >= 23);
    }
    AddInfo(FString::Printf(TEXT("Chicane: minimum drawn width %.3f ft, closest obstacle %.3f ft from center"),
        MinWidth / CmPerFoot, MinClearance / CmPerFoot));
    TestTrue(TEXT("Eight feet through the hairpin and chicane"),
        Approach < Exit && MinWidth >= 8 * CmPerFoot && MinClearance >= 4 * CmPerFoot);
    for (const auto Flat : {FVector2D(11, 4), FVector2D(4.1, 11), FVector2D(4.1, 30),
        FVector2D(8.15, 35.85), FVector2D(12.2, 30)})
    {
        const auto Position = Flat * CmPerFoot - L.Room * .5;
        double Distance;
        Tool->Geometry.Paths[0].NearestKey(Position, Distance);
        TestTrue(TEXT("Centerline follows both legs and the deep hairpin"), Distance < 5);
        Tool->PlaceStart(Position, 90);
        TestTrue(TEXT("Flat line clear from the back straight through the hairpin"), Tool->CanDrive());
        Tool->Undo();
    }
    Tool->PlaceStart(FVector2D(77, 2) * CmPerFoot - L.Room * .5, 180);
    TestTrue(TEXT("Right corner has no wall ride exclusion"), Tool->CanDrive());
    Tool->Undo();
    TestTrue(TEXT("Undo restores clear start"), Tool->CanDrive());
    Tool->PreviewRails();
    Tool->ConnectRails();
    const auto& V = Tool->Preview->Validation;
    AddInfo(FString::Printf(TEXT("Nor-Cal: %d rails, %d gaps, %d overlaps, %d outside"),
        Tool->Preview->Rails.Num(), V.Gaps.Num(), V.Overlaps.Num(), V.Outside));
    for (int32 I : V.Invalid)
    {
        const auto& Rail = Tool->Preview->Rails[I];
        for (int32 J = 0; J < L.Jumps.Num(); ++J)
        {
            if (!FJumpGeometry(Tool->Preview->Candidate.Jumps[J]).Hits(CarpetRail::FShape(Rail))) continue;
            AddInfo(FString::Printf(TEXT("Fit piece %d obstructs section %d from %s to %s (ft)"),
                I, J+1, *((Rail.Point(0)+L.Room*.5)/CmPerFoot).ToString(),
                *((Rail.Point(1)+L.Room*.5)/CmPerFoot).ToString()));
        }
    }
    for (auto Pair : V.Overlaps)
    {
        const auto& A = Tool->Preview->Rails[Pair.X];
        const auto& C = Tool->Preview->Rails[Pair.Y];
        AddInfo(FString::Printf(TEXT("Conflict %d vs %d at %.2f %.2f yaw %.2f turn %.2f / %.2f %.2f yaw %.2f turn %.2f"),
            Pair.X, Pair.Y, A.Position.X, A.Position.Y, A.Yaw, A.Turn(), C.Position.X, C.Position.Y, C.Yaw, C.Turn()));
    }
    TestTrue(TEXT("Nor-Cal fit closes"), Tool->CanApplyRails());
    Tool->DeleteBarrier(0);
    TestFalse(TEXT("Closed seam cannot be left open"), Tool->CanApplyRails());
    Tool->Undo();
    TestTrue(TEXT("Restored loop valid"), Tool->CanApplyRails());
    const auto Fitted = Tool->Preview->Candidate.Jumps;
    const auto BeforeFit = L.Jumps[1].EndWidths();
    TestTrue(TEXT("Preview refits the outline without changing the installed jump"),
        !Tool->Ramps->IsVisible() && Fitted[1].EndWidths() != BeforeFit);
    Tool->ApplyRails();
    TestTrue(TEXT("Applied jumps use the same rails as the preview"), Tool->Ramps->IsVisible() && Tool->CanDrive());
    for (int32 I = 0; I < L.Jumps.Num(); ++I)
        TestTrue(TEXT("Applied footprint agrees with preview"),
            FCarpetJump::StaticStruct()->CompareScriptStruct(&Fitted[I],&L.Jumps[I],0));
    Tool->Undo();
    TestTrue(TEXT("Undo refit restores full-width preset"), L.Jumps[1].EndWidths().Equals(BeforeFit,.001));
    Tool->LoadDemo();
    TestEqual(TEXT("Plain room restores the left perimeter"), Tool->Containment->GetInstanceCount(), 4);
    TestTrue(TEXT("Switching layouts clears banks and restores lane paint"),
        Tool->WallRides->GetNumSections() == 0 && Tool->Paint->IsVisible());
    Tool->Overlay.Reset();
    World->DestroyWorld(false);
    return true;
}
#endif
