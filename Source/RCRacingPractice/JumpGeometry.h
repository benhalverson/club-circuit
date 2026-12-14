#pragma once

#include "CarpetRailGeometry.h"

class UProceduralMeshComponent;

struct FJumpGeometry
{
    // Two strips in (distance from lip, height) coordinates. Never bridge the gap.
    TArray<FVector2D> Sections[2];
    CarpetRail::FRectangle Ramps[2];
    CarpetRail::FRectangle Footprint;

    static bool CanDraw(const FJumpProfile& Profile);
    static FString ProfileError(const FCarpetJump& Jump);
    explicit FJumpGeometry(const FCarpetJump& Jump);
    void AppendMesh(UProceduralMeshComponent& Mesh, int32 Index, const FCarpetJump& Jump) const;
    bool Hits(const CarpetRail::FRectangle& Body) const;
    bool Hits(const CarpetRail::FShape& Barrier) const;
};

struct FJumpValidation
{
    FString Problem, Warning;
    TSet<int32> Invalid, Barriers;
    bool bStartBlocked = false;

    void Validate(const FCarpetLayout& Layout, const FCarpetGeometry& Lane);
    static FString ApproachError(const FCarpetLayout& Layout, int32 Index);
    static FString PoseError(const FCarpetLayout& Layout, const FCarpetSketch& Pose);
    static bool InsideLane(const CarpetRail::FRectangle& Box, const FCarpetGeometry& Lane, bool bClosed);
};
