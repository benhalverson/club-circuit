#pragma once

#include "CarpetRailGeometry.h"

class UProceduralMeshComponent;

namespace CarpetWallRide
{
    void Build(UProceduralMeshComponent& Mesh, FVector2D Room);
    bool Blocks(const FCarpetLayout& Layout, const CarpetRail::FRectangle& Body);
}
