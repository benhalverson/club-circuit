#include "CarpetLayout.h"
#include "JumpGeometry.h"
#include "Kismet/GameplayStatics.h"

void FCarpetSketch::InsertCenter(int32 Index, FVector2D Position, double Width, double Split, TArrayView<FCarpetJump> Jumps)
{
    // Split existing edge associations at the clicked parameter, including
    // points on the closing segment. Offsets stay in their own local frames.
    Split = FMath::Clamp(Split, .0001, .9999);
    auto Remap = [&](double& Key) {
        if (Key >= Index || (Key > Index - 1 && Index == Center.Num() && !bClosed)) Key++;
        else if (Key > Index - 1)
        {
            const double T = Key - (Index - 1);
            Key = T < Split ? Index - 1 + T / Split : Index + (T - Split) / (1 - Split);
        }
    };
    if (bTimingLoop) Remap(LoopKey);
    for (double& Key : SectorKeys) Remap(Key);
    for (auto& J : Jumps) if (J.Attachment.bAttached) Remap(J.Attachment.Key);
    for (auto* Side : { &Left, &Right })
    {
        int32 At = 0;
        for (FEdgeHandle& H : *Side)
        {
            Remap(H.Key);
            if (H.Key < Index) ++At;
        }
        if (!Side->IsValidIndex(At) || !FMath::IsNearlyEqual((*Side)[At].Key, double(Index)))
        {
            FEdgeHandle Handle;
            Handle.Key = Index;
            Handle.Local.Y = (Side == &Left ? -.5 : .5) * Width;
            Side->Insert(Handle, At);
        }
    }
    Center.Insert(Position, Index);
}

bool FCarpetSketch::RemoveCenter(int32 Index, TArrayView<FCarpetJump> Jumps)
{
    const bool bWasClosed = bClosed;
    const int32 OldLast = Center.Num() - 1;
    Center.RemoveAt(Index);
    if (Center.Num() < 3) bClosed = false;
    auto LostSegment = [&](double Key) {
        return !bWasClosed && Key <= OldLast &&
            ((Index == 0 && Key < 1) || (Index == OldLast && Key > OldLast - 1));
    };
    auto Merge = [&](double& Key) {
        if (!bWasClosed && Key > OldLast) Key--;
        else if (Index == 0 && bWasClosed && Key < 1) Key = OldLast - .5 + Key * .5;
        else if (Index == 0 && bWasClosed && Key > OldLast) Key = OldLast - 1 + (Key - OldLast) * .5;
        else if (Key >= Index + 1) Key--;
        else if (Key > Index - 1) Key = Index - 1 + (Key - Index + 1) * .5;
    };
    if (bTimingLoop)
    {
        if (Center.Num() < 2 || LostSegment(LoopKey)) ClearLoop();
        else
        {
            Merge(LoopKey);
            SectorKeys.RemoveAll(LostSegment);
            for (double& Key : SectorKeys) Merge(Key);
        }
    }
    bool bDetached = false;
    for (auto& J : Jumps)
    {
        auto& A = J.Attachment;
        if (!A.bAttached) continue;
        if (Center.Num() < 2 || LostSegment(A.Key))
        {
            A = {};
            bDetached = true;
        }
        else Merge(A.Key);
    }
    for (auto* Side : { &Left, &Right })
    {
        if (Center.IsEmpty())
        {
            Side->Reset();
            continue;
        }
        Side->RemoveAll([=](const FEdgeHandle& H) {
            if (H.Key == Index) return true;
            // An open endpoint loses a whole segment. Keys past OldLast
            // belong to the dormant closing segment, not the deleted one.
            return LostSegment(H.Key);
        });
        for (FEdgeHandle& H : *Side) Merge(H.Key);
        Side->StableSort([](const FEdgeHandle& A, const FEdgeHandle& B) { return A.Key < B.Key; });
    }
    return bDetached;
}

bool FCarpetBarrier::IsValid() const
{
    if (IsMounted() && (Mount.Surface < 0 || Mount.UV.ContainsNaN() || Mount.UV.GetMin() < 0 ||
        Mount.UV.GetMax() > 1 || !FMath::IsFinite(Mount.RelativeYaw))) return false;
    return Id.IsValid() && Type() >= EBarrierKind::FourFeet && Type() <= EBarrierKind::Dot &&
        !Position.ContainsNaN() && FMath::IsFinite(Yaw);
}

bool FCarpetBarrier::Configure(int32 Value, FVector2D Location, double Angle, bool bMirrored)
{
    Kind = Value;
    Position = Location;
    Yaw = Angle;
    bMirror = bMirrored;
    return IsValid();
}

bool FCarpetLayout::IsReadable() const
{
    if ((Version < 1 || Version > CurrentVersion || (Version < 3 && !Jumps.IsEmpty())) || !Id.IsValid() || Name.TrimStartAndEnd().IsEmpty() ||
        Room.ContainsNaN() || Room.X <= 0 || Room.Y <= 0 || !FMath::IsFinite(Lane) || Lane <= 0 ||
        Sketch.Start.ContainsNaN() || !FMath::IsFinite(Sketch.Yaw) || Sketch.TangentScale.ContainsNaN() ||
        !Sketch.LapRange.IsValid() ||
        (Sketch.bHasSection && (Version < 5 || Sketch.SectionStart.ContainsNaN() || !FMath::IsFinite(Sketch.SectionYaw))) ||
        (Sketch.bTimingLoop && (Version < 4 || !FMath::IsFinite(Sketch.LoopKey) ||
            Sketch.LoopKey < 0 || Sketch.LoopKey > Sketch.Center.Num())) ||
        (Sketch.bClosed && Sketch.Center.Num() < 3) || Stand.Offset.ContainsNaN() ||
        !FMath::IsFinite(Stand.EyeHeight) || !FMath::IsFinite(Stand.HorizontalFOV) ||
        !FMath::IsFinite(Stand.RegionWidth) || !FMath::IsFinite(Stand.RegionHeight)) return false;
    if (!Sketch.SectorKeys.IsEmpty() && (Version < 6 || !Sketch.bTimingLoop)) return false;
    for (double Key : Sketch.SectorKeys)
        if (!FMath::IsFinite(Key) || Key < 0 || Key > Sketch.Center.Num()) return false;
    TSet<FGuid> BarrierIds;
    for (const auto& B : Barriers)
    {
        if (!B.IsValid() || BarrierIds.Contains(B.Id)) return false;
        if (B.IsMounted())
        {
            const auto* Owner = Jumps.FindByPredicate([&](const auto& Jump) { return Jump.Id == B.Mount.JumpId; });
            if (Version < 7 || !Owner || B.Mount.Surface >= Owner->SurfaceCount()) return false;
        }
        BarrierIds.Add(B.Id);
    }
    for (const auto& J : Jumps)
    {
        if (Version < 7 && J.Type != ECarpetJumpType::Double) return false;
        if (!J.Id.IsValid() || BarrierIds.Contains(J.Id) || J.Position.ContainsNaN() || !FMath::IsFinite(J.Yaw) ||
            J.Approach.Local.ContainsNaN() ||
            !FMath::IsFinite(J.Approach.RelativeYaw) || !FMath::IsFinite(J.Attachment.Key) ||
            !FMath::IsFinite(J.Attachment.RelativeYaw)) return false;
        // FittedSides is transient. The inside rail may end beyond the nominal
        // deck, so validate it against the saved floor rails on both read and write.
        if (J.Type == ECarpetJumpType::CornerTabletop && J.bFillLane && J.Corner.bInsideRail)
        {
            auto Fitted = J;
            FJumpGeometry::FitToRails(Fitted, Barriers, Room);
            if (!FJumpGeometry::ProfileError(Fitted).IsEmpty()) return false;
        }
        else if (!FJumpGeometry::ProfileError(J).IsEmpty()) return false;
        BarrierIds.Add(J.Id);
    }
    for (const auto& P : Sketch.Center) if (P.ContainsNaN()) return false;
    for (const auto* Side : { &Sketch.Left, &Sketch.Right })
    {
        double Previous = 0;
        for (const FEdgeHandle& H : *Side)
        {
            if (!FMath::IsFinite(H.Key) || H.Key < Previous || H.Key >= Sketch.Center.Num() ||
                H.Local.ContainsNaN()) return false;
            Previous = H.Key;
        }
    }
    return true;
}

bool FCarpetJump::InsideRailSegment(FVector2D& Start, FVector2D& End) const
{
    if (Type != ECarpetJumpType::CornerTabletop || !Corner.bInsideRail) return false;
    const double Side = Corner.Side() * (Corner.EntryWidth * (EntryInsideFraction() - .5) - Corner.RailInset);
    Start = World({Corner.RailStart - Corner.EntryLength, Side});
    End = World({Corner.RailExtension, Side});
    return true;
}

bool FCarpetLayout::AnyInsideRail(TFunctionRef<bool(FVector2D, FVector2D)> Matches) const
{
    FVector2D A, B;
    for (const auto& Jump : Jumps)
        if (Jump.InsideRailSegment(A,B) && Matches(A,B)) return true;
    return false;
}

FCarpetSketch FCarpetJump::Spawn() const
{
    FCarpetSketch Pose;
    Pose.bHasStart = Approach.bSet;
    Pose.Start = World(Approach.Local);
    Pose.Yaw = Yaw + Approach.RelativeYaw;
    return Pose;
}

FCarpetLayout FCarpetLayout::DoublePractice()
{
    FCarpetLayout L;
    L.Id = FGuid::NewGuid();
    L.Name = TEXT("Double practice");
    L.Sketch.InsertCenter(0, {-1200, 0}, L.Lane);
    L.Sketch.InsertCenter(1, {1200, 0}, L.Lane);
    L.Sketch.bHasStart = true;
    L.Sketch.Start = {-900, 0};
    auto& Jump = L.Jumps.AddDefaulted_GetRef();
    Jump.Approach.bSet = true;
    Jump.Approach.Local = {-500, 0};
    return L;
}

FCarpetLayout FCarpetLayout::Demo()
{
    FCarpetLayout Layout;
    Layout.Id = FGuid::NewGuid();
    Layout.Name = TEXT("Carpet club");
    auto& S = Layout.Sketch;
    auto Point = [&](FVector2D P) { S.InsertCenter(S.Center.Num(), P, Layout.Lane); };
    auto Arc = [&](FVector2D Origin, double Radius, double Start, int32 Steps) {
        const FVector2D Tangent(0, FMath::Sign(Steps) * 65.);
        // Two collinear guides keep both edge tangents parallel through the
        // straight between bends, even when the inner radius is very small.
        Point(Origin + (FVector2D(Radius, 0) - Tangent * 2).GetRotated(Start));
        Point(Origin + (FVector2D(Radius, 0) - Tangent).GetRotated(Start));
        for (int32 I = 0; I <= FMath::Abs(Steps); ++I)
            Point(Origin + FVector2D(Radius, 0).GetRotated(Start + FMath::Sign(Steps) * I * 30.));
        Point(Origin + (FVector2D(Radius, 0) + Tangent).GetRotated(Start + Steps * 30.));
        Point(Origin + (FVector2D(Radius, 0) + Tangent * 2).GetRotated(Start + Steps * 30.));
    };
    Arc({940, -300}, 150, -90, 6);
    Arc({-510, 0}, 150, -90, -6);
    Arc({940, 300}, 150, -90, 6);
    Arc({-850, 210}, 240, 90, 3);
    Arc({-850, -210}, 240, 180, 3);
    S.bClosed = S.bHasStart = true;
    S.Start = FVector2D(-240, 450);
    S.Yaw = 180;
    return Layout;
}

FCarpetLayout FCarpetLayout::NorCalCCW()
{
    FCarpetLayout Layout;
    Layout.Id = FGuid::NewGuid();
    Layout.Name = TEXT("Nor-Cal Hobbies CCW");
    Layout.Room = NorCalRoomFeet * CmPerFoot;
    Layout.Lane = 7.25 * CmPerFoot;
    Layout.Stand.EyeHeight = 342.5f;
    Layout.Stand.HorizontalFOV = 86;
    Layout.Stand.Offset.Y = -70.5;

    // The photo sketch uses feet from the back left corner, +Y toward the stand.
    auto& S = Layout.Sketch;
    double Width = Layout.Lane;
    auto Point = [&](FVector2D Feet) {
        S.InsertCenter(S.Center.Num(), Feet * CmPerFoot - Layout.Room * .5, Width);
    };
    auto Arc = [&](FVector2D Origin, double Radius, double From, double To, int32 Steps) {
        for (int32 I = 0; I <= Steps; ++I)
            Point(Origin + FVector2D(Radius, 0).GetRotated(From + (To - From) * I / Steps));
    };

    // Start facing left along the back straight, then wrap around the left infield.
    Point({64, 4});
    Point({14, 4});
    Arc({10.9, 10.8}, 6.8, -90, -180, 4);
    // Run both legs down to the stand end, leaving room beyond the 33 ft tip.
    Point({4.1, 18.45});
    Point({4.1, 28});
    Arc({8.15, 31.8}, 4.05, 180, 0, 6);
    Point({12.2, 28});
    Point({12.2, 19});
    const int32 CornerStart = S.Center.Num();
    Arc({16.65, 16.5}, 4.45, 180, 270, 4);
    // The outside divider wraps the square deck. Keep the racing line and
    // the shared inside divider unchanged when refitting the editable rails.
    const FVector2D Outside[] = {{8.65,11.5}, {9.1,9.2}, {11.4,8.55}};
    for (int32 I = 1; I <= 3; ++I)
    {
        const int32 Key = CornerStart+I;
        const auto Delta = Outside[I-1]*CmPerFoot - Layout.Room*.5 - S.Center[Key];
        S.Left[Key].Local = Delta.GetRotated(90.-22.5*I);
    }
    Point({20, 12.12});
    Point({34, 12.9});
    Arc({37.7, 17.15}, 4.12, -87, 95, 6);
    Point({33.6, 20.86});
    Point({28.5, 20.48});
    Arc({25, 25.16}, 5, -95, -293, 8);

    // Angled exit onto the near straight, partly hidden in the reference.
    Point({28.9, 28.83});
    Point({31.1, 28.68});
    Point({33.55, 29.9});
    Point({37.45, 34.12});
    Point({41.2, 37.14});
    Point({44.7, 38.7});

    // Leave room for the edge splines to ease through the changes of
    // direction while maintaining the 8 ft ROAR minimum through the chicane.
    Width = 8.2 * CmPerFoot;
    Point({48, 38.7});
    Point({52, 38.7});
    Point({71, 38.7});
    Arc({75.56, 33.41}, 5.29, 90, 45, 3);
    Arc({81.91, 28.45}, 4.57, 45, -130, 7);
    // Exit diagonally between the single marker and the angled side of
    // the island, then turn back around the short freestanding rail.
    Arc({72.65, 23.18}, 5.56, 50, 158, 4);
    Arc({62.75, 25.38}, 4.58, -22, -180, 5);
    Point({57.45, 27.5});
    Point({55.84, 29.05});
    Width = Layout.Lane;
    Point({53.68, 29.55});
    Point({51.65, 28.8});
    Point({50.29, 27.03});
    Point({49.8, 24.85});
    Point({49.8, 20.8});
    Arc({54.92, 17.22}, 5.12, 180, 270, 4);
    Point({59.65, 12.1});
    Point({73.5, 12.1});
    Arc({76.85, 8.05}, 4.05, 90, -90, 6);
    Point({73.5, 4});

    S.bClosed = S.bHasStart = true;
    S.Start = S.Center[0];
    S.Yaw = 180;
    Layout.bNorCalWallRides = true;

    // Adjacent lanes share a divider. Measurements are estimates in the
    // same back-left floor coordinates as the sketch.
    auto Floor = [&](FVector2D Feet) { return Feet * CmPerFoot - Layout.Room * .5; };
    auto Run = [&](FVector2D Start, double Yaw, int32 Feet) {
        check(Feet % 4 == 0);
        const auto Forward = FVector2D(1, 0).GetRotated(Yaw);
        while (Feet > 0)
        {
            const int32 Length = Feet >= 8 ? 8 : 4;
            auto& Rail = Layout.Barriers.AddDefaulted_GetRef();
            Rail.SetType(Length == 8 ? EBarrierKind::EightFeet : EBarrierKind::FourFeet);
            Rail.Position = Floor(Start + Forward * (Length * .5));
            Rail.Yaw = Yaw;
            Start += Forward * Length;
            Feet -= Length;
        }
        return Start;
    };
    auto Bend = [&](FVector2D Start, double Yaw, bool Mirror, EBarrierKind Kind = EBarrierKind::Bend90) {
        auto& Rail = Layout.Barriers.AddDefaulted_GetRef();
        Rail.SetType(Kind);
        Rail.Position = Floor(Start);
        Rail.Yaw = Yaw;
        Rail.bMirror = Mirror;
        return Start + Rail.LocalPoint(1).GetRotated(Yaw) / CmPerFoot;
    };
    auto Dot = [&](FVector2D Feet) {
        auto& Marker = Layout.Barriers.AddDefaulted_GetRef();
        Marker.SetType(EBarrierKind::Dot);
        Marker.Position = Floor(Feet);
    };

    // Back straight, left switchback and the divider between the two jumps.
    constexpr double OuterX = 8.15;
    const auto Back = Bend({OuterX, 9}, -90, false);
    Dot(Run(Back, 0, 68));
    Dot(Run({OuterX, 9}, 90, 24));
    Dot({44, 8.65});
    // IMG_4794/4795: the long straight terminates at the foot of the
    // entry. The same white rail continues up to the tape without turning.
    const FVector2D DividerToe(16.2, 18.4);
    Dot(Run(DividerToe, 90, 20));
    const FVector2D Middle(16 + CarpetRail::Radius/CmPerFoot, 16.9 - CarpetRail::Radius/CmPerFoot);
    Dot(Run(Middle, 3, 20));
    Run({22.1, 23.95}, 3, 24);
    Dot({23.1, 24.7});
    Dot({45.25, 24.4});
    Dot({45.25, 25.95});

    // The triangular island below the left sweeper is partly hidden by the stand.
    Run({30, 32.6}, 150, 8);
    Run({30, 32.6}, 45, 8);
    Dot({29.85, 33.5});
    Dot({24.3, 36.65});
    Dot({34.4, 38.1});

    // The front divider rounds into one diagonal ending at the hairpin marker.
    const auto Spine = Run({46, Back.Y}, 90, 24);
    const auto Shoulder = Bend(Spine, 90, true, EBarrierKind::Bend45);
    const auto Near = Bend(Bend(Shoulder, 45, false, EBarrierKind::Bend45), 90, true);
    const auto Exit = Bend(Run(Near, 0, 28), 0, true, EBarrierKind::Bend45);
    Dot({Near.X + .25, Near.Y - .8});
    Dot(Run(Exit, -45, 8));

    const auto Top = Bend({53.65, 17.15}, -90, false);
    Run(Run(Top, 0, 28), -7.5, 8);
    Dot(Run({53.65, 17.15}, 90, 8));
    Dot({54.9, 16.9});

    // Two equal sides meet the long divider with a rounded nose facing
    // the stand. Keep all three markers inside the island.
    const FVector2D Base(68.68, Top.Y);
    const auto Nose = Run(Base, 67.5, 8);
    const auto FarBase = Run(Bend(Nose, 67.5, true, EBarrierKind::Bend135), -67.5, 8);
    // Set the dots back far enough to see over the rail from the stand.
    Dot(Base + FVector2D(1.65, 1));
    Dot(FarBase + FVector2D(-1.65, 1));
    Dot({(Base.X + FarBase.X) * .5, Nose.Y - 1});

    const FVector2D ShortRail(62.75, 27.75);
    Dot(ShortRail);
    Dot(Run(ShortRail, 90, 4));

    // The entry spans from the outside rail's inner face to the far edge
    // of the raised rail. The original outbound pose is on the level deck.
    const double HalfRail = CarpetRail::Width * .5 / CmPerFoot;
    const double CrestY = 15.6;
    const double CenterX = (OuterX + DividerToe.X)*.5 + HalfRail;
    auto& Table = Layout.Jumps.AddDefaulted_GetRef();
    Table.Type = ECarpetJumpType::CornerTabletop;
    Table.Position = Floor({CenterX, CrestY});
    Table.Yaw = -90;
    Table.Corner.DeckWidth = 6.*CmPerFoot;
    Table.Corner.DeckLength = 6.*CmPerFoot;
    Table.Corner.Height = 7*2.54;
    Table.Corner.EntryWidth = Table.Corner.DeckWidth;
    Table.Corner.EntryLength = (DividerToe.Y-CrestY)*CmPerFoot - CarpetRail::EndPadding;
    Table.Corner.ExitWidth = Table.Corner.DeckLength;
    // Leave a flat strip before the angled toe of the four-foot takeoff.
    Table.Corner.ExitLength = 2.5*CmPerFoot;
    Table.Corner.EntryCurvature = .25;
    Table.Corner.ExitCurvature = .4;
    Table.Corner.RailInset = CarpetRail::Width*.5;
    Table.Corner.RailExtension = 0;
    Table.Approach.bSet = true;
    Table.Approach.Local = (Floor({11.4,24.15})-Table.Position).GetRotated(-Table.Yaw);
    Table.bFillLane = true;
    FJumpGeometry::FitToRails(Table,Layout.Barriers,Layout.Room);
    Dot({9.2, 9.05});
    FJumpGeometry(Table).Mount(Layout.Barriers.Last(), Table.Id);

    // Lip, direction and lip-to-crest gap follow the CCW racing line.
    auto Double = [&](FVector2D Lip, double Yaw, double Gap, double RunUp) -> FJumpProfile& {
        auto& Jump = Layout.Jumps.AddDefaulted_GetRef();
        Jump.Position = Floor(Lip);
        Jump.Yaw = Yaw;
        Jump.Width = 6 * CmPerFoot;
        Jump.bFillLane = true;
        Jump.Profile.Gap = Gap * CmPerFoot;
        Jump.Approach.bSet = true;
        Jump.Approach.Local = {-RunUp * CmPerFoot, 0};
        return Jump.Profile;
    };
    Double({23.5, 12.32}, 3, 7, 8);
    auto& Return = Double({33, 20.85}, -176, 4.5, 7);
    Return.TakeoffLength = 3 * CmPerFoot;
    Return.TakeoffHeight = .65 * CmPerFoot;
    Return.LipDegrees = 21;
    // IMG_4792–4793. The long speed bump rises only 1.43 cm above
    // the 10 cm boundary. Keep the tape centered on the original crest.
    Return.LandingHeight = 4.5 * 2.54;
    Return.bRoundedLanding = true;
    Return.LandingLength = 3 * CmPerFoot;
    Return.FrontDegrees = FMath::RadiansToDegrees(FMath::Atan2(Return.LandingHeight, Return.LandingLength));

    // IMG_4784–4786. Use the 4 ft freestanding rail and the 8 ft rail
    // before the hairpin as scale references. Each lip has its own run.
    auto Drop = [&](double X, double RunFeet, double RiseInches, bool bRed) {
        auto& Jump = Layout.Jumps.AddDefaulted_GetRef();
        Jump.Type = ECarpetJumpType::DropOff;
        Jump.bFillLane = true;
        Jump.Position = Floor({X, 38.7});
        Jump.Drop.Width = (bRed ? 7.5 : 7.15)*CmPerFoot;
        Jump.Drop.Length = RunFeet*CmPerFoot;
        Jump.Drop.Rise = RiseInches*2.54;
        Jump.Drop.bRedFace = bRed;
        Jump.Approach.bSet = true;
        Jump.Approach.Local = {-(RunFeet+3.5)*CmPerFoot, 0};
    };
    Drop(51, 4.75, 4.5, false);
    Drop(67.75, 4.5, 4.75, true);
    Double({62.5, 12.1}, 0, 7, 10);
    for (int32 I = 1; I < Layout.Jumps.Num(); ++I)
        FJumpGeometry::FitToRails(Layout.Jumps[I],Layout.Barriers,Layout.Room);
    return Layout;
}

// Alternate generations so an interrupted write cannot destroy the last good
// library. Never replace an unreadable library with an empty one.
UCarpetLibrary* UCarpetLibrary::Read(const FString& Slot)
{
    UCarpetLibrary* Best = nullptr;
    bool bExists = false;
    for (const TCHAR* Suffix : { TEXT("_0"), TEXT("_1") })
    {
        if (!UGameplayStatics::DoesSaveGameExist(Slot + Suffix, 0)) continue;
        bExists = true;
        auto* Candidate = Cast<UCarpetLibrary>(UGameplayStatics::LoadGameFromSlot(Slot + Suffix, 0));
        if (!Candidate || Candidate->Revision <= 0 || (Best && Best->Revision >= Candidate->Revision)) continue;
        if (!Candidate->Layouts.ContainsByPredicate([](const FCarpetLayout& L) { return !L.IsReadable(); }))
            Best = Candidate;
    }
    return bExists ? Best : NewObject<UCarpetLibrary>();
}

bool UCarpetLibrary::Write(const FString& Slot, const FCarpetLayout& Layout) const
{
    if (!Layout.IsReadable()) return false;
    auto* Next = NewObject<UCarpetLibrary>();
    Next->Layouts = Layouts;
    Next->Revision = Revision + 1;
    auto* Existing = Next->Layouts.FindByPredicate([&](const FCarpetLayout& L) { return L.Id == Layout.Id; });
    if (Existing) *Existing = Layout;
    else Next->Layouts.Add(Layout);
    return UGameplayStatics::SaveGameToSlot(Next, Slot + (Next->Revision % 2 ? TEXT("_1") : TEXT("_0")), 0);
}
