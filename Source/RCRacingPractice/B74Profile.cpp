// Standalone rendering check, opt-in only. Run UnrealEditor -game on the measured straight.
#if WITH_EDITOR
#include "B74Presentation.h"
#include "Containers/Ticker.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "UnrealClient.h"

namespace
{
    struct FBuggyProfile
    {
        TWeakObjectPtr<UWorld> World;
        TArray<double> Intervals;
        int Frame = 0;
        bool Throttle = false;
        double LastFrame = 0;
        FVector Origin = FVector::ZeroVector;

        bool Fail(const TCHAR* Problem)
        {
            UE_LOG(LogTemp, Error, TEXT("B74 PROFILE FAILED %s"), Problem);
            FPlatformMisc::RequestExitWithStatus(false, 1);
            return false;
        }

        bool Tick(float)
        {
            if (!World.IsValid()) return false;
            UWorld* Level = World.Get();
            APlayerController* PC = Level->GetFirstPlayerController();
            APawn* Car = PC ? PC->GetPawn() : nullptr;
            if (!Car || !Car->FindComponentByClass<UB74PresentationComponent>())
                return Fail(TEXT("Expected the Nor-Cal buggy"));
            ++Frame;
            auto Input = [PC](const TCHAR* Key) { PC->ConsoleCommand(Key, true); };
            const double Now = FPlatformTime::Seconds();
            if (Frame == 120)
            {
                const FIntPoint Size = Level->GetGameViewport()->Viewport->GetSizeXY();
                UE_LOG(LogTemp, Display, TEXT("B74 PROFILE viewport %dx%d"), Size.X, Size.Y);
                if (Size != FIntPoint(2560, 1440)) return Fail(TEXT("Wrong viewport size"));
            }
            // Inspect before accelerating. Holding S would engage reverse on
            // the original test map as well as brake on the newer layout.
            if (Frame == 120 || Frame == 520) Input(TEXT("Input.+key I"));
            if (Frame == 123 || Frame == 523) Input(TEXT("Input.-key I"));
            if (Frame > 530 && Frame <= 1300)
            {
                const bool Press = Car->GetVelocity().Size() < 75;
                if (Press != Throttle) Input(Press ? TEXT("Input.+key W") : TEXT("Input.-key W"));
                Throttle = Press;
            }
            if (Frame == 920) Input(TEXT("Input.+key Tab"));
            if (Frame == 923) Input(TEXT("Input.-key Tab"));
            const int Start = Frame >= 1000 ? 1000 : Frame >= 600 ? 600 : 200;
            const bool Inspect = Start == 200;
            if (Frame == Start)
            {
                if (Inspect != UGameplayStatics::IsGamePaused(Level) ||
                    ((Start == 1000) != (PC->GetViewTarget() == Car)))
                    return Fail(TEXT("Unexpected view or pause state"));
                Origin = Car->GetActorLocation();
                Intervals.Reset();
            }
            if (Frame > Start && Frame <= Start+300)
                Intervals.Add((Now-LastFrame)*1000.);
            LastFrame = Now;
            if (Frame == Start+300)
            {
                double Sum = 0;
                for (double Interval : Intervals) Sum += Interval;
                Intervals.Sort();
                double Distance = (Car->GetActorLocation()-Origin).Size();
                if (!Inspect && Distance < 30.) return Fail(TEXT("Buggy did not advance"));
                UE_LOG(LogTemp, Display, TEXT("B74 PROFILE %s 300 frames, %.1f cm, %.1f fps, median %.2f ms, p95 %.2f ms"),
                       Inspect ? TEXT("Inspection") : Start == 1000 ? TEXT("Chase") : TEXT("Stand"),
                       Distance, 300000./Sum, Intervals[149], Intervals[284]);
                if (Start == 1000)
                {
                    UE_LOG(LogTemp, Display, TEXT("B74 PROFILE COMPLETE"));
                    Input(TEXT("quit"));
                    return false;
                }
            }
            return true;
        }
    };

    FAutoConsoleCommandWithWorld BuggyBenchmark(TEXT("ClubCircuit.B74.Profile"),
        TEXT("Standalone -game only. Drive, change views, report wall times, and exit."),
        FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
        {
            if (!World || GIsEditor || !FParse::Param(FCommandLine::Get(), TEXT("B74StandaloneTest"))) return;
            FBuggyProfile Test;
            Test.World = World;
            FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
                [Test = MoveTemp(Test)](float Delta) mutable { return Test.Tick(Delta); }));
        }));
}
#endif
