// Windows console diagnostic using the same read-only DirectInput path as the game.
#define FLYSKY_PROBE
#include "../Source/RCRacingPractice/FlyskyWindows.h"
#include <iostream>

int wmain(int argc,wchar_t** argv)
{
    Flysky::WindowsInput Input;
    auto Devices=Input.List();
    std::wcout<<Devices.size()<<L" attached game controllers\n";
    for (size_t I=0; I<Devices.size(); ++I)
        std::wcout<<I<<L"  "<<Devices[I].Name<<L"  "<<std::hex<<Devices[I].Product<<std::dec<<L"  "<<Devices[I].Id<<std::endl;
    if (argc<2) return 0;
    auto Index=std::wcstoul(argv[1],nullptr,10);
    if (Index>=Devices.size() || (Devices[Index].Product&0xffff)!=0x284E ||
        !Input.Open(Devices[Index].Instance,GetDesktopWindow(),false)) return 1;
    int Seconds=argc==3?std::clamp(_wtoi(argv[2]),1,300):15;
    Flysky::Axes Axes{},Previous{};
    Flysky::Buttons Down,Last;
    for (int I=0; I<40*Seconds; ++I)
    {
        if (!Input.Read(Axes,Down)) { std::wcerr<<L"No sample\n"; return 2; }
        if (!I || Axes!=Previous || Down!=Last)
        {
            std::wcout<<I*25<<L"ms  ";
            for (auto Value : Axes) std::wcout<<Value<<L" ";
            std::wcout<<L"buttons ";
            for (size_t B=0; B<Down.size(); ++B) if (Down[B]) std::wcout<<(B+1)<<L" ";
            Last=Down;
            std::wcout<<std::endl;
            Previous=Axes;
        }
        Sleep(25);
    }
    return 0;
}
