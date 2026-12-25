#pragma once

#include "CarpetRailGeometry.h"

class UProceduralMeshComponent;

// U follows the profile and V spans its nominal width. Optional transverse
// sections let the sides follow nonparallel dividers without tilting the lip.
struct FJumpFootprint
{
    FVector2D Origin, U, V;
    TArray<FVector> Rows = {};
    FVector2D Limits(double X) const;
    FVector2D Point(double X, double Y) const;
    FVector2D Coordinates(FVector2D P) const;
    bool Contains(FVector2D P) const;
    bool Intersects(const FJumpFootprint& Other) const;
    bool Intersects(const CarpetRail::FRectangle& Box) const;
    bool Intersects(const CarpetRail::FShape& Shape) const;
    bool Crosses(FVector2D A, FVector2D B) const;
    TArray<FVector2D> Outline() const;
};

struct FJumpSurface
{
    FJumpFootprint Area;
    // Chords in the unfolded profile. The first and last distances map to U=0 and 1.
    TArray<FVector2D> Chords;
    double HeightAt(double U, FVector* Normal = nullptr) const;
    FVector Vertex(int32 Sample, double V) const;
};

struct FJumpEdge
{
    FVector A, B;
};

struct FJumpGeometry
{
    // The physical top, exposed edges and two-dimensional editing views are
    // all derived from the same sampled sections. Never bridge a double's gap.
    TArray<FJumpSurface> Surfaces;
    TArray<FJumpEdge> Edges;
    TArray<FVector2D> Sections[2];
    TArray<FVector2D> Path;
    TArray<FJumpFootprint> Footprints;
    TArray<FVector2D> InsideRail;
    double DeckTravel = 0;

    static bool CanDraw(const FJumpProfile& Profile);
    static bool CanDraw(const FCarpetJump& Jump);
    static FString ProfileError(const FCarpetJump& Jump);
    explicit FJumpGeometry(const FCarpetJump& Jump);
    void AppendMesh(UProceduralMeshComponent& Mesh, int32 Index) const;
    bool Contains(FVector2D P) const;
    bool Hits(const CarpetRail::FRectangle& Body) const;
    bool Hits(const CarpetRail::FShape& Barrier) const;
    TOptional<double> HeightAt(FVector2D P, FVector* Normal = nullptr) const;

    bool Supports(const CarpetRail::FShape& Shape) const;
    bool SupportsRail(FVector2D A, FVector2D B) const;
    bool Mount(FCarpetBarrier& Barrier, FGuid Id) const;
    void Resolve(FCarpetBarrier& Barrier) const;
    void AppendRail(FVector2D A, FVector2D B, TArray<FTransform>& Instances) const;
    FTransform DotTransform(FVector2D P) const;
    static void Attach(FCarpetBarrier& Piece, const TArray<FCarpetJump>& Jumps);
    static void ResolveMounts(FCarpetLayout& Layout);
    static void FitToRails(FCarpetJump& Jump, TConstArrayView<FCarpetBarrier> Rails, FVector2D Room);

private:
    void BuildDouble(const FCarpetJump& Jump);
    void BuildDrop(const FCarpetJump& Jump);
    void BuildCorner(const FCarpetJump& Jump);
};

struct FJumpValidation
{
    FString Problem, Warning;
    TSet<int32> Invalid, Barriers;
    bool bStartBlocked = false;

    void Validate(const FCarpetLayout& Layout, const FCarpetGeometry& Lane);
    static FString ApproachError(const FCarpetLayout& Layout, int32 Index);
    static TOptional<double> StartHeight(const FCarpetLayout& Layout, const FCarpetSketch& Pose);
    static FString PoseError(const FCarpetLayout& Layout, const FCarpetSketch& Pose);
    static bool InsideLane(const CarpetRail::FRectangle& Box, const FCarpetGeometry& Lane, bool bClosed);
};
