#pragma once

namespace B74
{
enum class Tread { PinSwag, FuzzFront, Mezzo, MiniDart, FuzzRear };

struct TireProduct
{
    Tread tread;
    bool front;
    const char* name;
};

inline constexpr TireProduct TireCatalog[] = {
    {Tread::PinSwag, true, "Pin Swag LP Wide pink 4062-101011"},
    {Tread::FuzzFront, true, "Fuzz Bite LP 4WD pink 3108-101011"},
    {Tread::Mezzo, false, "Mezzo yellow U6891"},
    {Tread::MiniDart, false, "Mini Dart yellow U6835"},
    {Tread::FuzzRear, false, "Fuzz Bite LP pink 3152-101021"}
};

struct TireResponse
{
    float grip=1.f;
    float cornering=1.f;
};

struct TireAssembly
{
    Tread tread;
    bool firm=false, closedCell=false, flexWheel=false, scrubbed=false, glued=false;

    bool Fits(bool front) const
    {
        for (const auto& product:TireCatalog)
            if (product.tread==tread) return product.front==front;
        return false;
    }

    // Provisional ratios relative to the fitted Pin Swag / Mezzo wheel assets.
    // Only the direction of the rear Fuzz Bite change has driver evidence.
    // Mini Dart changes initial response without assuming a peak grip advantage.
    TireResponse Response() const
    {
        TireResponse r;
        switch (tread)
        {
        case Tread::FuzzFront: r.cornering=.96f; break;
        case Tread::MiniDart: r.cornering=1.04f; break;
        case Tread::FuzzRear: r={.86f,.82f}; break;
        default: break;
        }
        if (firm) r.grip*=.95f;
        if (scrubbed) r.grip*=.97f;
        if (closedCell) r.cornering*=1.08f;
        if (flexWheel) r.cornering*=.96f;
        if (glued) r.cornering*=.90f;
        return r;
    }
};
}
