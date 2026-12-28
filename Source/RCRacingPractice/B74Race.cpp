// Standalone editor target only. Scripts/optimize_racing.py owns one session
// under Saved/Racing. Never install a trial as the player's setup or layout.
#if WITH_EDITOR
#include "B74Board.h"
#include "BuggyDrive.h"
#include "CarpetEditor.h"
#include "CarpetWallRide.h"
#include "Components/LineBatchComponent.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "DriverStand.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "JumpGeometry.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/StrongObjectPtr.h"

namespace B74Race
{
using FArray = TArray<TSharedPtr<FJsonValue>>;

TSharedPtr<FJsonValue> Point(FVector2D P)
{
    return MakeShared<FJsonValueArray>(FArray{
        MakeShared<FJsonValueNumber>(P.X), MakeShared<FJsonValueNumber>(P.Y)});
}

FArray Points(const TArray<FVector2D>& Path)
{
    FArray Array;
    for (auto P : Path) Array.Add(Point(P));
    return Array;
}

bool Publish(const FString& Path, const TSharedRef<FJsonObject>& Object)
{
    FString Text;
    auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
    const FString Temp = Path + TEXT(".part");
    return FJsonSerializer::Serialize(Object, Writer) &&
        FFileHelper::SaveStringToFile(Text, *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) &&
        IFileManager::Get().Move(*Path, *Temp);
}

void Describe(FJsonObject& Result, const B74::Setup& Setup, const B74::Reading& Reading)
{
    auto Board = MakeShared<FJsonObject>();
    for (const auto& Pair : B74Snapshot(Setup)) Board->SetStringField(Pair.Key, Pair.Value);
    Result.SetObjectField(TEXT("board"), Board);
    auto Corners = MakeShared<FJsonObject>();
    const TCHAR* Names[] = {TEXT("FL"), TEXT("FR"), TEXT("RL"), TEXT("RR")};
    for (int32 I=0; I<4; ++I)
    {
        auto Corner = MakeShared<FJsonObject>();
        Corner->SetNumberField(TEXT("height"), Reading.height[I]);
        Corner->SetNumberField(TEXT("camber"), Reading.camber[I]);
        Corner->SetNumberField(TEXT("toe"), Reading.Toe(I));
        Corner->SetNumberField(TEXT("load"), Reading.load[I]);
        const auto& Wheel = Reading.pose.Wheel(I);
        Corner->SetNumberField(TEXT("center_x_mm"), Wheel.center.x);
        Corner->SetNumberField(TEXT("center_y_mm"), Wheel.center.y);
        Corner->SetNumberField(TEXT("roll_center_mm"), B74::Reaction(I,Setup.suspension,Wheel).centerHeight);
        Corners->SetObjectField(Names[I], Corner);
    }
    Result.SetObjectField(TEXT("readings"), Corners);
}

bool Adjust(B74::Setup& Setup, const FJsonObject& Changes, B74::Reading& Reading)
{
    // Wind selects the study class. Only allow the board's real adjustments.
    // Never tune the motor constants, friction, mass or battery voltage.
    static const TSet<FString> Allowed = {
        TEXT("Wind T"), TEXT("Brake EPA %"), TEXT("Throttle EPA %"),
        TEXT("Left EPA %"), TEXT("Right EPA %"),
        TEXT("Max brake %"), TEXT("Drag brake %"), TEXT("Punch %"), TEXT("Response ms"),
        TEXT("Boost °"), TEXT("Turbo °"), TEXT("ESC model"), TEXT("ESC reference"),
        TEXT("Front sidewall glue"), TEXT("Rear sidewall glue"), TEXT("Center drive"), TEXT("Turns from locked"),
        TEXT("Front insert"), TEXT("Rear insert"), TEXT("Rear tread"),
        TEXT("Pinion T"), TEXT("Offset mm"), TEXT("Front shock Oil wt"), TEXT("Rear shock Oil wt"),
        TEXT("Front diff oil"), TEXT("Rear diff oil"), TEXT("Front bar mm"), TEXT("Rear bar mm"),
        TEXT("Front shock Tower hole"), TEXT("Rear shock Tower hole"),
        TEXT("Front shock Arm (1=A)"), TEXT("Rear shock Arm (1=A)")
    };
    int32 Applied = 0;
    for (const auto& Field : B74Fields(Setup))
    {
        FString Value;
        if (!Changes.TryGetStringField(Field.Key, Value)) continue;
        if (Field.Key==TEXT("Wind T") && Value!=TEXT("17.5") && Value!=TEXT("13.5")) return false;
        if ((Field.Key==TEXT("Boost °") || Field.Key==TEXT("Turbo °")) && Value!=TEXT("0")) return false;
        if (Field.Key==TEXT("ESC model") && Value!=TEXT("Hobbywing XeRun XR10 Pro G3X Stock Spec")) return false;
        if (Field.Key==TEXT("ESC reference") && Value!=TEXT("HWA30112620")) return false;
        if (Field.Key==TEXT("Center drive") && Value!=TEXT("Decoupled") && Value!=TEXT("Slipper")) return false;
        // Use the same bounded, per-corner geometry controls as F3. This includes
        // the A/B and C/D inserts, axle inserts, wheel hexes and link hardware.
        const bool Geometry = Field.Corner>=0 &&
            (Field.Panel==EB74Panel::FrontGeometry || Field.Panel==EB74Panel::RearGeometry);
        if ((!Geometry && !Allowed.Contains(Field.Key)) || !Field.Available(Setup) || !Field.Assign(Value))
            return false;
        if (Geometry && Field.Key.EndsWith(TEXT(" Hex mm")))
        {
            const double Width=Setup.suspension.geometry.wheel[Field.Corner].hex;
            if (Width<4.5 || Width>7. || !FMath::IsNearlyEqual(Width*2.,FMath::RoundToDouble(Width*2.)))
                return false;
        }
        ++Applied;
    }
    // Stock class. Require explicit zero timing even on controls and replays.
    if (Setup.power.esc.boost!=0. || Setup.power.esc.turbo!=0.) return false;
    // This study is specific to Nor-Cal. A negative diameter is the board's
    // unspecified value, which uses its fitted reference bar. Zero removes it.
    if (!Setup.tires[0].glued || Setup.tires[1].glued || Setup.suspension.geometry.hardware[0].bar==0.)
        return false;
    // The board moves real collars and turnbuckles. These are relative
    // adjustments on both sides. Each move starts from the last settled pose.
    if (!B74::Settle(Setup,Reading)) return false;
    for (const auto Field : {B74::Field::Height, B74::Field::Camber})
        for (int32 Axle=0; Axle<2; ++Axle)
        {
            FString Key = Axle ? TEXT("Rear") : TEXT("Front");
            Key += Field==B74::Field::Height ? TEXT(" height delta mm") : TEXT(" camber delta deg");
            FString Value;
            if (!Changes.TryGetStringField(Key, Value)) continue;
            double Delta;
            const auto Before = Reading;
            if (!Value.IsNumeric() || !LexTryParseString(Delta,*Value) ||
                !B74::Adjust(Setup,Reading,Axle,0,Field,Delta,true)) return false;
            for (int32 I=2*Axle; I<2*Axle+2; ++I)
            {
                const double Change = Field==B74::Field::Height ? Reading.height[I]-Before.height[I] :
                    Reading.camber[I]-Before.camber[I];
                if (!FMath::IsNearlyEqual(Change,Delta,.002)) return false;
            }
            ++Applied;
        }
    return Applied == Changes.Values.Num();
}

// Export the same format as the F3 board, and prove that loading the serialized
// bytes reproduces all fitted values before offering them as a result.
bool Export(const FString& Path, const B74::Setup& Setup, const FChassisNotesSource& Source)
{
    auto* Save = UB74BoardSave::FromSetup(Setup, Source);
    TArray<uint8> Bytes;
    if (!Save || !UGameplayStatics::SaveGameToMemory(Save, Bytes)) return false;
    auto* Loaded = Cast<UB74BoardSave>(UGameplayStatics::LoadGameFromMemory(Bytes));
    B74::Setup Restored;
    return Loaded && Loaded->Restore(Restored) &&
        B74Snapshot(Restored).OrderIndependentCompareEqual(B74Snapshot(Setup)) &&
        FFileHelper::SaveArrayToFile(Bytes, *Path);
}

// The reference path is a loop sampled in driving order. Search locally to
// keep the target on the correct side of a divider at a tight switchback.
struct FDriver
{
    TArray<FVector> Line; // X, Y, desired horizontal speed, in cm and cm/s
    TArray<FVector> Air; // Ramp lip XY and the minimum desired pitch in degrees
    int32 Index = 0;
    double SteeringScale = 1;
    double PitchFloor = -12.;
    bool bInFlight = false;
    // Optional input-only flight diagnostic. Never scored as a lap.
    int32 ProbeJump = INDEX_NONE;
    FVector2D ProbeLip;
    Flysky::Command ProbeInput{};
    double ProbeTime = -1.;
    bool bProbeActive = false;

    bool Read(const FJsonObject& Request, const FCarpetLayout& Layout)
    {
        Index = 0;
        Line.Reset();
        Air.Reset();
        PitchFloor = -12.;
        bInFlight = false;
        const FArray* Rows = nullptr;
        ProbeJump = INDEX_NONE;
        ProbeTime = -1.;
        bProbeActive = false;
        if (Request.HasField(TEXT("air_probe")))
        {
            double Steering, Trigger;
            if (!Request.TryGetNumberField(TEXT("air_probe"), ProbeJump) || !Layout.Jumps.IsValidIndex(ProbeJump) ||
                !Request.TryGetNumberField(TEXT("probe_steering"), Steering) || !FMath::IsFinite(Steering) ||
                !Request.TryGetNumberField(TEXT("probe_trigger"), Trigger) || !FMath::IsFinite(Trigger) ||
                FMath::Abs(Steering)>1. || FMath::Abs(Trigger)>1.) return false;
            ProbeLip = Layout.Jumps[ProbeJump].Position;
            ProbeInput = {float(Steering), float(FMath::Max(Trigger,0.)), float(FMath::Max(-Trigger,0.))};
        }
        if (Request.HasField(TEXT("air_pitch_deg")))
        {
            if (!Request.TryGetArrayField(TEXT("air_pitch_deg"), Rows) || Rows->Num()!=Layout.Jumps.Num())
                return false;
            for (int32 I=0; I<Rows->Num(); ++I)
            {
                double Low;
                if (!(*Rows)[I]->TryGetNumber(Low) || !FMath::IsFinite(Low) || Low < -24. || Low > 3.)
                    return false;
                Air.Emplace(Layout.Jumps[I].Position, Low);
            }
        }
        if (!Request.TryGetArrayField(TEXT("line"), Rows) || Rows->Num()<100 || Rows->Num()>3000) return false;
        for (const auto& Row : *Rows)
        {
            const FArray* Values = nullptr;
            FVector Knot;
            if (!Row->TryGetArray(Values) || Values->Num()!=3 || !(*Values)[0]->TryGetNumber(Knot.X) ||
                !(*Values)[1]->TryGetNumber(Knot.Y) || !(*Values)[2]->TryGetNumber(Knot.Z) ||
                Knot.ContainsNaN() || Knot.Z<=0 || Knot.Z>1800) return false;
            Line.Add(Knot);
        }
        return true;
    }

    double Progress() const { return FMath::Clamp(double(Index)/Line.Num(), 0., 1.); }

    Flysky::Command Follow(const FJumpStep& Step, double Speed)
    {
        const FVector2D Position(Step.Position);
        const int32 Count = Line.Num();
        auto At = [&](int32 I) { return Line[(I+Count)%Count]; };
        int32 Nearest = Index;
        double Distance = MAX_dbl;
        for (int32 I=FMath::Max(0,Index-3); I<=Index+8; ++I)
        {
            const double D = (FVector2D(At(I))-Position).SizeSquared();
            if (D < Distance) { Distance=D; Nearest=I; }
        }
        Index = Nearest;
        // Pure pursuit as in the flat hairpin and chicane driving checks.
        // Aim farther ahead at speed. Curvature is measured in inverse cm.
        const double Lookahead = FMath::Clamp(56. + Speed*.115, 66., 155.);
        FVector2D Delta = FVector2D(At(Index+2))-Position;
        for (int32 I=3; I<30 && Delta.Size()<Lookahead; ++I)
            Delta = FVector2D(At(Index+I))-Position;
        const double Side = Delta.GetRotated(-Step.Yaw).Y;
        const double Curvature = 2*Side / FMath::Max(1., Delta.SizeSquared());
        const double Inside = FMath::Atan2(28.3*Curvature, 1.-11.715*FMath::Abs(Curvature));
        const double Steer = SteeringScale * FMath::RadiansToDegrees(Inside) / 28.;
        const double Target = At(Index+1).Z;
        double Demand = .07 + (Target-Speed) / 115.;
        if (!Step.Contacts)
        {
            if (!bInFlight && !Air.IsEmpty())
            {
                // Lock the cue at takeoff so passing another jump in flight
                // cannot change the target. Other crests keep the default.
                PitchFloor = -12.;
                double Best = 130.*130.;
                for (const FVector& Lip : Air)
                {
                    const double D = (FVector2D(Lip)-Position).SizeSquared();
                    if (D<Best) { Best=D; PitchFloor=Lip.Z; }
                }
            }
            // A trigger correction changes wheel momentum in the B74 model.
            // Let the car rotate naturally within a small nose-down band.
            const double Prediction = Step.Pitch + .09*Step.PitchRate;
            Demand = Prediction < PitchFloor ? FMath::Min(.55, (PitchFloor-Prediction)*.03) :
                Prediction > 4 ? -FMath::Min(.45, (Prediction-4.)*.025) : 0.;
        }
        if (ProbeJump!=INDEX_NONE && !Step.Contacts && !bInFlight &&
            ProbeTime<0. && FVector2D::DistSquared(Position,ProbeLip)<130.*130.)
        {
            ProbeTime = Step.Time;
            bProbeActive = true;
        }
        bInFlight = !Step.Contacts;
        if (bProbeActive && bInFlight) return ProbeInput;
        return {float(FMath::Clamp(Steer,-1.,1.)), float(FMath::Clamp(Demand,0.,1.)),
            float(FMath::Clamp(-Demand,0.,1.))};
    }
};
}

struct FB74RaceTrials
{
    TWeakObjectPtr<UWorld> World;
    TWeakObjectPtr<ACarpetEditor> Editor;
    TWeakObjectPtr<UBuggyDrive> Drive;
    TStrongObjectPtr<UPracticeRun> Run;
    FPracticeClock Clock;
    B74::Setup Saved;
    FChassisNotesSource Source;
    B74Race::FDriver Driver;
    TArray<CarpetRail::FShape> Obstacles;
    TArray<CarpetRail::FRectangle> InsideRails;
    TArray<TPair<int32,FJumpFootprint>> Landings;
    FString Folder, Trace;
    TSharedPtr<FJsonObject> Result;
    int32 Frames = 0, Warmup = 0, Furthest = 0;
    bool bPractice = false, bDriving = false;
    double Origin = -1., LastAdvance = 0., IdleSince = 0.;

    bool Fail(const FString& Reason)
    {
        UE_LOG(LogTemp, Error, TEXT("B74 RACE FAILED %s"), *Reason);
        auto Error = MakeShared<FJsonObject>();
        Error->SetStringField(TEXT("error"), Reason);
        B74Race::Publish(Folder/TEXT("error.json"), Error);
        FPlatformMisc::RequestExitWithStatus(false, 1);
        return false;
    }

    bool Initialize(ACarpetEditor& Tool)
    {
        using namespace B74Race;
        auto* Board = Cast<UB74BoardSave>(UGameplayStatics::LoadGameFromSlot(TEXT("B74Board"),0));
        B74::Reading Reading;
        if (!Board || !Board->Restore(Saved) || !B74::Settle(Saved, Reading))
            return Fail(TEXT("Could not restore and settle saved B74Board.sav. Save the setup in F3 first."));
        Source = Board->Source;
        Editor = &Tool;
        Tool.LoadNorCalCCW();
        const auto& Layout = Tool.Current();
        auto Floor = [&Layout](double X, double Y) { return FVector2D(X,Y)*CmPerFoot-Layout.Room*.5; };
        if (!Tool.PlaceTimingLoop(Floor(46,4),false) ||
            Tool.PlaceSectorLine(Floor(12.2,24))<0 || Tool.PlaceSectorLine(Floor(41.2,37.14))<0 ||
            Tool.PlaceSectorLine(Floor(73,29))<0 || Tool.PlaceSectorLine(Floor(49.8,20.8))<0 ||
            !Tool.CanDrive() || Layout.Jumps.Num()!=6)
            return Fail(TEXT("Fresh Nor-Cal CCW preset or timing gates are not driveable."));

        auto Track = MakeShared<FJsonObject>();
        Describe(*Track, Saved, Reading);
        Track->SetStringField(TEXT("revision"), Board->Revision.ToString());
        Track->SetStringField(TEXT("layout"), Layout.Name);
        Track->SetField(TEXT("start"), Point(Layout.Sketch.Start));
        Track->SetField(TEXT("room"), Point(Layout.Room));
        Track->SetNumberField(TEXT("bank_width"), Layout.bNorCalWallRides ? Layout.Lane : 0.);
        Track->SetArrayField(TEXT("center"), Points(Tool.Samples().Paths[0].Points));
        FArray Rails, Dots, Gates, Jumps;
        for (const auto& Barrier : Layout.Barriers)
        {
            Obstacles.Emplace(Barrier);
            if (Barrier.IsDot()) Dots.Add(Point(Barrier.Position));
            else Rails.Add(MakeShared<FJsonValueArray>(Points(Barrier.Points())));
        }
        Layout.AnyInsideRail([&](FVector2D A, FVector2D B) {
            InsideRails.Add(CarpetRail::Segment(A,B));
            Rails.Add(MakeShared<FJsonValueArray>(Points({A,B})));
            return false;
        });
        auto Stripe = [&Gates](const FTimingLine& Gate) {
            Gates.Add(MakeShared<FJsonValueArray>(Points({Gate.Line.Left, Gate.Line.Right})));
        };
        Stripe(*Tool.TimingLoop);
        for (const auto& Gate : Tool.TimingLoop->Sectors) Stripe(Gate);
        for (const auto& Jump : Layout.Jumps)
        {
            auto Entry = MakeShared<FJsonObject>();
            const bool Double = Jump.Type==ECarpetJumpType::Double;
            Entry->SetStringField(TEXT("type"), Double ? TEXT("double") :
                Jump.Type==ECarpetJumpType::DropOff ? TEXT("drop") : TEXT("tabletop"));
            Entry->SetField(TEXT("position"), Point(Jump.Position));
            Entry->SetNumberField(TEXT("yaw"), Jump.Yaw);
            Entry->SetNumberField(TEXT("gap"), Double ? Jump.Profile.Gap : 0.);
            if (Double)
            {
                Entry->SetNumberField(TEXT("lip"), Jump.Profile.LipDegrees);
                Entry->SetNumberField(TEXT("height"), Jump.Profile.TakeoffHeight);
                Entry->SetNumberField(TEXT("landing"), Jump.Profile.LandingHeight);
            }
            FArray Areas;
            const FJumpGeometry Geometry(Jump);
            if (Double)
            {
                if (!Geometry.Surfaces.IsValidIndex(1)) return Fail(TEXT("Missing double landing surface."));
                Landings.Emplace(Jumps.Num(), Geometry.Surfaces[1].Area);
            }
            for (const auto& Area : Geometry.Footprints)
                Areas.Add(MakeShared<FJsonValueArray>(Points(Area.Outline())));
            Entry->SetArrayField(TEXT("areas"), MoveTemp(Areas));
            Jumps.Add(MakeShared<FJsonValueObject>(Entry));
        }
        Track->SetArrayField(TEXT("rails"), MoveTemp(Rails));
        Track->SetArrayField(TEXT("dots"), MoveTemp(Dots));
        Track->SetArrayField(TEXT("jumps"), MoveTemp(Jumps));
        Track->SetArrayField(TEXT("gates"), MoveTemp(Gates));
        IdleSince = FPlatformTime::Seconds();
        UE_LOG(LogTemp, Display, TEXT("B74 RACE READY %s %s"), *Layout.Name, *Board->Revision.ToString());
        return Publish(Folder/TEXT("track.json"), Track) || Fail(TEXT("Cannot publish course."));
    }

    bool Finish(const FString& Reason)
    {
        const bool Valid = Reason.IsEmpty() && Driver.ProbeJump==INDEX_NONE;
        Result->SetBoolField(TEXT("valid"), Valid);
        Result->SetStringField(TEXT("reason"), Reason);
        Result->SetNumberField(TEXT("progress"), Valid ? 1. : Driver.Progress());
        Result->SetNumberField(TEXT("fraction"), double(Driver.Index%Driver.Line.Num())/Driver.Line.Num());
        if (Valid)
        {
            auto Record = [](FJsonObject& Data, const FPracticeLap& Lap)
            {
                Data.SetNumberField(TEXT("seconds"), Lap.Duration);
                Data.SetNumberField(TEXT("start_time"), Lap.Start);
                B74Race::FArray Splits;
                for (double S : Lap.SectorTimes) Splits.Add(MakeShared<FJsonValueNumber>(S));
                Data.SetArrayField(TEXT("sectors"), MoveTemp(Splits));
            };
            Record(*Result, Run->Laps.Last());
            if (Run->Laps.Num()==2)
            {
                auto First = MakeShared<FJsonObject>();
                Record(*First, Run->Laps[0]);
                Result->SetObjectField(TEXT("warmup"), First);
            }
            if (!B74Race::Export(Folder/TEXT("trial.sav"), Drive->AppliedSetup(), Source))
                return Fail(TEXT("Exported board did not round-trip."));
        }
        if (Drive.IsValid())
        {
            Editor->Player->UnPossess();
            Editor->Buggy->Destroy();
            Editor->Buggy = nullptr;
            Drive.Reset();
        }
        Run.Reset();
        if (!FFileHelper::SaveStringToFile(Trace, *(Folder/TEXT("trace.csv")),
                FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) ||
            !B74Race::Publish(Folder/TEXT("result.json"), Result.ToSharedRef()))
            return Fail(TEXT("Cannot write trial results."));
        Result.Reset();
        IdleSince = FPlatformTime::Seconds();
        return true;
    }

    bool Practice(const FJsonObject& Request)
    {
        // A visual reference only. The regular timed drive keeps the human
        // controls. Owning the line on the stand removes it on End Run.
        const B74Race::FArray* Rows = nullptr;
        if (!Request.TryGetArrayField(TEXT("guide"), Rows) || Rows->Num()<100 || Rows->Num()>30000)
            return Fail(TEXT("Missing measured line."));
        TArray<FBatchedLine> Lines;
        FVector Last = FVector::ZeroVector;
        bool bBrake = false;
        for (int32 I=0; I<Rows->Num(); ++I)
        {
            const B74Race::FArray* Values = nullptr;
            FVector P;
            bool bNextBrake;
            if (!(*Rows)[I]->TryGetArray(Values) || Values->Num()!=4 ||
                !(*Values)[0]->TryGetNumber(P.X) || !(*Values)[1]->TryGetNumber(P.Y) ||
                !(*Values)[2]->TryGetNumber(P.Z) || !(*Values)[3]->TryGetBool(bNextBrake) || P.ContainsNaN())
                return Fail(TEXT("Invalid measured line."));
            P.Z += 1.; // Just above the carpet, following the measured jump arc.
            if (I)
            {
                const FLinearColor Color = bBrake ? FLinearColor(1.f,.13f,.015f) : FLinearColor(.01f,.9f,1.f);
                Lines.Emplace(Last,P,Color,-1.f,2.2f,SDPG_World);
            }
            Last = P;
            bBrake = bNextBrake;
        }
        if (!Editor->Drive()) return Fail(TEXT("Cannot start the guided drive."));
        auto* Controls = Editor->Buggy->FindComponentByClass<UBuggyDrive>();
        if (!Controls || !B74Snapshot(Controls->AppliedSetup()).OrderIndependentCompareEqual(B74Snapshot(Saved)))
            return Fail(TEXT("Guided drive did not load the selected board."));
        auto* Overlay = NewObject<ULineBatchComponent>(Editor->Stand.Get());
        Overlay->RegisterComponent();
        Overlay->DrawLines(Lines);
        Overlay->SetComponentTickEnabled(false);
        bDriving = true;
        auto Ready = MakeShared<FJsonObject>();
        Ready->SetNumberField(TEXT("segments"), Overlay->BatchedLines.Num());
        UE_LOG(LogTemp, Display, TEXT("B74 GUIDED DRIVE %d segments"), Lines.Num());
        return B74Race::Publish(Folder/TEXT("result.json"), Ready) || Fail(TEXT("Cannot confirm drive."));
    }

    bool Begin()
    {
        const FString File = Folder/TEXT("request.json");
        if (!FPaths::FileExists(File))
        {
            if (FPlatformTime::Seconds()-IdleSince>180.) return Fail(TEXT("Timed out waiting for script."));
            FPlatformProcess::Sleep(.005f);
            return true;
        }
        FString Text;
        TSharedPtr<FJsonObject> Request;
        if (!FFileHelper::LoadFileToString(Text, *File) || !IFileManager::Get().Delete(*File) ||
            !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Request) || !Request)
            return Fail(TEXT("Could not read trial request."));
        if (bPractice) return Practice(*Request);
        const TSharedPtr<FJsonObject>* Changes = nullptr;
        int32 Id, Variant;
        if (!Request->TryGetNumberField(TEXT("id"), Id) || !Request->TryGetObjectField(TEXT("setup"), Changes) ||
            !Request->TryGetNumberField(TEXT("variant"), Variant) || Variant<0 || Variant>8 ||
            !Request->TryGetNumberField(TEXT("warmup"), Warmup) || Warmup<0 || Warmup>1 ||
            !Driver.Read(*Request, Editor->Current()))
            return Fail(TEXT("Invalid trial request or line."));

        Trace = TEXT("time_s,x_cm,y_cm,z_cm,speed_m_s,steering,throttle,brake,pitch_deg,roll_deg,contacts,fl_deg,fr_deg,yaw_deg,target_m_s,esc_throttle,esc_brake,front_bar_n,rear_bar_n,fl_load_n,fr_load_n,rl_load_n,rr_load_n,lateral_g,slope_deg,fl_rad_s,fr_rad_s,rl_rad_s,rr_rad_s,front_extent_cm,back_extent_cm,left_extent_cm,right_extent_cm,landing_mask\n");
        Result = MakeShared<FJsonObject>();
        Result->SetNumberField(TEXT("id"), Id);
        Result->SetNumberField(TEXT("variant"), Variant);
        B74::Setup Setup = Saved;
        B74::Reading Reading;
        if (!B74Race::Adjust(Setup, **Changes, Reading)) return Finish(TEXT("Board setting or mechanical fit rejected"));

        // Always start a fresh Chaos vehicle. Matched validation variants perturb
        // only the driver and initial pose, never the grip, layout or clock.
        const double Sign = Variant%2 ? 1. : -1.;
        const double Bias = Variant ? Sign * (1.+((Variant-1)/2)%4) : 0.;
        auto Pose = Editor->Current().Sketch;
        Pose.Start.Y += Bias*1.5;
        Pose.Yaw += Bias*.25;
        Driver.SteeringScale = 1. + Bias*.008;
        if (!Editor->SpawnBuggy(Pose)) return Fail(TEXT("B74 spawn failed."));
        Result->SetField(TEXT("spawn"), B74Race::Point(FVector2D(Editor->Buggy->GetActorLocation())));
        Result->SetNumberField(TEXT("spawn_yaw"), Editor->Buggy->GetActorRotation().Yaw);
        Result->SetNumberField(TEXT("steering_scale"), Driver.SteeringScale);
        Editor->Player->Possess(Editor->Buggy);
        Drive = Editor->Buggy->FindComponentByClass<UBuggyDrive>();
        if (!Drive.IsValid() || !Drive->PrepareTrial(Setup)) return Fail(TEXT("Trial controls unavailable."));
        const auto Fitted = Drive->AppliedSetup();
        if (!B74Snapshot(Fitted).OrderIndependentCompareEqual(B74Snapshot(Setup)))
            return Fail(TEXT("Spawned setup differs from requested setup."));
        B74Race::Describe(*Result, Fitted, Reading);
        Clock.Start(*Editor->TimingLoop, Editor->Samples());
        Run.Reset(NewObject<UPracticeRun>());
        Run->Begin(Editor->Current(), Drive->StartTiming());
        Origin = -1.;
        LastAdvance = 0.;
        Frames = Furthest = 0;
        return true;
    }

    bool Blocked(const FJumpStep& Step) const
    {
        // Use the editor's full plan-view tire envelope. Also reject airborne
        // overhangs, rail brushes and clipping a low marker, even on a valid lap.
        auto Body = CarpetRail::Buggy(Editor->Current().Sketch);
        Body.Center = FVector2D(Step.Position);
        Body.Forward = FVector2D(1.,0.).GetRotated(Step.Yaw);
        const auto Bounds = Body.Bounds();
        const auto Half = Editor->Current().Room*.5;
        if (Bounds.Max.X>=Half.X || Bounds.Max.Y>=Half.Y || Bounds.Min.Y<=-Half.Y)
            return true;
        if (Bounds.Min.X<=-Half.X)
        {
            // The rounded left bank is a legal alternate line. Keep every
            // corner inside the lip, including at entry and return.
            for (int32 X : {-1,1})
                for (int32 Y : {-1,1})
                {
                    const auto P = Body.Center + Body.Forward*(X*Body.Half.X) + Body.Side()*(Y*Body.Half.Y);
                    if (P.X < -Half.X && !CarpetWallRide::Contains(P,Half,Editor->Current().Lane)) return true;
                }
        }
        for (const auto& Shape : Obstacles)
            if (Shape.Bounds.Intersect(Bounds) && Shape.Hits(Body)) return true;
        for (const auto& Box : InsideRails) if (Body.Intersects(Box)) return true;
        return false;
    }

    // Four bits per jump in track order, with the same wheel order as Contacts.
    // The six-jump preset fits in 24 bits. Use the actual impact positions
    // against the fitted landing, even when several wheels touch at once.
    int32 LandingMask(const FJumpStep& Step) const
    {
        int32 Mask = 0;
        for (const auto& Landing : Landings)
            for (int32 Wheel=0; Wheel<4; ++Wheel)
                if ((Step.Contacts & (1 << Wheel)) && Landing.Value.Contains(Step.WheelImpacts[Wheel]))
                    Mask |= 1 << (4*Landing.Key + Wheel);
        return Mask;
    }

    bool Advance()
    {
        if (!Drive.IsValid() || !IsValid(Editor->Buggy)) return Fail(TEXT("Lost the trial pawn."));
        auto Samples = Drive->TakeTimingSamples();
        const auto Steps = Drive->ConsumeJumpSteps();
        if (Samples.Num()!=Steps.Num()) return Fail(TEXT("Physics and clock samples differ."));
        if (++Frames>18000) return Fail(TEXT("No usable physics progress."));
        const FPracticeCourse Course{Editor->Current(),Editor->Samples()};
        for (int32 I=0; I<Samples.Num(); ++I)
        {
            auto& Sample = Samples[I];
            const auto& S = Steps[I];
            if (Origin<0.) Origin = Sample.Time;
            Sample.Time -= Origin;
            if (!Sample.Position.Equals(FVector2D(S.Position),.001))
                return Fail(TEXT("Misaligned timing and telemetry samples."));
            if (S.LoadN.Num()!=4 || S.Omega.Num()!=4) return Fail(TEXT("Missing B74 wheel data."));
            Trace.Appendf(TEXT("%.9f,%.4f,%.4f,%.4f,%.5f,%.5f,%.5f,%.5f,%.4f,%.4f,%d,%.4f,%.4f,%.4f,%.4f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.4f,%.6f,%.6f,%.6f,%.6f,%.5f,%.5f,%.5f,%.5f,%d\n"),
                Sample.Time,S.Position.X,S.Position.Y,S.Position.Z,Sample.Speed*.01,S.Steering,S.TriggerThrottle,S.TriggerBrake,
                S.Pitch,S.Roll,S.Contacts,S.LeftDegrees,S.RightDegrees,S.Yaw,
                Driver.Line[(Driver.Index+Driver.Line.Num()+1)%Driver.Line.Num()].Z*.01,S.Throttle,S.Brake,
                S.FrontBar.AppliedN,S.RearBar.AppliedN,S.LoadN[0],S.LoadN[1],S.LoadN[2],S.LoadN[3],
                S.LateralG,S.MaxSurfaceSlopeDegrees,S.Omega[0],S.Omega[1],S.Omega[2],S.Omega[3],
                S.FrontExtent,S.BackExtent,S.LeftExtent,S.RightExtent,LandingMask(S));
            // Check both physics substeps. A brief touch ends this one-shot
            // diagnostic even when the next driver update sees a bounce.
            if (S.Contacts) Driver.bProbeActive = false;
            if (Driver.ProbeTime>=0. && S.Time-Driver.ProbeTime>.80)
                return Finish(TEXT("Air control diagnostic"));
            if (S.Position.ContainsNaN() || !FMath::IsFinite(Sample.Speed)) return Finish(TEXT("Invalid physics"));
            if (FMath::Abs(S.Roll)>75. || FMath::Abs(S.Pitch)>75.) return Finish(TEXT("Rollover"));
            if (Blocked(S)) return Finish(TEXT("Barrier clearance"));
            if (!S.bSuspensionFitted && Sample.Time>.4) return Finish(TEXT("Suspension fit failed"));
            Clock.Step(Sample, Course, *Run);
            if (Clock.SessionStart>=0. && Clock.LapStart<0.) return Finish(TEXT("Course interrupted"));
            if (!Run->Laps.IsEmpty())
            {
                const auto& Lap = Run->Laps.Last();
                if (!Lap.bValid) return Finish(Lap.Reason);
                if (Run->Laps.Num()>Warmup)
                {
                    if (!Lap.HasValidTimes(Run->SectorCount)) return Fail(TEXT("Invalid lap sector totals."));
                    return Finish(FString());
                }
            }
        }
        if (Steps.IsEmpty() || Clock.LastTime<.5) return true;
        Drive->TrialInput = Driver.Follow(Steps.Last(), Samples.Last().Speed);
        if (Driver.Index > Furthest)
        {
            LastAdvance = Clock.LastTime;
            Furthest = Driver.Index;
        }
        if (Clock.LastTime - LastAdvance > 1.8) return Finish(TEXT("Stalled or off line"));
        if (Clock.LastTime > 75.*(1+Warmup)) return Finish(TEXT("Timeout"));
        return true;
    }

    bool Tick(float)
    {
        if (!World.IsValid()) return false;
        if (FPaths::FileExists(Folder/TEXT("stop")))
        {
            UE_LOG(LogTemp, Display, TEXT("B74 RACE COMPLETE"));
            FPlatformMisc::RequestExit(false);
            return false;
        }
        if (!Editor.IsValid())
        {
            auto* Tool = Cast<ACarpetEditor>(UGameplayStatics::GetActorOfClass(World.Get(),ACarpetEditor::StaticClass()));
            if (Tool && Tool->Player) return Initialize(*Tool);
            return ++Frames<600 || Fail(TEXT("Expected the carpet editor game mode."));
        }
        return bDriving || (Result ? Advance() : Begin());
    }
};

static FAutoConsoleCommandWithWorld B74RunTrialCommand(TEXT("ClubCircuit.B74.Trials"),
    TEXT("Run isolated B74.2 lap trials for Scripts/optimize_racing.py."),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        FString Session;
        FGuid Guid;
        const TCHAR* Cmd = FCommandLine::Get();
        if (!World || GIsEditor || FParse::Param(Cmd,TEXT("CarpetTest")) ||
            !FParse::Value(Cmd,TEXT("RaceSession="),Session) || !FGuid::ParseExact(Session,EGuidFormats::Digits,Guid))
            return;
        const bool Practice = FParse::Param(Cmd,TEXT("B74PracticeLine"));
        if (Practice)
        {
            if (!FPaths::ProjectUserDir().EndsWith(TEXT("/") + Session + TEXT("/"))) return;
        }
        else if (!FParse::Param(Cmd,TEXT("B74StandaloneTest")) || !FParse::Param(Cmd,TEXT("B74Race"))) return;
        auto Trials = MakeShared<FB74RaceTrials>();
        Trials->World = World;
        Trials->bPractice = Practice;
        Trials->Folder = Practice ? FPaths::ProjectSavedDir() : FPaths::ProjectSavedDir()/TEXT("Racing")/Session;
        FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
            [Trials](float Delta) { return Trials->Tick(Delta); }));
    }));
#endif
