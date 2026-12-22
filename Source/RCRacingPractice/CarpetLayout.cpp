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
        BarrierIds.Add(B.Id);
    }
    for (const auto& J : Jumps)
    {
        if (!J.Id.IsValid() || BarrierIds.Contains(J.Id) || J.Position.ContainsNaN() || !FMath::IsFinite(J.Yaw) ||
            !FJumpGeometry::ProfileError(J).IsEmpty() || J.Approach.Local.ContainsNaN() ||
            !FMath::IsFinite(J.Approach.RelativeYaw) || !FMath::IsFinite(J.Attachment.Key) ||
            !FMath::IsFinite(J.Attachment.RelativeYaw)) return false;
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
    Layout.Room = FVector2D(85, 40) * CmPerFoot;
    Layout.Lane = 7.25 * CmPerFoot;
    Layout.Stand.EyeHeight = 342.5f;
    Layout.Stand.HorizontalFOV = 86;
    Layout.Stand.Offset.Y = -70.5;

    // The photo sketch uses feet from the back left corner, +Y toward the stand.
    auto& S = Layout.Sketch;
    auto Point = [&](FVector2D Feet) {
        S.InsertCenter(S.Center.Num(), Feet * CmPerFoot - Layout.Room * .5, Layout.Lane);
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
    Arc({16.65, 16.5}, 4.45, 180, 270, 4);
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
    Point({40.5, 35.7});
    Point({43.4, 36});
    Point({52, 36});
    Point({70.8, 36});
    Arc({74.6, 29.6}, 6.4, 90, 0, 4);
    Point({81, 27.55});

    // Alternating right-side hairpins and the return to the back straight.
    Arc({77.14, 24.15}, 3.86, 0, -180, 6);
    Arc({69.35, 24.48}, 3.93, 0, 180, 6);
    Arc({61.46, 24.17}, 3.96, 0, -180, 6);
    Arc({53.65, 24.45}, 3.85, 0, 180, 6);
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
    const auto Back = Bend({8.15, 9}, -90, false);
    Dot(Run(Back, 0, 68));
    Dot(Run({8.15, 9}, 90, 24));
    Dot({9.35, 8.73});
    Dot({44, 8.65});
    const auto Middle = Bend({16, 16.9}, -90, false);
    Dot(Run(Middle, 3, 20));
    // Two opposing 45° pieces finish the last 1.5 ft of the long divider.
    const auto Tip = Run({16, 16.9}, 90, 20);
    const auto Joint = Bend(Tip, 60, false, EBarrierKind::Bend45);
    Dot(Bend(Joint, 105, true, EBarrierKind::Bend45));
    Dot({16.95, 16.65});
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

    // Spine, near straight and alternating fingers of the right infield.
    const auto Near = Bend(Run({46, 7.5}, 90, 24), 90, true);
    const auto Exit = Bend(Run(Near, 0, 28), 0, true, EBarrierKind::Bend45);
    Dot({47.2, 31.7});
    const auto Top = Bend({53.65, 17.15}, -90, false);
    const auto End = Run(Top, 0, 28);
    Bend(Bend(End, 0, false), 90, true);
    Dot(Run({53.65, 17.15}, 90, 8));
    Dot({54.9, 16.9});
    Dot(Run({61.46, Near.Y}, -90, 8));
    Dot(Run({69.35, Top.Y}, 90, 8));
    Dot(Run(Run(Exit, -68.5, 4), -90, 4));
    Dot({68.65, 16.9});
    Dot({70.05, 16.9});
    Dot({60.8, 31.8});

    // Lip, direction and lip-to-crest gap follow the CCW racing line.
    auto Double = [&](FVector2D Lip, double Yaw, double Gap, double RunUp) -> FJumpProfile& {
        auto& Jump = Layout.Jumps.AddDefaulted_GetRef();
        Jump.Position = Floor(Lip);
        Jump.Yaw = Yaw;
        Jump.Width = 6 * CmPerFoot;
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
    Return.LandingHeight = .55 * CmPerFoot;
    Return.LandingLength = 3 * CmPerFoot;
    Double({62.5, 12.1}, 0, 7, 10);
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
