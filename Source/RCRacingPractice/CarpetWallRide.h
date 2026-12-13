#pragma once

#include "CarpetLayout.h"

class UProceduralMeshComponent;

namespace CarpetWallRide
{
    // From the back straight to the outside of the first hairpin.
    constexpr double Length = (18.45 + 8.15) * CmPerFoot;
    void Build(UProceduralMeshComponent& Mesh, const FCarpetLayout& Layout);
}
