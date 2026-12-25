#include "CarpetEditor.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "CarpetOverlay.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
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
            const FVector2D At(24 + (4+X)*Scale, 100+Scale*(.5-10./12));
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
    TestTrue(TEXT("Supported dot attaches to rotated ramp"), L.Barriers[Dot].Mount.JumpId == Jumps[0].Id && Tool->CanDrive());
    Tool->EditBarrier(Dot, 5, {100+Draft.Width*.5-5, -40}, 0, false);
    TestTrue(TEXT("Overhanging dot blocks rotated ramp"), Tool->JumpCheck.Invalid.Contains(0) && !Tool->CanDrive());
    Tool->DeleteBarrier(Dot);
    const auto Rail = Tool->PlaceBarrier(0, {200, 200}, 0, false);
    TestTrue(TEXT("Unsupported rail blocks Apply"), !Tool->ApplyProfile(0, Jumps[0]));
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJumpEditorTest, "ClubCircuit.Carpet.JumpEditor",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FJumpEditorTest::RunTest(const FString& Parameters)
{
    auto* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Tool = World->SpawnActor<ACarpetEditor>();
    SAssignNew(Tool->Overlay, SCarpetOverlay).Editor(Tool);
    ON_SCOPE_EXIT { Tool->Overlay.Reset(); World->DestroyWorld(false); };
    auto& UI = *Tool->Overlay;
    const auto& Jumps = Tool->Current().Jumps;
    const auto& History = Tool->LayoutHistory.Past;
    const auto View = FGeometry::MakeRoot(FVector2f(1600,900), FSlateLayoutTransform());
    const auto Side = FGeometry::MakeRoot(FVector2f(900,300), FSlateLayoutTransform());
    auto Mouse = [](FVector2D At) {
        return FPointerEvent(0, At, At, {EKeys::LeftMouseButton}, EKeys::LeftMouseButton, 0, FModifierKeysState());
    };
    auto DragGraph = [&](FVector2D At, FVector2D To, int32 Steps = 1) {
        auto* Rows = UI.Form->GetChildren();
        for (int32 I = 0; I < Rows->Num(); ++I)
        {
            const auto Graph = Rows->GetChildAt(I);
            if (Graph->GetTag() != TEXT("JumpProfileGraph")) continue;
            Graph->OnMouseButtonDown(Side, Mouse(At));
            for (int32 Step = 1; Step <= Steps; ++Step)
                Graph->OnMouseMove(Side, Mouse(FMath::Lerp(At, To, double(Step)/Steps)));
            Graph->OnMouseButtonUp(Side, Mouse(To));
            return;
        }
        AddError(TEXT("Missing jump profile graph"));
    };
    using Type = ECarpetJumpType;
    for (const auto Kind : {Type::DropOff,Type::CornerTabletop})
    {
        const bool bCorner = Kind == Type::CornerTabletop;
        Tool->LoadDoublePractice();
        Tool->DeleteJump(0);
        Tool->ViewWidth = 1600;
        UI.bJumps = true;
        UI.JumpKind = Kind;
        UI.bRightCorner = false;
        UI.OnMouseButtonDown(View, Mouse({700,400}));
        UI.OnMouseMove(View, Mouse({800,450}));
        UI.OnMouseButtonUp(View, Mouse({800,450}));
        if (!TestTrue(TEXT("Place by type and drag from overhead"), Jumps.Num() == 1 &&
            Jumps[0].Type == Kind && Jumps[0].Position.IsNearlyZero() && (!bCorner || Jumps[0].Corner.Turn() == -90))) return false;
        UI.bSettingApproach = true;
        UI.OnMouseButtonDown(View, Mouse({400,450}));
        UI.OnMouseMove(View, Mouse({600,450}));
        UI.OnMouseButtonUp(View, Mouse({600,450}));
        TestTrue(TEXT("Aim a practice approach"), Jumps[0].Spawn().Start.Equals({-400,0},.001) &&
            FJumpValidation::ApproachError(Tool->Current(),0).IsEmpty());
        const int32 Edits = History.Num();
        const auto Original = Jumps[0];
        const auto Press = Mouse(bCorner ? FVector2D(900,425) : FVector2D(735,450));
        UI.OnMouseButtonDoubleClick(View,Press);
        if (!TestTrue(TEXT("Double click the actual surface"), UI.Dialog == SCarpetOverlay::EDialog::Profile)) return false;
        if (bCorner)
        {
            const auto& C = UI.Draft.Corner;
            const FJumpGeometry Shape(Original);
            const double Fit = (900*.67-48)/(C.EntryLength+Shape.DeckTravel+C.ExitLength);
            const FVector2D Lip(24+C.EntryLength*Fit,150-C.Height*Fit*.5);
            DragGraph(Lip, Lip-FVector2D(0,5*Fit));
            TestTrue(TEXT("Drag the deck height"), FMath::IsNearlyEqual(C.Height,30.4,.001));
            // The left-turn exit is the leftmost point of the overhead view.
            const double MinY = -C.DeckWidth*.5-C.ExitLength, MaxY = C.DeckWidth*.5;
            const double Scale = FMath::Min((900*.33-36)/(MaxY-MinY),230/(C.DeckLength+C.EntryLength));
            auto Pixel = [&](FVector2D Local) {
                return FVector2D(751.5+(Local.Y-(MinY+MaxY)*.5)*Scale,150-(Local.X-(C.DeckLength-C.EntryLength)*.5)*Scale);
            };
            DragGraph(Pixel(Shape.InsideRail[0]), Pixel({-C.EntryLength+15,-C.EntryWidth*.5+12}));
            TestTrue(TEXT("Move the inside rail in plan"), FMath::IsNearlyEqual(C.RailInset,12.,.001) &&
                FMath::IsNearlyEqual(C.RailStart,15.,.001));
            auto MoreTurn = UI.Draft;
            MoreTurn.Corner.TurnDegrees = 135;
            DragGraph(Pixel(Shape.Path.Last()), Pixel(FJumpGeometry(MoreTurn).Path.Last()));
            TestTrue(TEXT("Plan exit changes the unfolded profile"), FMath::IsNearlyEqual(C.Turn(),-135.,.001) &&
                !FMath::IsNearlyEqual(FJumpGeometry(UI.Draft).DeckTravel,Shape.DeckTravel,.1));
        }
        else
        {
            const auto& D = UI.Draft.Drop;
            const double Fit = 852/D.Length;
            const FVector2D Toe(24,150+D.Rise*Fit*.5);
            DragGraph(Toe, Toe-FVector2D(10*Fit,0));
            TestTrue(TEXT("Drop handle adjusts only the horizontal run"), FMath::IsNearlyEqual(D.Length,162.4,.001) &&
                D.Rise == Original.Drop.Rise);
            const double NewFit = 852/D.Length;
            const FVector2D Lip(876,150-D.Rise*NewFit*.5);
            DragGraph(Lip, Lip-FVector2D(0,3*NewFit));
            TestTrue(TEXT("Drop lip uses same horizontal and vertical scale"), FMath::IsNearlyEqual(D.Rise,15.7,.001));
        }
        const auto Draft = UI.Draft;
        TestEqual(TEXT("Drags yield a valid draft"), UI.DraftCheck.Problem, FString());
        Tool->CancelJumpProfile();
        TestTrue(TEXT("Cancel discards all handles together"), History.Num() == Edits &&
            FCarpetJump::StaticStruct()->CompareScriptStruct(&Original, &Jumps[0], 0));
        TestTrue(TEXT("Apply all fields in one edit"), Tool->ApplyProfile(0, Draft) && History.Num() == Edits+1);
        Tool->Undo();
        TestTrue(TEXT("Undo restores original dimensions and pose"), FCarpetJump::StaticStruct()->CompareScriptStruct(&Original, &Jumps[0], 0));
        Tool->Redo();
        TestTrue(TEXT("Redo restores both views"), FCarpetJump::StaticStruct()->CompareScriptStruct(&Draft, &Jumps[0], 0));
        Tool->SetJumpYaw(0, 45);
        Tool->ToggleAttachment(0);
        Tool->SetJumpPosition(0,{300,100});
        TestTrue(TEXT("Both new shapes follow the centerline"), Jumps[0].Position.Equals({300,0},.05));
        Tool->DuplicateJump(0,{-300,0});
        Tool->DeleteJump(0);
        TestTrue(TEXT("Independent copy retains its type and approach"),
            Jumps.Num()==1 && Jumps[0].Type==Kind && Jumps[0].Id!=Original.Id && Jumps[0].Spawn().bHasStart);
    }
    // Observe the actual collision mesh when a boundary moves. The nominal
    // dimensions and pose don't change, so stale mesh caching is easy to miss.
    Tool->NewLayout(TEXT("Fitted drop"), {85,40}, 8);
    Tool->PlaceJump(Type::DropOff, {0,0});
    const int32 Rail = int32(EBarrierKind::EightFeet);
    Tool->PlaceBarrier(Rail, {-76,-140}, 0, false);
    Tool->PlaceBarrier(Rail, {-76,130}, 0, false);
    const auto Original = Jumps[0];
    auto Fitted = Original;
    Fitted.bFillLane = true;
    auto MeshFits = [&](double Low, double High) {
        const auto* Section = Tool->Ramps->GetProcMeshSection(0);
        return Section && Section->bEnableCollision && FMath::IsNearlyEqual(Section->SectionLocalBox.Min.Y,Low,.005) &&
            FMath::IsNearlyEqual(Section->SectionLocalBox.Max.Y,High,.005);
    };
    const double Half = Original.Drop.Width*.5;
    TestTrue(TEXT("Ordinary jumps start at the exact requested width"), !Original.bFillLane && MeshFits(-Half,Half));
    TestTrue(TEXT("Fill reaches both rail faces independently"), Tool->ApplyProfile(0,Fitted) && MeshFits(-135,125));
    Tool->Undo();
    TestTrue(TEXT("Undo width mode"), !Jumps[0].bFillLane && MeshFits(-Half,Half));
    Tool->Redo();
    Tool->EditBarrier(1,Rail,{-76,144},0,false);
    TestTrue(TEXT("Moving one rail rebuilds only the affected side"), MeshFits(-135,139));
    Tool->Undo();
    TestTrue(TEXT("Undo rail move restores the side and hit testing"),
        MeshFits(-135,125) && UI.JumpAt({-70,122}) == 0 && UI.JumpAt({-70,128}) == INDEX_NONE);
    auto TooWide = Jumps[0].Drop;
    TooWide.Width = 270;
    TestFalse(TEXT("Filling cannot hide an overlap with the minimum width"), Tool->SetDropOffProfile(0,TooWide));

    Tool->LoadNorCalCCW();
    UI.bJumps = true;
    UI.SlatePrepass(1.f);
    const auto Margins = UI.EditorMargins();
    UI.Selected = 0;
    UI.SlatePrepass(1.f);
    TestTrue(TEXT("Selecting a jump keeps the overhead view stable between clicks"),
        Margins.Equals(UI.EditorMargins(),.01));
    if (!TestTrue(TEXT("Open the fitted turn"), Tool->OpenJumpProfile(0))) return false;
    const auto& Table = Jumps[0];
    auto& Corner = UI.Draft.Corner;
    UI.CommitProfileValue(Corner.RailInset, 2.54, 1.9685);
    UI.CommitProfileValue(Corner.EntryLength, CmPerFoot, 2.79672);
    TestTrue(TEXT("Tabbing through rounded fields preserves exact rail contact"),
        Corner.RailInset == Table.Corner.RailInset && Corner.EntryLength == Table.Corner.EntryLength &&
        UI.DraftCheck.Problem.IsEmpty());
    UI.CommitProfileValue(Corner.Height, 2.54, 7.25);
    TestTrue(TEXT("An actual edit still changes the profile"), FMath::IsNearlyEqual(Corner.Height,7.25*2.54,.00001));
    const FJumpGeometry Shape(Table);
    auto Local = [&](FVector2D P) { return (P - Table.Position).GetRotated(-Table.Yaw); };
    FBox2D Bounds(ForceInit);
    for (const auto& Area : Shape.Footprints)
        for (const auto P : Area.Outline()) Bounds += Local(P);
    const double Scale = FMath::Min((900*.33-36)/Bounds.GetSize().Y,230/Bounds.GetSize().X);
    const auto Tip = Local(Shape.Path.Last()) - Bounds.GetCenter();
    const FVector2D Hit(751.5+Tip.Y*Scale,150-Tip.X*Scale);
    // The first move drops the square turn's automatic rail fit. The second
    // must still rotate about the pivot the driver grabbed.
    DragGraph(Hit, Hit + FVector2D(.2*CmPerFoot*Scale,0), 2);
    TestTrue(TEXT("The fitted turn follows small successive movements without jumping"),
        UI.Draft.Corner.TurnDegrees > 92. && UI.Draft.Corner.TurnDegrees < 93.);
    Tool->CancelJumpProfile();
    if (!Tool->OpenJumpProfile(0)) return false;
    const double Fit = (900*.67-48)/(Corner.EntryLength+Shape.DeckTravel+Corner.ExitLength);
    const FVector2D Peak(24+(Corner.EntryLength+Shape.DeckTravel)*Fit,150-Corner.Height*Fit*.5);
    DragGraph(Peak, Peak+FVector2D(0,1));
    TestTrue(TEXT("A vertical nudge keeps the exact deck length and fit"),
        Corner.DeckLength == Table.Corner.DeckLength && !UI.Draft.FittedSides.IsEmpty());
    Tool->CancelJumpProfile();
    if (!Tool->OpenJumpProfile(0)) return false;
    DragGraph(Peak, Peak+FVector2D(.2*CmPerFoot*Fit,0), 2);
    TestTrue(TEXT("Small deck drags change the nominal length continuously and keep the exit width"),
        Corner.DeckLength > Table.Corner.DeckLength && Corner.DeckLength < Table.Corner.DeckLength+CmPerFoot &&
        Corner.ExitWidth == Table.Corner.ExitWidth);
    const FJumpGeometry Longer(UI.Draft);
    const auto& Deck = Longer.Surfaces[1].Area;
    const auto& Exit = Longer.Surfaces[2].Area;
    TestTrue(TEXT("The fitted profile follows the pointer and keeps a sealed deck and exit"),
        UI.DraftCheck.Problem.IsEmpty() && !UI.Draft.FittedSides.IsEmpty() &&
        FMath::IsNearlyEqual(Longer.DeckTravel, Shape.DeckTravel+.2*CmPerFoot, .001) &&
        Deck.Point(0,1).Equals(Exit.Point(0,1),.001) && Deck.Point(1,1).Equals(Exit.Point(0,0),.001));
    Tool->CancelJumpProfile();
    return true;
}
#endif
