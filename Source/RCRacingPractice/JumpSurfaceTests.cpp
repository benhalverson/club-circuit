#include "CarpetEditor.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNorCalJumpTest, "ClubCircuit.Carpet.NorCalJumps",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNorCalJumpTest::RunTest(const FString& Parameters)
{
    const auto Layout = FCarpetLayout::NorCalCCW();
    if (!TestEqual(TEXT("Six jumps in CCW order"), Layout.Jumps.Num(), 6)) return false;
    using Type = ECarpetJumpType;
    const Type Expected[] = {Type::CornerTabletop, Type::Double, Type::Double, Type::DropOff, Type::DropOff, Type::Double};
    for (int32 I = 0; I < Layout.Jumps.Num(); ++I)
        TestTrue(TEXT("CCW section type"), Layout.Jumps[I].Type == Expected[I]);
    const auto& Table = Layout.Jumps[0];
    TArray<CarpetRail::FShape> FloorRails;
    for (const auto& B : Layout.Barriers)
        if (!B.IsMounted() && !B.IsDot()) FloorRails.Emplace(B);
    for (int32 Index = 0; Index < Layout.Jumps.Num(); ++Index)
    {
        const auto& J = Layout.Jumps[Index];
        const FJumpGeometry G(J);
        TestEqual(TEXT("All surfaces have fitted sides"),J.FittedSides.Num(),G.Surfaces.Num());
        for (int32 K = 0; K < Layout.Barriers.Num(); ++K)
        {
            const auto& B = Layout.Barriers[K];
            if (B.IsMounted()) continue;
            TestFalse(*FString::Printf(TEXT("Section %d clear of piece %d at %s ft"), Index+1,K,
                *((B.Position + Layout.Room*.5)/CmPerFoot).ToString()), G.Hits(CarpetRail::FShape(B)));
        }
        const auto& Entry = G.Surfaces[0].Area;
        const auto& Exit = G.Surfaces.Last().Area;
        const double StartWidth = FVector2D::Distance(Entry.Point(0,0),Entry.Point(0,1))/CmPerFoot;
        const double EndWidth = FVector2D::Distance(Exit.Point(1,0),Exit.Point(1,1))/CmPerFoot;
        TestTrue(TEXT("Reported widths agree with the built jump"),
            J.EndWidths().Equals(FVector2D(StartWidth,EndWidth)*CmPerFoot,.001));
        double Worst = 0.;
        FVector2D WorstPoint = FVector2D::ZeroVector;
        for (const auto& S : G.Surfaces)
        {
            for (double Side : {0.,1.})
            {
                // The inside of the corner is checked against its raised rail below.
                if (Index == 0 && Side == 1) continue;
                for (int32 K = 0; K <= 160; ++K)
                {
                    const double T = double(K)/160;
                    const auto P = S.Area.Point(T,Side);
                    double Gap = (Layout.Room*.5-P.GetAbs()).GetMin();
                    for (const auto& Rail : FloorRails) Gap = FMath::Min(Gap,Rail.Distance(P));
                    if (Gap > Worst) { Worst = Gap; WorstPoint = P; }
                    const auto Tire = S.Area.Point(T,Side == 0 ? .01 : .99);
                    TestTrue(TEXT("The widened shoulder supports the tire at the center height"),
                        FMath::IsNearlyEqual(G.HeightAt(Tire).Get(-100.),S.HeightAt(T),.001));
                }
            }
        }
        AddInfo(FString::Printf(TEXT("Nor-Cal %d fitted width %.3f to %.3f ft, maximum boundary gap %.4f cm"),
            Index+1,StartWidth,EndWidth,Worst));
        TestTrue(*FString::Printf(TEXT("Section %d meets the boundary at %s ft"),Index+1,
            *((WorstPoint+Layout.Room*.5)/CmPerFoot).ToString()), CarpetRail::Connected(Worst));
    }
    const FJumpGeometry Turn(Table);
    const auto& Ramp = Turn.Surfaces[0].Area;
    const auto& Deck = Turn.Surfaces[1].Area;
    const auto& ExitRamp = Turn.Surfaces[2].Area;
    TestTrue(TEXT("The exit is flush with the widened deck at both ends"),
        Deck.Point(0,1).Equals(ExitRamp.Point(0,1), .001) &&
        Deck.Point(1,1).Equals(ExitRamp.Point(0,0), .001));
    auto WithoutGuard = Table;
    WithoutGuard.Corner.bInsideRail = false;
    FJumpGeometry::FitToRails(WithoutGuard, Layout.Barriers, Layout.Room);
    TestTrue(TEXT("Removing the guard preserves the width of the tabletop"),
        WithoutGuard.EndWidths().Equals(Table.EndWidths(), .001));
    const auto Forward = Ramp.U.GetSafeNormal();
    for (double Side : {0.,1.})
    {
        const auto Seam = Deck.Point(0,Side);
        for (int32 K = 0; K <= 32; ++K)
        {
            const double T = K/32.;
            if (!TestTrue(TEXT("The entry has two parallel sides matching the deck all the way to the toe"),
                Ramp.Point(T,Side).Equals(Seam - Ramp.U*(1.-T), .01))) break;
        }
    }
    const auto A = Turn.InsideRail[0], B = Turn.InsideRail.Last();
    TestTrue(TEXT("The raised rail continues the actual straight without a gap, step or sideways kink"),
        (B-A).GetSafeNormal().Equals(Forward,.00001) && Turn.SupportsRail(A,B) &&
        Layout.Barriers.ContainsByPredicate([&](const FCarpetBarrier& Piece) {
            return !Piece.IsMounted() && !Piece.IsDot() && !Piece.IsBend() &&
                Piece.Point(0).Equals(A, CarpetRail::JointTolerance + .0001) &&
                (Piece.Point(0)-Piece.Point(1)).GetSafeNormal().Equals(Forward,.00001);
        }));
    TArray<FTransform> Raised;
    Turn.AppendRail(A,B,Raised);
    TestTrue(TEXT("The physical rail stays directly above the divider line"),
        !Raised.IsEmpty() && !Raised.ContainsByPredicate([&](const FTransform& Box) {
            return FMath::Abs((FVector2D(Box.GetTranslation())-A) ^ Forward) >= .01;
        }));
    auto Persisted = Layout;
    Persisted.Jumps[0].Corner.RailExtension = 78 * 2.54;
    for (auto& Jump : Persisted.Jumps) Jump.FittedSides.Reset();
    TestTrue(TEXT("A saved guard may extend onto the fitted part of the deck"), Persisted.IsReadable());
    Persisted.Jumps[0].Corner.RailExtension = 100 * 2.54;
    TestFalse(TEXT("A guard beyond the fitted deck is still invalid"), Persisted.IsReadable());
    auto Pose = Layout.Jumps[1].Spawn();
    TestEqual(TEXT("The unchanged outbound practice start sits on the level tabletop"),
        FJumpValidation::StartHeight(Layout,Pose).Get(-1.),Table.Corner.Height);
    Pose.Start = Deck.Point(.5,1);
    TestFalse(TEXT("An approach may not straddle the deck and exit ramp"),
        FJumpValidation::StartHeight(Layout,Pose).IsSet());
    Pose.Start = Ramp.Point(.5,.5);
    TestFalse(TEXT("The climbing ramp is not a legal start"), FJumpValidation::StartHeight(Layout,Pose).IsSet());
    TestTrue(TEXT("Right-hand corner, inside rail and deck marker"),
        Table.Corner.Turn() == 90 && Table.Corner.bInsideRail &&
        Layout.Barriers.ContainsByPredicate([&](const FCarpetBarrier& B) {
            return B.Mount.JumpId == Table.Id && B.IsDot() && B.Mount.Surface == 1;
        }));
    TestTrue(TEXT("Separate straight approaches, white then red at about five degrees"),
        !Layout.Jumps[3].Drop.bRedFace && Layout.Jumps[4].Drop.bRedFace &&
        Layout.Jumps[3].Drop.Curvature == 0 && Layout.Jumps[4].Drop.Curvature == 0 &&
        FMath::IsNearlyEqual(Layout.Jumps[4].Drop.Incline(), 5., .1));
    // World-space poses in the version 6 preset, including the rotated run-ups.
    auto CheckStart = [&](int32 Index, FVector2D Start, double Yaw) {
        const auto Pose = Layout.Jumps[Index].Spawn();
        TestTrue(TEXT("Original double approach unchanged"),
            Pose.bHasStart && Pose.Start.Equals(Start, 1.e-6) && Pose.Yaw == Yaw);
    };
    CheckStart(1, {-914.0658257545552, -300.1879995702794}, 3.);
    CheckStart(2, {-168.1597342365639, -12.548758761953335}, -176.);
    CheckStart(5, {213.36, -294.132}, 0.);
    const auto& Return = Layout.Jumps[2];
    const auto& Landing = Return.Profile;
    TestTrue(TEXT("Only the return pair has a rounded landing"),
        Landing.bRoundedLanding && !Layout.Jumps[1].Profile.bRoundedLanding && !Layout.Jumps[5].Profile.bRoundedLanding);
    TestTrue(TEXT("The 6 ft speed bump barely clears the boundary, with the tape still at 4.5 ft"),
        Landing.Gap == 4.5*CmPerFoot && FMath::IsNearlyEqual(Landing.LandingHeight-CarpetRail::Width,1.43,.001) &&
        FMath::IsNearlyEqual(Landing.FrontRun(), 3*CmPerFoot, .001) && Landing.LandingLength == 3*CmPerFoot);
    auto Original = Return;
    Original.Profile.bRoundedLanding = false;
    Original.Profile.LandingHeight = .55 * CmPerFoot;
    Original.Profile.FrontDegrees = 35;
    const FJumpGeometry Old(Original);
    for (double Curve : {0.,.5,1.})
    {
        auto Edited = Return;
        Edited.Profile.LandingCurvature = Curve;
        const FJumpGeometry Bump(Edited);
        TestTrue(TEXT("Editing the hump never changes takeoff"), Bump.Sections[0] == Old.Sections[0]);
        auto Z = [&](double T) {
            return Bump.HeightAt(Return.World({Landing.Gap+T*Landing.LandingLength,0})).Get(-1.);
        };
        TestTrue(TEXT("Rounded crown and smooth toes"),
            FMath::IsNearlyZero(Z(-1.),.0001) && FMath::IsNearlyZero(Z(1.),.0001) &&
            FMath::IsNearlyEqual(Z(0.),Landing.LandingHeight,.0001) && Z(0.)-Z(.02) < .04 && Z(.98) < .04);
        for (int32 I = 1; I <= 48; ++I)
        {
            const double T = double(I)/48;
            TestTrue(TEXT("Two symmetric monotone flanks"), Z(T) < Z(T-1./48) && FMath::IsNearlyEqual(Z(T), Z(-T),.0001));
        }
    }
    for (int32 Index = 0; Index < Layout.Jumps.Num(); ++Index)
        TestEqual(*FString::Printf(TEXT("Section %d clear approach"), Index+1),
            FJumpValidation::ApproachError(Layout, Index), FString());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJumpSurfaceTest, "ClubCircuit.Carpet.JumpSurfaces",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FJumpSurfaceTest::RunTest(const FString& Parameters)
{
    FCarpetJump J;
    J.Type = ECarpetJumpType::DropOff;
    J.Drop.Length = 200;
    J.Drop.Rise = 20;
    const FJumpGeometry Wedge(J);
    TestTrue(TEXT("Calculated incline"), FMath::IsNearlyEqual(J.Drop.Incline(), 5.710593, .00001));
    FCarpetBarrier Rail;
    Rail.SetType(EBarrierKind::FourFeet);
    Rail.Position = {-100.,0.};
    if (!TestTrue(TEXT("Mount a four-foot rail along the slope"), Wedge.Mount(Rail,J.Id))) return false;
    auto CheckLength = [&](const FJumpGeometry& Surface) {
        Surface.Resolve(Rail);
        auto Contact = [&](double Fraction) {
            const auto P = Rail.Point(Fraction);
            return FVector(P,Surface.HeightAt(P).Get(-1.));
        };
        TestTrue(TEXT("The physical rail keeps its catalog length"), FMath::IsNearlyEqual(
            FVector::Distance(Contact(0),Contact(1)),4*CmPerFoot,.001));
    };
    CheckLength(Wedge);
    auto Steep = J;
    Steep.Drop.Rise = Steep.Drop.Length;
    CheckLength(FJumpGeometry(Steep));
    const FJumpGeometry Incline(Steep);
    for (bool bMirror : {false,true})
    {
        FCarpetBarrier Bend;
        Bend.Configure(int32(EBarrierKind::Bend135),{-100,0},0,bMirror);
        const double Span = FVector2D::Distance(Bend.Point(0),Bend.Point(1));
        if (!TestTrue(TEXT("Mount bend on wedge"), Incline.Mount(Bend,Steep.Id))) return false;
        auto Tip = [&](double T) { return FVector(Bend.Point(T),Incline.HeightAt(Bend.Point(T)).Get(-1.)); };
        TestTrue(TEXT("The bend keeps its radius when tilted"),
            FMath::IsNearlyEqual(FVector::Distance(Tip(0), Tip(1)), Span, .001));
    }
    TestTrue(TEXT("Constant ramp gradient"), FMath::IsNearlyEqual(Wedge.HeightAt({-150,0}).Get(-1.), 5., 1.e-5) &&
        FMath::IsNearlyEqual(Wedge.HeightAt({-50,0}).Get(-1.), 15., 1.e-5));
    TestTrue(TEXT("Vertical face and no landing"), Wedge.Surfaces.Num() == 1 &&
        FMath::IsNearlyEqual(Wedge.HeightAt({0,0}).Get(-1.), 20., 1.e-5) && !Wedge.HeightAt({.01,0}) &&
        Wedge.Sections[0].Last().Equals({0,0}) && Wedge.Sections[0].Last(1).Equals({0,20}));
    J.Drop.Curvature = 1;
    const FJumpGeometry Eased(J);
    TestTrue(TEXT("The curved approach eases at the lip without a kicker"),
        Eased.HeightAt({-150,0}).Get(-1.) < 5 && Eased.HeightAt({-1,0}).Get(-1.) > 19.9 &&
        Eased.HeightAt({0,0}).Get(-1.) == 20 && !Eased.HeightAt({.01,0}));
    J.Drop.Length = 0;
    TestFalse(TEXT("Reject zero run"), FJumpGeometry::ProfileError(J).IsEmpty());
    J.Drop.Length = 100;
    J.Drop.Curvature = NAN;
    TestFalse(TEXT("Reject nonfinite curvature"), FJumpGeometry::ProfileError(J).IsEmpty());

    J = {};
    J.Type = ECarpetJumpType::CornerTabletop;
    auto& C = J.Corner;
    C.DeckLength = 240;
    C.DeckWidth = 200;
    C.Height = 24;
    C.EntryLength = 100;
    C.EntryWidth = 180;
    C.ExitLength = 160;
    C.ExitWidth = 210;
    C.ExitCurvature = 0;
    for (bool bRight : {true, false})
    for (double Angle : {90., 112.75, 135.})
    {
        C.bRight = bRight;
        C.TurnDegrees = Angle;
        const FJumpGeometry G(J);
        TestEqual(TEXT("Valid adjustable corner"), FJumpGeometry::ProfileError(J), FString());
        TestTrue(TEXT("One level deck and joined ramp tops"),
            G.Surfaces.Num() == 3 && G.HeightAt({-50,0}).Get(-1.) == 12. &&
            G.InsideRail[0].Y*C.Side() > 0 && G.InsideRail[0].X == -100 &&
            FMath::IsNearlyEqual(G.Sections[0].Last().X, G.DeckTravel+160, 1.e-5));
        for (int32 I = 1; I < G.Path.Num()-1; ++I)
            TestTrue(TEXT("Unfolded turn stays on the level top"), FMath::IsNearlyEqual(G.HeightAt(G.Path[I]).Get(-1.), 24., 1.e-5));
        const auto Heading = (G.Path.Last() - G.Path.Last(1)).GetSafeNormal();
        TestTrue(TEXT("Exit follows the signed turn and independent slope"),
            Heading.Equals(FVector2D(1,0).GetRotated(bRight ? Angle : -Angle), 1.e-5) &&
            FMath::IsNearlyEqual(G.HeightAt(G.Path.Last()-Heading*40).Get(-1.), 6., 1.e-5));
        auto Edit = J;
        Edit.Corner.EntryLength = 140;
        Edit.Corner.EntryCurvature = 1;
        Edit.Corner.EntryWidth = 155;
        const FJumpGeometry Edited(Edit);
        TestTrue(TEXT("Entry edits leave deck and exit unchanged"),
            Edited.Surfaces.Last().Chords == G.Surfaces.Last().Chords && Edited.Path.Last() == G.Path.Last());
        if (Angle == 90)
        {
            TestTrue(TEXT("The empty inside corner is selectable as carpet"),
                !G.Contains({-40,C.Side()*150}) && !G.Hits({{-40,C.Side()*150},{1,0},{18,13}}));
            TestTrue(TEXT("A rectangle across a seam has continuous support"),
                G.SupportsRail({-50,0},{70,0}));
        }
    }
    C.TurnDegrees = 180;
    TestFalse(TEXT("Collapsed deck is rejected"), FJumpGeometry::ProfileError(J).IsEmpty());
    C.TurnDegrees = 90;
    C.RailExtension = 260;
    TestFalse(TEXT("Rail cannot hang in midair"), FJumpGeometry::ProfileError(J).IsEmpty());
    C.bInsideRail = false;
    TestTrue(TEXT("Remove the rail"), FJumpGeometry::ProfileError(J).IsEmpty() && FJumpGeometry(J).InsideRail.IsEmpty());
    C.ExitWidth = 241;
    TestFalse(TEXT("Overwide exit is rejected"), FJumpGeometry::ProfileError(J).IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJumpMountTest, "ClubCircuit.Carpet.JumpMounts",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FJumpMountTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    auto* Tool = World->SpawnActor<ACarpetEditor>();
    const auto& L = Tool->Current();
    const auto& Pieces = L.Barriers;
    using Type = ECarpetJumpType;
    using Kind = EBarrierKind;
    Tool->LoadDoublePractice();
    Tool->DeleteJump(0);
    Tool->PlaceJump(Type::CornerTabletop, {0,0});
    Tool->SetApproach(0, {-400,0}, 0);
    Tool->PlaceBarrier(int32(Kind::FourFeet), {-60.96,0}, 90, false);
    Tool->PlaceBarrier(int32(Kind::Dot), {90,-40}, 0, false);
    if (!TestTrue(TEXT("Ramp rail and deck marker attach to distinct surfaces"),
        Pieces.Num() == 2 && Pieces[0].Mount.JumpId == L.Jumps[0].Id && Pieces[0].Mount.Surface == 0 &&
        Pieces[1].Mount.JumpId == L.Jumps[0].Id && Pieces[1].Mount.Surface == 1 && Tool->CanDrive())) return false;
    const auto Before = Pieces;
    auto Profile = Tool->GetCornerTabletopProfile(0);
    Profile.EntryLength = 180;
    Profile.EntryCurvature = 0;
    Profile.Height = 32;
    Profile.TurnDegrees = 135;
    Profile.bRight = false;
    Profile.RailStart = 15;
    Profile.RailExtension = 12;
    TestTrue(TEXT("Resize and mirror a complete assembly"), Tool->SetCornerTabletopProfile(0, Profile));
    Tool->SetJumpPosition(0, {280,50});
    Tool->SetJumpYaw(0, 35);
    Tool->ToggleAttachment(0);
    Tool->SetJumpYaw(0, 35);
    const auto& J = L.Jumps[0];
    const auto& Marker = Pieces[1];
    TestTrue(TEXT("Centerline movement, mirror and turn retain local positions and headings"),
        J.Attachment.bAttached && J.Position.Equals({280,0},.05) && Pieces[0].Position.Equals(J.World({-90,0}),.001) &&
        FMath::IsNearlyEqual(Pieces[0].Yaw,-55.,.01) && Pieces[0].bMirror && Marker.Mount.UV == Before[1].Mount.UV &&
        Marker.Position.Equals(J.World({90*UE_SQRT_2*.5,40-90*UE_SQRT_2*.5}),.001));
    // Inspect the actual blocking instances after rotation, not just the saved XY.
    auto OnSurface = [&](FString Name, FVector Contact, FVector Normal) {
        TInlineComponentArray<UInstancedStaticMeshComponent*> Components(Tool);
        for (const auto* C : Components)
        {
            if (C->GetName() != Name || C->GetCollisionEnabled() != ECollisionEnabled::QueryAndPhysics) continue;
            for (int32 I = 0; I < C->GetInstanceCount(); ++I)
            {
                FTransform Body;
                C->GetInstanceTransform(I, Body, true);
                if (Body.TransformPosition({0,0,-50}).Equals(Contact,.01) &&
                    Body.GetUnitAxis(EAxis::Z).Equals(Normal,.0001)) return true;
            }
        }
        return false;
    };
    const FVector Up = FVector(-32.,0.,180.).GetSafeNormal().RotateAngleAxis(35.,FVector::UpVector);
    TestTrue(TEXT("Rail collision rolls across the tilted entry"), OnSurface(TEXT("Track rails"), FVector(Pieces[0].Position,16), Up));
    TestTrue(TEXT("Marker collision rests on resized level deck"),
        OnSurface(TEXT("Track dots"), FVector(Marker.Position,32), FVector::UpVector));
    auto Narrow = Profile;
    Narrow.EntryWidth = 100;
    TestFalse(TEXT("Resizing cannot leave a rail hanging"), Tool->SetCornerTabletopProfile(0, Narrow));
    TestFalse(TEXT("Double setter cannot edit a corner"), Tool->SetJumpProfile(0, {}, 165));
    const auto Original = L.Jumps[0];
    const auto Children = Pieces;
    const int32 Copy = Tool->DuplicateJump(0, {-350,0});
    if (!TestTrue(TEXT("Duplication includes both children and creates new IDs"),
        Copy == 1 && L.Jumps[Copy].Id != Original.Id && !L.Jumps[Copy].Attachment.bAttached && Pieces.Num() == 4 &&
        Pieces[2].Mount.JumpId == L.Jumps[Copy].Id && Pieces[3].Mount.JumpId == L.Jumps[Copy].Id &&
        Pieces[2].Id != Children[0].Id && Pieces[3].Id != Children[1].Id && L.IsReadable())) return false;
    Tool->SetJumpYaw(Copy, 0);
    TestTrue(TEXT("Rotate the copy independently"), Pieces[2].Position.Equals({-440,0},.001) &&
        Pieces[0].Position == Children[0].Position && Pieces[1].Position == Children[1].Position);
    Tool->DeleteJump(0);
    TestTrue(TEXT("Deleting the original removes its own children"), Pieces.Num() == 2 && Pieces[0].Mount.JumpId == L.Jumps[0].Id);
    Tool->Undo();
    TestTrue(TEXT("Undo restores complete assembly"), Pieces.Num() == 4 && Pieces[0].Id == Children[0].Id &&
        Pieces[0].Mount.JumpId == Original.Id && L.Jumps[0].Id == Original.Id);
    Tool->Redo();
    Tool->EditBarrier(1, int32(Kind::Dot), Pieces[0].Position, 0, false);
    TestFalse(TEXT("Mounted pieces cannot overlap"), Tool->CanDrive());
    Tool->EditBarrier(1, int32(Kind::Dot), L.Jumps[0].World({-45,-75}), 0, false);
    TestFalse(TEXT("Cannot cover the integrated rail"), Tool->CanDrive());
    Tool->EditBarrier(1, int32(Kind::Dot), {200,50}, 0, false);
    TestTrue(TEXT("Moving a marker onto carpet detaches it"), !Pieces[1].IsMounted() && Tool->CanDrive());
    Tool->SetJumpPosition(0, {290,50});
    TestTrue(TEXT("Sliding a jump under a floor marker does not capture it"), !Pieces[1].IsMounted() && !Tool->CanDrive());

    // A 16 ft straight permits an exact refit on both sides of the drop.
    Tool->NewLayout(TEXT("Mounted pieces"), {85,40}, 8);
    for (double X : {-243.84,243.84}) Tool->AddCenter({X,0});
    Tool->PlaceStart({-205,0},0);
    Tool->PlaceJump(Type::DropOff, {0,0});
    Tool->PlaceBarrier(int32(Kind::FourFeet), {-76,53}, 0, false);
    Tool->PlaceBarrier(int32(Kind::Dot), {-60,-46}, 0, false);
    const auto Raised = Pieces;
    Tool->PreviewRails();
    Tool->ConnectRails();
    if (!TestTrue(TEXT("Mounted pieces permit a clear refit"), Tool->CanApplyRails())) return false;
    Tool->ApplyRails();
    auto Kept = [&]() {
        return Pieces.Num() >= 2 && Pieces[0].Id == Raised[0].Id && Pieces[1].Id == Raised[1].Id &&
            Pieces[0].Mount.JumpId == L.Jumps[0].Id && Pieces[1].Mount.JumpId == L.Jumps[0].Id &&
            Pieces[0].Mount.UV == Raised[0].Mount.UV && Pieces[1].Mount.UV == Raised[1].Mount.UV;
    };
    TestTrue(TEXT("Refitting replaces only floor rails"), Kept() && Pieces.Num() == 6 && Tool->CanDrive());
    Tool->Undo();
    TestTrue(TEXT("Undo refit keeps raised pieces"), Kept() && Pieces.Num() == 2);
    Tool->Redo();
    auto Drop = Tool->GetDropOffProfile(0);
    Drop.Rise = 24;
    Drop.Length = 180;
    Drop.Curvature = .75;
    TestTrue(TEXT("Curved drop remaps both pieces"), Tool->SetDropOffProfile(0, Drop) && Kept() &&
        FMath::IsNearlyEqual(Pieces[1].Position.X,-60*180./152.4,.001));
    const FString Slot(TEXT("JumpMountAutomation"));
    const auto* Library = UCarpetLibrary::Read(Slot);
    if (!TestTrue(TEXT("Save mounted rails and markers"), Library && Library->Write(Slot,L))) return false;
    const auto* Read = UCarpetLibrary::Read(Slot);
    const auto* Saved = Read ? Read->Layouts.FindByPredicate([&](const auto& Item) { return Item.Id == L.Id; }) : nullptr;
    TestTrue(TEXT("Mounted catalog and curve round trip"), Saved && Saved->IsReadable() && Saved->Version == 7 &&
        Saved->Barriers.Num() == 6 && Saved->Jumps[0].Drop.Curvature == .75 &&
        FCarpetBarrier::StaticStruct()->CompareScriptStruct(&Saved->Barriers[0], &Pieces[0], 0) &&
        FCarpetBarrier::StaticStruct()->CompareScriptStruct(&Saved->Barriers[1], &Pieces[1], 0));
    auto Invalid = L;
    Invalid.Barriers[0].Mount.Surface = 1;
    TestFalse(TEXT("Reject a missing mount surface"), Invalid.IsReadable());
    Invalid.Barriers[0].Mount.Surface = 0;
    Invalid.Barriers[0].Mount.JumpId = FGuid::NewGuid();
    TestFalse(TEXT("Reject an orphan mount"), Invalid.IsReadable());
    for (int32 Version : {3,4,5,6})
    {
        auto Legacy = FCarpetLayout::DoublePractice();
        Legacy.Version = Version;
        TestTrue(TEXT("Earlier jump saves default to doubles"), Legacy.IsReadable() && Legacy.Jumps[0].Type == Type::Double);
    }
    return true;
}
#endif
