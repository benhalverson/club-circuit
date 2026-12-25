#pragma once

#include "CarpetLayout.h"

namespace CarpetRail
{
    constexpr double Width = 10;
    constexpr double EndPadding = .1;
    constexpr double Radius = 30;
    constexpr double DotRadius = 15;
    constexpr double DotHeight = 3;
    constexpr double JointTolerance = .1; // 1 mm in world units

    inline bool Connected(double Distance) { return Distance <= JointTolerance + 1.e-8; }

    struct FRectangle
    {
        FVector2D Center, Forward, Half;

        FVector2D Side() const { return {-Forward.Y, Forward.X}; }
        double Project(FVector2D Axis) const;
        FBox2D Bounds() const;
        FTransform Transform(double Height) const;
        double Distance(FVector2D P) const;
        bool Intersects(const FRectangle& Other) const;
        bool IntersectsSegment(FVector2D A, FVector2D B) const;
        bool Clip(FVector2D Origin, FVector2D Axis, double& Near, double& Far) const;
    };

    FRectangle Segment(FVector2D A, FVector2D B, double Thickness = Width);
    FRectangle Buggy(const FCarpetSketch& Sketch);
    bool Conflicts(const FCarpetBarrier& A, const FCarpetBarrier& B);

    struct FShape
    {
        explicit FShape(const FCarpetBarrier& Piece);
        FBox2D Bounds;
        TArray<FRectangle> Boxes;
        bool Inside(FVector2D Room) const;
        double Distance(FVector2D P) const;
        bool Hits(const FRectangle& Body) const;
    };

    struct FDriveCheck
    {
        FString Problem;
        TSet<int32> Invalid;
        bool bStartBlocked = false;

        void Validate(const FCarpetLayout& Layout);
    };

    // Half-open indices into the ordered preview. Only a closed run wraps.
    struct FRun
    {
        int32 Begin, End;
        bool bClosed;

        static FRun ForSide(bool bLeft, int32 Split, int32 Count, bool bLoop)
        {
            return {bLeft ? 0 : Split, bLeft ? Split : Count, bLoop};
        }

        int32 Next(int32 I) const { return I+1 < End ? I+1 : bClosed ? Begin : INDEX_NONE; }
        int32 Previous(int32 I) const { return I > Begin ? I-1 : bClosed ? End-1 : INDEX_NONE; }
    };

    struct FGap
    {
        FVector2D From, To;
    };

    struct FConflict
    {
        int32 Piece;
        FVector2D Focus;
    };

    struct FValidation
    {
        TArray<FGap> Gaps;
        TArray<FConflict> Conflicts;
        TSet<int32> Invalid;
        TArray<FIntPoint> Overlaps;
        int32 Outside = 0;
        int32 RampHits = 0;

        bool IsValid() const { return Conflicts.IsEmpty(); }
        void Validate(const TArray<FCarpetBarrier>& Pieces, int32 LeftCount, const FCarpetLayout& Layout, const FCarpetGeometry& Geometry);
    };

    void Fit(const TArray<FVector2D>& Edge, double Offset, bool bClosed, TArray<FCarpetBarrier>& Result);
    void Separate(TArray<FCarpetBarrier>& Pieces, int32 LeftCount, bool bClosed, const TArray<FIntPoint>& Pairs);
    void Connect(TArrayView<FCarpetBarrier> Pieces, bool bClosed, FVector2D Room);
}
