#include "FlyskyRadio.h"
#include "Async/Async.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "GenericPlatform/GenericWindow.h"
#include "Widgets/SWindow.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Styling/CoreStyle.h"
#include "FlyskyWindows.h"

#if PLATFORM_WINDOWS
namespace Flysky
{
static constexpr const TCHAR* RadioSection=TEXT("B74.Flysky");
static const TCHAR* AxisNames[]={TEXT("X"),TEXT("Y"),TEXT("Z"),TEXT("Rx"),TEXT("Ry"),TEXT("Rz"),TEXT("S1"),TEXT("S2")};
static const TCHAR* Prompts[]={
    TEXT("Release the trigger and center the wheel"),
    TEXT("Hold full left"), TEXT("Hold full right"),
    TEXT("Center the wheel and hold full throttle"),
    TEXT("Push the trigger to full brake"),
    TEXT("Release both controls to save")
};

class FRadio final : public FFlyskyRadio, public TSharedFromThis<FRadio>
{
    TWeakObjectPtr<UGameViewportClient> Viewport;
    TSharedPtr<SWidget> Panel;
    WindowsInput USB;
    TArray<FString> Ids,Names;
    FString Selected,Preferred,Message;
    bool bPro=true, bConnected=false, bActive=false, bWaitNeutral=true;
    bool bTesting=false, bFixture=false;
    double NextScan=0;
    TFuture<std::vector<Device>> PendingScan;
    bool bCycleDevice=false;
    TSet<FKey> Held;
    Axes Raw{};
    Calibration Capture;
    Profile Saved;
    bool bRecording=false;
    float NeutralSeconds=0;
    bool bShowOnStart=false;
    FString ConfigFile;
    FConfigFile Profiles;
    FString DeviceSection(const FString& Id) const { return FString(RadioSection)+TEXT(".")+Id; }

    FString Section() const
    {
        return FString::Printf(TEXT("%s.%s.%s"),RadioSection,*Selected,bPro?TEXT("ProPlus"):TEXT("NB4"));
    }

    void Load()
    {
        Saved={};
        TArray<FString> Values;
        Profiles.GetArray(*Section(),TEXT("Range"),Values);
        if (Values.Num()!=4) return;
        int I=0;
        for (Range* R : {&Saved.Left,&Saved.Right,&Saved.Gas,&Saved.Brake})
        {
            TArray<FString> Parts;
            if (Values[I++].ParseIntoArray(Parts,TEXT(","),false)!=3 ||
                !LexTryParseString(R->Axis,*Parts[0]) || !LexTryParseString(R->Center,*Parts[1]) ||
                !LexTryParseString(R->End,*Parts[2])) { Saved={}; return; }
        }
    }

    void Remember()
    {
        Preferred=bActive?Selected:FString();
        if (bTesting && !bFixture) return;
        Profiles.SetString(RadioSection,TEXT("Active"),*Preferred);
        if (bActive)
        {
            TArray<FString> Values;
            for (const Range* R : {&Saved.Left,&Saved.Right,&Saved.Gas,&Saved.Brake})
                Values.Add(FString::Printf(TEXT("%d,%d,%d"),R->Axis,R->Center,R->End));
            Profiles.SetArray(*Section(),TEXT("Range"),Values);
            Profiles.SetBool(*DeviceSection(Selected),TEXT("ProPlus"),bPro);
        }
        if (!Profiles.Write(ConfigFile,false))
            Message=TEXT("Unable to save calibration. Check Saved folder permissions.");
    }

    void Disconnect()
    {
        USB.Close();
        bConnected=false;
        bWaitNeutral=true;
        NeutralSeconds=0;
        bRecording=false;
        Capture={};
        Raw={};
    }

    void Scan(bool bNext)
    {
        // DirectInput enumeration can block for seconds during hotplug.
        // The worker owns its enumerator and never accesses the game or stick.
        if (!bFixture)
        {
            bCycleDevice|=bNext;
            if (!PendingScan.IsValid())
            {
                PendingScan=Async(EAsyncExecution::ThreadPool,[] { return WindowsInput().List(); });
                return;
            }
            if (!PendingScan.IsReady()) return;
            bNext=bCycleDevice;
            bCycleDevice=false;
        }
        NextScan=FPlatformTime::Seconds()+1.;
        Ids.Reset();
        Names.Reset();
        std::vector<Device> Devices;
        if (bFixture)
        {
            Ids.Add(TEXT("12345678-1111-2222-3333-123456789ABC"));
            Names.Add(TEXT("Simulated Noble"));
        }
        else
        {
            auto Found=PendingScan.Consume();
            for (auto& D : Found)
            {
                const FString Name(D.Name.c_str());
                // Ignore virtual CAD and Xbox devices. A generic USB controller
                // can be selected explicitly if its product string is ambiguous.
                if (Name.Contains(TEXT("3Dconnexion")) || Name.Contains(TEXT("Xbox"))) continue;
                Devices.push_back(MoveTemp(D));
            }
            for (const Device& D : Devices)
            {
                Ids.Add(D.Id.c_str());
                // The Pro+ enumerates with a generic DirectInput name on Windows.
                Names.Add(D.Product==0x8D0C284E ? TEXT("Flysky Noble Pro+ EN") : D.Name.c_str());
            }
        }
        int32 Index=Ids.IndexOfByKey(Selected);
        if (bNext && Ids.Num()) Index=(Index+1)%Ids.Num();
        if (Index==INDEX_NONE && !Preferred.IsEmpty())
        {
            Index=Ids.IndexOfByPredicate([this](const FString& Id)
            {
                bool bKnown=false;
                return Profiles.GetBool(*DeviceSection(Id),TEXT("ProPlus"),bKnown);
            });
        }
        if (Index==INDEX_NONE && Panel && Ids.Num())
        {
            for (int32 I=0; I<Names.Num(); ++I)
            {
                if (bFixture || (Devices[I].Product & 0xffff)==0x284e ||
                    Names[I].Contains(TEXT("Flysky")) || Names[I].Contains(TEXT("Noble")) || Names[I].Contains(TEXT("NB4")))
                {
                    Index=I;
                    break;
                }
            }
        }
        if (Index==INDEX_NONE) { Disconnect(); return; }
        if (Selected!=Ids[Index])
        {
            Disconnect();
            Selected=Ids[Index];
            bPro=true;
            if (!bTesting || bFixture)
                Profiles.GetBool(*DeviceSection(Selected),TEXT("ProPlus"),bPro);
            Load();
            bActive=!Preferred.IsEmpty() && Saved.Valid();
            Message.Reset();
        }
        if (bConnected) return;
        if (bFixture) { bConnected=true; return; }
        auto Window=Viewport->GetWindow();
        if (!Window || !Window->GetNativeWindow()) return;
        auto Handle=static_cast<HWND>(Window->GetNativeWindow()->GetOSWindowHandle());
        bConnected=USB.Open(Devices[Index],Handle);
    }

    FString Display() const
    {
        int32 Index=Ids.IndexOfByKey(Selected);
        FString Text=FString::Printf(TEXT("%s    /    %s\n%s\n\n"),
            bPro?TEXT("NB4 Pro+"):TEXT("NB4"),bConnected?TEXT("Input live"):TEXT("Waiting for USB"),
            Index!=INDEX_NONE?*Names[Index]:PendingScan.IsValid()?TEXT("Searching for controllers..."):TEXT("No Flysky detected. Check USB Function."));
        if (!bConnected && Index==INDEX_NONE && Ids.Num()>0) Text+=TEXT("Generic device available for manual selection\n");
        if (bConnected)
        {
            const auto& P=bRecording?Capture.Draft:Saved;
            Command C=P.Map(Raw);
            Text+=FString::Printf(TEXT("Steering   %+.1f%%       %s\nThrottle    %.1f%%       Brake    %.1f%%\n"),
                C.Steering*100,!P.Valid()?TEXT("Uncalibrated"):C.Neutral()?TEXT("Neutral"):TEXT(""),
                C.Throttle*100,C.Brake*100);
            for (int I=0;I<8;I++) Text+=FString::Printf(TEXT("%s  %d%s"),AxisNames[I],Raw[I],I%4==3?TEXT("\n"):TEXT("    "));
            if (P.Valid())
                Text+=FString::Printf(TEXT("\nWheel %s   %d  /  %d  /  %d\nThrottle %s   %d → %d     Brake %s   %d → %d\n"),
                    AxisNames[P.Left.Axis],P.Left.End,P.Left.Center,P.Right.End,
                    AxisNames[P.Gas.Axis],P.Gas.Center,P.Gas.End,AxisNames[P.Brake.Axis],P.Brake.Center,P.Brake.End);
            if (bRecording)
                Text+=FString::Printf(TEXT("\n%d / 6    %s\n[Enter] Capture      [C] Restart"),Capture.Step+1,Prompts[Capture.Step]);
            else Text+=TEXT("\n[C] Calibrate     [U] Use radio / local controls");
        }
        Text+=TEXT("\n\n[M] Next device    [P] Change model    [N] Close\n");
        Text+=Message.IsEmpty()?(bRecording?TEXT("Drive input disabled"):bActive?
            (bWaitNeutral?TEXT("Waiting for neutral"):TEXT("Radio active")):TEXT("Keyboard / Xbox active")):Message;
        return Text;
    }

    void TogglePanel()
    {
        if (Panel)
        {
            if (Viewport.IsValid()) Viewport->RemoveViewportWidgetContent(Panel.ToSharedRef());
            Panel.Reset();
            if (bRecording) bWaitNeutral=true;
            bRecording=false;
            if (!bActive) Disconnect();
            return;
        }
        Message.Reset();
        const TWeakPtr<FRadio> Weak=AsShared();
        SAssignNew(Panel,SVerticalBox)
        .Visibility(EVisibility::HitTestInvisible)
        +SVerticalBox::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(22)
        [
            SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
            .BorderBackgroundColor(FLinearColor(.012f,.019f,.027f,1)).Padding(20)
            [
                SNew(SVerticalBox)
                +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,10)
                [
                    SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold",14))
                    .ColorAndOpacity(FLinearColor(.31f,.84f,1.f))
                    .Text(FText::FromString(TEXT("FLYSKY    /    USB RADIO")))
                ]
                +SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular",12))
                    .Text_Lambda([Weak] {
                        auto Radio=Weak.Pin();
                        return Radio?FText::FromString(Radio->Display()):FText();
                    })
                ]
            ]
        ];
        Viewport->AddViewportWidgetContent(Panel.ToSharedRef(),30);
        if (!bConnected) Scan(false);
    }

    void CaptureStep()
    {
        Message.Reset();
        if (Capture.Step<5)
        {
            if (!Capture.Record(Raw)) Message=TEXT("Check the direction and move only the requested control");
            return;
        }
        if (!Capture.Draft.Map(Raw).Neutral()) { Message=TEXT("Center the wheel and release the trigger"); return; }
        Saved=Capture.Draft;
        bActive=true;
        bRecording=false;
        bWaitNeutral=true;
        Remember();
    }

public:
    explicit FRadio(UGameViewportClient* InViewport) : Viewport(InViewport)
    {
#if WITH_EDITOR
        bTesting=FParse::Param(FCommandLine::Get(),TEXT("CarpetTest"));
        bFixture=bTesting && FParse::Param(FCommandLine::Get(),TEXT("FlyskyFixture"));
#endif
        bShowOnStart=FParse::Param(FCommandLine::Get(),TEXT("FlyskySetup"));
        ConfigFile=FPaths::ProjectSavedDir()/(bFixture?TEXT("FlyskyTest.ini"):TEXT("Flysky.ini"));
        if ((!bTesting || bFixture) && FPaths::FileExists(ConfigFile))
        {
            Profiles.Read(ConfigFile);
            Profiles.GetString(RadioSection,TEXT("Active"),Preferred);
        }
        if (!Preferred.IsEmpty())
        {
            Selected=Preferred;
            Profiles.GetBool(*DeviceSection(Selected),TEXT("ProPlus"),bPro);
            Load();
            bActive=Saved.Valid();
        }
    }

    ~FRadio() override { if (Panel) TogglePanel(); }

    FFlyskySample Tick(APlayerController* Player,float Dt) override
    {
        if (!Player || !Player->PlayerInput || !Viewport.IsValid()) { Disconnect(); return {}; }
        auto Press=[&](FKey Key)
        {
            if (!Player->IsInputKeyDown(Key)) { Held.Remove(Key); return false; }
            if (Held.Contains(Key)) return false;
            Held.Add(Key);
            return true;
        };
        if (bShowOnStart || Press(EKeys::N))
        {
            bShowOnStart=false;
            TogglePanel();
        }
        if (!Panel && !bActive) return {};
        const bool bNext=Panel && Press(EKeys::M);
        if (bNext || PendingScan.IsValid() || (!bConnected && FPlatformTime::Seconds()>=NextScan)) Scan(bNext);
        if (!bConnected) return {};
        if (bFixture)
        {
            if (Player->IsInputKeyDown(EKeys::J)) { Disconnect(); NextScan=0; return {}; }
            Raw[0]=32768+FMath::RoundToInt(Player->PlayerInput->GetRawKeyValue(EKeys::Gamepad_RightX)*30000);
            Raw[1]=32768-FMath::RoundToInt(Player->PlayerInput->GetRawKeyValue(EKeys::Gamepad_RightY)*28000);
        }
        else if (!USB.Read(Raw))
        {
            Disconnect();
            return {};
        }
        if (Panel)
        {
            if (Press(EKeys::P))
            {
                bPro=!bPro;
                bActive=false;
                bWaitNeutral=true;
                bRecording=false;
                Message.Reset();
                Load();
            }
            if (Press(EKeys::C))
            {
                Capture={};
                bRecording=true;
                bWaitNeutral=true;
                Message.Reset();
            }
            if (Press(EKeys::Enter) && bRecording) CaptureStep();
            if (Press(EKeys::U) && !bRecording)
            {
                bActive=!bActive && Saved.Valid();
                bWaitNeutral=true;
                Message=Saved.Valid()?TEXT(""):TEXT("Calibrate this profile first");
                if (Saved.Valid()) Remember();
            }
        }
        if (bRecording) return {true,{}};
        if (!bActive) return {};
        Command C=Saved.Map(Raw);
        // DirectInput can synthesize one centered sample before the first
        // hardware report. Require sustained neutral after acquisition.
        if (bWaitNeutral)
        {
            NeutralSeconds=C.Neutral()?NeutralSeconds+FMath::Min(Dt,.04f):0;
            if (NeutralSeconds<.1f) return {true,{}};
            bWaitNeutral=false;
            NeutralSeconds=0;
            UE_LOG(LogTemp,Display,TEXT("Flysky %s active at neutral. Wheel %s %d, trigger %s %d"),
                bPro?TEXT("NB4 Pro+"):TEXT("NB4"),AxisNames[Saved.Left.Axis],Raw[Saved.Left.Axis],
                AxisNames[Saved.Gas.Axis],Raw[Saved.Gas.Axis]);
        }
        return {true,C};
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
