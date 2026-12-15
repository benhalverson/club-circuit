#pragma once

namespace B74
{
enum class Tread { PinSwag, FuzzFront, Mezzo, MiniDart, FuzzRear };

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
        if (front) return tread==Tread::PinSwag || tread==Tread::FuzzFront;
        return tread==Tread::Mezzo || tread==Tread::MiniDart || tread==Tread::FuzzRear;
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
