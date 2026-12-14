#pragma once

#include "FlyskyInput.h"
#include <vector>
#include <string>

#if defined(_WIN32)
#if defined(FLYSKY_PROBE)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#endif
#ifndef DIRECTINPUT_VERSION
#define DIRECTINPUT_VERSION 0x0800
#endif
#include <dinput.h>

namespace Flysky
{
struct Device
{
    GUID Instance;
    unsigned long Product;
    std::wstring Name,Id;
};

// Only acquire the selected joystick. Never change system mappings, dead zones
// or calibration. The Windows instance GUID survives enumeration order changes.
class WindowsInput
{
    IDirectInput8W* Input=nullptr;
    IDirectInputDevice8W* Stick=nullptr;

    bool Initialize()
    {
        return Input || SUCCEEDED(DirectInput8Create(GetModuleHandleW(nullptr),DIRECTINPUT_VERSION,
            IID_IDirectInput8W,reinterpret_cast<void**>(&Input),nullptr));
    }

    static BOOL CALLBACK Collect(const DIDEVICEINSTANCEW* Info,void* Context)
    {
        wchar_t Id[64]{};
        // Unreal's INI parser consumes unquoted braces as multiline delimiters.
        // Store the 36-character GUID consistently in memory and on disk.
        if (!StringFromGUID2(Info->guidInstance,Id,64)) return DIENUM_CONTINUE;
        const std::wstring Key(Id+1,36);
        static_cast<std::vector<Device>*>(Context)->push_back({Info->guidInstance,Info->guidProduct.Data1,Info->tszProductName,Key});
        return DIENUM_CONTINUE;
    }
public:
    WindowsInput() = default;
    WindowsInput(const WindowsInput&)=delete;
    WindowsInput& operator=(const WindowsInput&)=delete;
    ~WindowsInput()
    {
        Close();
        if (Input) Input->Release();
    }

    std::vector<Device> List()
    {
        std::vector<Device> Devices;
        if (!Initialize()) return Devices;
        Input->EnumDevices(DI8DEVCLASS_GAMECTRL,Collect,&Devices,DIEDFL_ATTACHEDONLY);
        return Devices;
    }

    void Close()
    {
        if (Stick) { Stick->Unacquire(); Stick->Release(); Stick=nullptr; }
    }

    bool Open(const GUID& Instance, HWND Window, bool Foreground=true)
    {
        Close();
        if (!Window || !Initialize() || FAILED(Input->CreateDevice(Instance,&Stick,nullptr))) return false;
        if (FAILED(Stick->SetDataFormat(&c_dfDIJoystick2)) ||
            FAILED(Stick->SetCooperativeLevel(Window,DISCL_NONEXCLUSIVE|(Foreground?DISCL_FOREGROUND:DISCL_BACKGROUND))))
        {
            Close();
            return false;
        }
        if (FAILED(Stick->Acquire())) { Close(); return false; }
        return true;
    }

    bool Read(Axes& Values, Buttons& Down)
    {
        if (!Stick) return false;
        DIJOYSTATE2 State{};
        // Do not silently reacquire. The caller must revoke control, then
        // open a new connection and wait for explicit driver activation.
        if (FAILED(Stick->Poll()) || FAILED(Stick->GetDeviceState(sizeof(State),&State))) return false;
        Values={int(State.lX),int(State.lY),int(State.lZ),int(State.lRx),int(State.lRy),int(State.lRz),int(State.rglSlider[0]),int(State.rglSlider[1])};
        for (size_t I=0; I<Down.size(); ++I) Down[I]=(State.rgbButtons[I]&0x80)!=0;
        return true;
    }
};
}
#if !defined(FLYSKY_PROBE)
#include "Windows/HideWindowsPlatformTypes.h"
#endif
#endif
