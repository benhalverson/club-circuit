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
    if (Version != 1 || !Id.IsValid() || Name.TrimStartAndEnd().IsEmpty() ||
        Room.ContainsNaN() || Room.X <= 0 || Room.Y <= 0 || !FMath::IsFinite(Lane) || Lane <= 0 ||
        Sketch.Start.ContainsNaN() || !FMath::IsFinite(Sketch.Yaw) || Sketch.TangentScale.ContainsNaN() ||
        (Sketch.bClosed && Sketch.Center.Num() < 3) || Stand.Offset.ContainsNaN() ||
        !FMath::IsFinite(Stand.EyeHeight) || !FMath::IsFinite(Stand.HorizontalFOV) ||
        !FMath::IsFinite(Stand.RegionWidth) || !FMath::IsFinite(Stand.RegionHeight)) return false;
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
