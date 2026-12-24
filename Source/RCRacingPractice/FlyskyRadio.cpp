#include "FlyskyRadio.h"
#include "DrivingHelp.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "GenericPlatform/GenericWindow.h"
#include "Widgets/SWindow.h"
#include "FlyskyDevices.h"

#if PLATFORM_WINDOWS
namespace Flysky
{
using DrivingHelp::Action;
using DrivingHelp::Shortcut;
using DrivingHelp::KeyName;
static constexpr const TCHAR* Prompts[]={
    TEXT("Release the trigger and center the wheel"),
    TEXT("Hold full left"), TEXT("Hold full right"),
    TEXT("Center the wheel and hold full throttle"),
    TEXT("Push the trigger to full brake"),
    TEXT("Release both controls to save")
};
static_assert(UE_ARRAY_COUNT(Prompts)==static_cast<int>(Stage::Count));

class FRadio final : public FFlyskyRadio
{
    TWeakObjectPtr<UGameViewportClient> Viewport;
    WindowsInput USB;
    Discovery Devices;
    Profiles Store;
    Controller Selected;
    Model Type=Model::Unknown;
    FString Message;
    Handoff Gate;
    TSet<FKey> Held;
    bool Connected=false, Panel=false, Recording=false, Fixture=false, Disabled=false;
    Axes Raw{};
    Calibration Capture;
    Profile Saved;
    Bindings Map;
    ButtonMonitor ButtonsSeen;
    Recovery Assign=Recovery::None;

    void LoadProfile()
    {
        Saved=Store.Load(Selected,Type);
        Map=Store.LoadButtons(Selected,Type);
    }

    void BindButton(int Index)
    {
        Bindings Draft=Map;
        (Assign==Recovery::Marshal ? Draft.Marshal : Draft.Retry)=Index;
        if (!Draft.Valid()) { Message=TEXT("Already assigned. Choose a different button."); return; }
        if (!Store.SaveButtons(Selected,Type,Draft)) { Message=TEXT("Could not save the assignment."); return; }
        Map=Draft;
        Assign=Recovery::None;
        Message=Index<0?TEXT("Assignment cleared."):TEXT("Assignment saved.");
    }

    void Disconnect()
    {
        USB.Close();
        Connected=false;
        Gate.Reset();
        Recording=false;
        Devices.Invalidate();
        Message.Reset();
        Raw={};
        ButtonsSeen={};
        Assign=Recovery::None;
    }

    void Discover(bool Cycle,bool Unplugged)
    {
        if (!Devices.Update(Cycle,Connected,Fixture,Unplugged)) return;
        const auto* Choice=Devices.Choose(Selected.Id.IsEmpty()?FString():Selected.Key(),Store.Preferred);
        if (!Choice) return;
        if (Choice->Key()!=Selected.Key())
        {
            Selected=*Choice;
            Disconnect();
            Type=Selected.Known;
            LoadProfile();
        }
        else Selected=*Choice;
        if (Connected) return;
        if (Fixture) { Connected=true; return; }
        auto Window=Viewport->GetWindow();
        if (!Window || !Window->GetNativeWindow()) return;
        auto Handle=static_cast<HWND>(Window->GetNativeWindow()->GetOSWindowHandle());
        Connected=USB.Open(Selected.Instance,Handle);
        if (Connected) UE_LOG(LogTemp,Display,TEXT("Flysky %s connected, calibrated=%d, local input active"),ModelName(),Saved.Valid());
    }

    void CaptureStep()
    {
        Message.Reset();
        if (Capture.Step!=Stage::Release)
        {
            if (!Capture.Record(Raw)) Message=TEXT("Move only the requested control");
            return;
        }
        if (!Capture.Draft.Map(Raw).Neutral()) { Message=TEXT("Center the wheel and release the trigger"); return; }
        if (!Store.Save(Selected,Type,Capture.Draft))
        {
            Message=TEXT("Save failed. Check Saved folder permissions and retry.");
            return;
        }
        Saved=Capture.Draft;
        Recording=false;
    }

    const TCHAR* ModelName() const
    {
        return Type==Model::ProPlus?TEXT("NB4 Pro+"):Type==Model::NB4?TEXT("NB4"):TEXT("Select model");
    }

public:
    explicit FRadio(UGameViewportClient* InViewport) : Viewport(InViewport)
    {
#if WITH_EDITOR
        bool Testing=FParse::Param(FCommandLine::Get(),TEXT("CarpetTest"));
        Fixture=Testing && FParse::Param(FCommandLine::Get(),TEXT("FlyskyFixture"));
        Disabled=(Testing && !Fixture) || FParse::Param(FCommandLine::Get(),TEXT("B74StandaloneTest"));
#endif
        Panel=FParse::Param(FCommandLine::Get(),TEXT("FlyskySetup"));
        if (!Disabled) Store.Open(Fixture);
    }

    FString Status() const override
    {
        if (!Connected) return Selected.Id.IsEmpty()?TEXT("Keyboard / Xbox"):TEXT("Radio disconnected · Local");
        if (Recording) return TEXT("Calibrating · Drive off");
        if (Gate.Mode==Handoff::State::Active) return FString(ModelName())+TEXT(" active");
        if (Gate.Mode==Handoff::State::Waiting) return TEXT("Waiting for neutral · Local");
        if (!Saved.Valid()) return TEXT("Radio setup needed · Local");
        return FString(ModelName())+TEXT(" · ")+KeyName(Action::Activate)+TEXT(" to activate · Local");
    }

    bool PanelOpen() const override { return Panel; }

    FFlyskyPanelText PanelText() const override
    {
        if (!Panel) return {};
        FFlyskyPanelText Display;
        FString& Text = Display.Readings;
        if (!Connected)
        {
            Text=Devices.Searching()?TEXT("Searching for controllers…"):TEXT("Waiting for radio · Check USB Function");
            if (Devices.Found.Num()) Text+=TEXT("\n")+Shortcut(Action::Device).Label();
        }
        else
        {
            static const TCHAR* Names[]={TEXT("X"),TEXT("Y"),TEXT("Z"),TEXT("Rx"),TEXT("Ry"),TEXT("Rz"),TEXT("S1"),TEXT("S2")};
            const auto& P=Recording?Capture.Draft:Saved;
            const Command C=P.Map(Raw);
            Text=FString::Printf(TEXT("%s   /   %.30s\n\nSteering   %+.1f%%     %s\nThrottle   %.1f%%     Brake   %.1f%%\n"),
                ModelName(),*Selected.Name,C.Steering*100,!P.Valid()?TEXT("Uncalibrated"):C.Neutral()?TEXT("Neutral"):TEXT(""),
                C.Throttle*100,C.Brake*100);
            for (int I=0;I<8;I++) Text+=FString::Printf(TEXT("%s  %d%s"),Names[I],Raw[I],I%4==3?TEXT("\n"):TEXT("    "));
            if (P.Valid())
                Text+=FString::Printf(TEXT("\nWheel %s   %d  /  %d  /  %d\nThrottle %s   %d → %d     Brake %s   %d → %d\n"),
                    Names[P.Left.Axis],P.Left.End,P.Left.Center,P.Right.End,
                    Names[P.Gas.Axis],P.Gas.Center,P.Gas.End,Names[P.Brake.Axis],P.Brake.Center,P.Brake.End);
            if (Recording)
            {
                const int Index=static_cast<int>(Capture.Step);
                Display.Prompt=FString::Printf(TEXT("%d / %d    %s"),Index+1,int(UE_ARRAY_COUNT(Prompts)),Prompts[Index]);
            }
            else
            {
                auto Button=[](int Index) { return Index<0 ? FString(TEXT("—")) : FString::FromInt(Index+1); };
                Text+=TEXT("\nMarshal  ")+Button(Map.Marshal)+TEXT("     Retry  ")+Button(Map.Retry)+TEXT("     Down ");
                if (ButtonsSeen.Down.none()) Text+=TEXT("—");
                for (int I=0; I<128; ++I) if (ButtonsSeen.Down[I]) Text+=Button(I)+TEXT(" ");
                if (Assign!=Recovery::None)
                    Text+=FString::Printf(TEXT("\nPress a new %s button or Delete to clear."),Assign==Recovery::Marshal?TEXT("Marshal"):TEXT("Retry"));
            }
        }
        Display.Status=Status();
        if (!Message.IsEmpty()) Display.Status+=TEXT("\n")+Message;
        return Display;
    }

    FFlyskySample Tick(APlayerController* Player,float Dt,bool LocalIdle,bool Covered) override
    {
        if (Disabled) return {};
        if (!Player || !Player->PlayerInput || !Viewport.IsValid()) { Disconnect(); return {}; }
        auto Press=[&](Action A) { return DrivingHelp::Pressed(Held,Player,Shortcut(A).Key); };
        const bool Activate=Press(Action::Activate);
        const bool ModelPressed=Press(Action::Model);
        const bool Start=Press(Action::Calibrate);
        const bool Record=Press(Action::Capture);
        const bool Next=Press(Action::Device);
        const bool Marshal=Press(Action::AssignMarshal);
        const bool Retry=Press(Action::AssignRetry);
        const bool Clear=Press(Action::Clear);
        if (Press(Action::Panel) && !Covered)
        {
            Panel=!Panel;
            Assign=Recovery::None;
            Recording=false;
            Message.Reset();
        }
        const bool Unplugged=Fixture && Player->IsInputKeyDown(EKeys::J);
        if (Fixture && ((Unplugged && Selected.Known==Model::ProPlus && Connected) ||
            Player->IsInputKeyDown(EKeys::Y))) { Disconnect(); return {}; }
        const bool Editing=Panel && !Covered;
        const bool Cycle=Editing && Next;
        if (Cycle) Disconnect();
        Discover(Cycle,Unplugged);
        if (!Connected) return {};
        Buttons Down;
        if (Fixture)
        {
            Raw[0]=32768+FMath::RoundToInt(Player->PlayerInput->GetRawKeyValue(EKeys::Gamepad_RightX)*30000);
            Raw[1]=32768-FMath::RoundToInt(Player->PlayerInput->GetRawKeyValue(EKeys::Gamepad_RightY)*28000);
            Down[12]=Player->IsInputKeyDown(EKeys::L);
            Down[98]=Player->IsInputKeyDown(EKeys::O);
        }
        else if (!USB.Read(Raw,Down)) { Disconnect(); return {}; }
        const Buttons Edges=ButtonsSeen.Read(Down);

        if (Editing && ModelPressed)
        {
            if (Selected.Known!=Model::Unknown)
                Message=TEXT("Hardware identified · ")+Shortcut(Action::Device).Label();
            else
            {
                Gate.Reset();
                Recording=false;
                Message.Reset();
                Type=Type==Model::ProPlus?Model::NB4:Model::ProPlus;
                Assign=Recovery::None;
                LoadProfile();
            }
        }
        if (Editing && Start)
        {
            Assign=Recovery::None;
            Gate.Reset();
            Capture={};
            Recording=Type!=Model::Unknown;
            Message=Recording?FString():Shortcut(Action::Model).Label();
        }
        if (Recording)
        {
            if (Record && Editing) CaptureStep();
            return {true,{}};
        }
        const bool Binding=Assign!=Recovery::None || (Editing && (Marshal || Retry));
        if (Editing && (Marshal || Retry))
        {
            Message.Reset();
            if (!Saved.Valid()) Message=TEXT("Calibrate before assigning buttons.");
            else
            {
                const Recovery Choice=Marshal?Recovery::Marshal:Recovery::Retry;
                Assign=Choice==Assign?Recovery::None:Choice;
            }
        }
        else if (Editing && Assign!=Recovery::None)
        {
            if (Clear) BindButton(-1);
            else if (Edges.count()==1 && Down.count()==1)
            {
                for (int I=0; I<128; ++I) if (Edges[I]) { BindButton(I); break; }
            }
        }
        if (Activate && (!Covered || Gate.Mode!=Handoff::State::Local))
        {
            Message.Reset();
            if (!Saved.Valid()) { Panel=true; Message=TEXT("Calibrate this profile first."); }
            else
            {
                Gate.Toggle();
                if (Gate.Mode==Handoff::State::Waiting && !Store.PreferredModel(Selected,Type) &&
                    !Store.Save(Selected,Type,Saved)) Message=TEXT("Could not save device preference.");
            }
        }
        const Command C=Saved.Map(Raw);
        const bool Waiting=Gate.Mode==Handoff::State::Waiting;
        if (!Gate.Override(C,LocalIdle,Dt)) return {};
        if (Waiting) UE_LOG(LogTemp,Display,TEXT("Flysky %s activated after driver request and neutral hold"),ModelName());
        return {true,C,Waiting || Binding || Covered ? Recovery::None : Map.Match(Edges)};
    }
};
}
#endif

TSharedPtr<FFlyskyRadio> FFlyskyRadio::Create(UGameViewportClient* Viewport)
{
#if PLATFORM_WINDOWS
    if (Viewport) return MakeShared<Flysky::FRadio>(Viewport);
#endif
    return nullptr;
}
