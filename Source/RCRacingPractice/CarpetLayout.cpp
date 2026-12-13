#include "CarpetLayout.h"
#include "Kismet/GameplayStatics.h"

void FCarpetSketch::InsertCenter(int32 Index, FVector2D Position, double Width, double Split)
{
    // Split existing edge associations at the clicked parameter, including
    // points on the closing segment. Offsets stay in their own local frames.
    Split = FMath::Clamp(Split, .0001, .9999);
    for (auto* Side : { &Left, &Right })
    {
        int32 At = 0;
        for (FEdgeHandle& H : *Side)
        {
            if (H.Key >= Index) H.Key++;
            else if (H.Key > Index - 1 && Index == Center.Num() && !bClosed) H.Key++;
            else if (H.Key > Index - 1)
            {
                const double T = H.Key - (Index - 1);
                H.Key = T < Split ? Index - 1 + T / Split : Index + (T - Split) / (1 - Split);
            }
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

void FCarpetSketch::RemoveCenter(int32 Index)
{
    const bool bWasClosed = bClosed;
    const int32 OldLast = Center.Num() - 1;
    Center.RemoveAt(Index);
    if (Center.Num() < 3) bClosed = false;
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
            if (bWasClosed || H.Key > OldLast) return false;
            return (Index == 0 && H.Key < 1) || (Index == OldLast && H.Key > OldLast - 1);
        });
        for (FEdgeHandle& H : *Side)
        {
            // Merge the two neighboring segments, preserving point order.
            if (!bWasClosed && H.Key > OldLast) H.Key--;
            else if (Index == 0 && bWasClosed && H.Key < 1) H.Key = OldLast - .5 + H.Key * .5;
            else if (Index == 0 && bWasClosed && H.Key > OldLast) H.Key = OldLast - 1 + (H.Key - OldLast) * .5;
            else if (H.Key >= Index + 1) H.Key--;
            else if (H.Key > Index - 1) H.Key = Index - 1 + (H.Key - Index + 1) * .5;
        }
        Side->StableSort([](const FEdgeHandle& A, const FEdgeHandle& B) { return A.Key < B.Key; });
    }
}

bool FCarpetLayout::IsReadable() const
{
    if ((Version != 1 && Version != 2) || !Id.IsValid() || Name.TrimStartAndEnd().IsEmpty() ||
        Room.ContainsNaN() || Room.X <= 0 || Room.Y <= 0 || !FMath::IsFinite(Lane) || Lane <= 0 ||
        Sketch.Start.ContainsNaN() || !FMath::IsFinite(Sketch.Yaw) || Sketch.TangentScale.ContainsNaN() ||
        (Sketch.bClosed && Sketch.Center.Num() < 3) || Stand.Offset.ContainsNaN() ||
        !FMath::IsFinite(Stand.EyeHeight) || !FMath::IsFinite(Stand.HorizontalFOV) ||
        !FMath::IsFinite(Stand.RegionWidth) || !FMath::IsFinite(Stand.RegionHeight)) return false;
    TSet<FGuid> BarrierIds;
    for (const auto& B : Barriers)
    {
        if (!B.Id.IsValid() || BarrierIds.Contains(B.Id) || B.Kind < 0 || B.Kind > 5 ||
            B.Position.ContainsNaN() || !FMath::IsFinite(B.Yaw)) return false;
        BarrierIds.Add(B.Id);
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
    Point({4.1, 14.6});
    Arc({8.15, 18.45}, 4.05, 180, 0, 6);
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

TArray<FVector2D> FCarpetBarrier::Points() const
{
    TArray<FVector2D> Result;
    if (Kind < 2)
    {
        const double Half = (Kind == 0 ? 4 : 8) * CmPerFoot / 2;
        Result = {{-Half, 0}, {Half, 0}};
    }
    else if (Kind == 5) Result = {{0, 0}};
    else
    {
        const int32 Steps = (Kind - 1) * 9;
        for (int32 I = 0; I <= Steps; ++I)
        {
            const double A = FMath::DegreesToRadians(double(I) * 5);
            Result.Add({30 * FMath::Sin(A), (bMirror ? -1 : 1) * 30 * (1 - FMath::Cos(A))});
        }
    }
    for (auto& P : Result) P = Position + P.GetRotated(Yaw);
    return Result;
}
