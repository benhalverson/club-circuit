#pragma once

#include "CarpetRailGeometry.h"

class UProceduralMeshComponent;

namespace CarpetWallRide
{
    void Build(UProceduralMeshComponent& Mesh, const FCarpetLayout& Layout);
    bool Blocks(const FCarpetLayout& Layout, const CarpetRail::FRectangle& Body);
}
