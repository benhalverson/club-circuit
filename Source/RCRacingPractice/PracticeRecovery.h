#pragma once

#include "PracticeTiming.h"

namespace PracticeRecovery
{
    TOptional<FCarpetSketch> FindPose(const FCarpetLayout& Layout, const FCarpetGeometry& Lane,
        const FTimingLoop& Gate, FVector2D LastOnCourse);
}
