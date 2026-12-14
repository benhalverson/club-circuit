#pragma once

#include "CarpetLayout.h"

class UProceduralMeshComponent;

namespace CarpetWallRide
{
    bool Contains(FVector2D P, FVector2D HalfRoom, double Width);
    void Build(UProceduralMeshComponent& Mesh, const FCarpetLayout& Layout);
}
