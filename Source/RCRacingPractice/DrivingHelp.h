#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

#include "GameFramework/PlayerController.h"

namespace DrivingHelp
{
inline bool Pressed(TSet<FKey>& Held, APlayerController* Player,const FKey& Key)
{
    if (!Player->IsInputKeyDown(Key)) { Held.Remove(Key); return false; }
    if (Held.Contains(Key)) return false;
    Held.Add(Key);
    return true;
}

enum class Action { Panel, Device, Model, Activate, Calibrate, Capture, AssignMarshal, AssignRetry, Clear };
struct Binding
{
    FKey Key;
    const TCHAR* Text;
    FString Label() const { return FString::Printf(TEXT("[%s] %s"),*Key.GetDisplayName().ToString(),Text); }
};

// Live Coding can retain a previous, shorter static binding table across patches.
inline Binding Shortcut(Action A)
{
    switch (A)
    {
    case Action::Panel:         return {EKeys::N, TEXT("Radio setup")};
    case Action::Device:        return {EKeys::M, TEXT("Next device")};
    case Action::Model:         return {EKeys::P, TEXT("Select model")};
    case Action::Activate:      return {EKeys::U, TEXT("Activate / cancel / return to local")};
    case Action::Calibrate:     return {EKeys::C, TEXT("Start / restart calibration")};
    case Action::Capture:       return {EKeys::Enter, TEXT("Capture position")};
    case Action::AssignMarshal: return {EKeys::H, TEXT("Assign Marshal")};
    case Action::AssignRetry:   return {EKeys::G, TEXT("Assign Retry section")};
    case Action::Clear:         return {EKeys::Delete, TEXT("Clear the selected assignment")};
    }
    checkNoEntry();
    return {EKeys::Invalid, TEXT("")};
}

inline FString KeyName(Action A) { return Shortcut(A).Key.GetDisplayName().ToString(); }

inline FString RadioKeys()
{
    FString Result;
    for (Action A : {Action::Panel,Action::Device,Action::Model,Action::Activate,Action::Calibrate,Action::Capture,
        Action::AssignMarshal,Action::AssignRetry,Action::Clear})
        Result+=Shortcut(A).Label()+TEXT("\n");
    return Result.TrimEnd();
}

inline FString CalibrationGuide()
{
    return FString::Printf(
    TEXT("Release both  →  full left  →  full right  →  full throttle  →  full brake  →  release both.\n")
    TEXT("Connecting restores calibration. Press %s to drive, then release all controls.\n")
    TEXT("D/R scales steering both ways. EPA sets individual limits. Expo shapes response near center."),*KeyName(Action::Activate));
}
inline constexpr const TCHAR* Driving=
    TEXT("W / S   Drive / brake     A / D   Steer     Space   Handbrake\n")
    TEXT("Xbox   Left stick steers, RT drives, LT brakes\n")
    TEXT("At rest, release brake and hold it again to reverse. Throttle drives forward.\n")
    TEXT("Tab   Stand / chase     Backspace   Reset     I   Inspect\n")
    TEXT("F2   Stand settings     Arrows   Move     PgUp / PgDn   Height");
inline constexpr const TCHAR* Steering=
    TEXT("K   Steering view     1 / 2   Left EPA −/+     3 / 4   Right EPA −/+\n")
    TEXT("5   Horn hole     0   Restore defaults\n")
    TEXT("In-game EPA applies to Xbox and keyboard. Set Flysky EPA on the transmitter.");
}
