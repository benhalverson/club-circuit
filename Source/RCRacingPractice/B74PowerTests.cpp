#include "B74Board.h"
#include "B74Comparison.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FB74MotorTest,"ClubCircuit.Carpet.Motor",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FB74MotorTest::RunTest(const FString& Parameters)
{
    B74::Setup Setup;
    auto Fields=B74Fields(Setup);
    const auto* Wind=Fields.FindByPredicate([](const FB74Field& Field){return Field.Key==TEXT("Wind T");});
    if (!TestTrue(TEXT("Board exposes the saved motor winding"),Wind!=nullptr)) return false;
    TestTrue(TEXT("Bare input is displayed in T and serialized as a number"),
        Wind->Assign(TEXT("13.5")) && Wind->Value()==TEXT("13.5T") && Wind->SerializedValue()==TEXT("13.5") &&
        Setup.power.motor.wind==13.5);
    const auto First=DescribeB74Setup(Setup,TEXT("B74.2"));
    TestTrue(TEXT("The motor label omits an unknown model"),First.Contains(TEXT(" / Motor Team Powers 13.5T / ")));
    Setup.power.motor.model="Actinium";
    TestTrue(TEXT("A named product includes the current winding"),
        DescribeB74Setup(Setup,TEXT("B74.2")).Contains(TEXT(" / Motor Team Powers Actinium 13.5T / ")));
    TestTrue(TEXT("Pasted T suffix is accepted once"),
        Wind->Assign(TEXT(" 21.5T ")) && Wind->Value()==TEXT("21.5T") && Setup.power.motor.wind==21.5);
    const auto Next=DescribeB74Setup(Setup,TEXT("B74.2"));
    TestTrue(TEXT("An edit replaces the suffix immediately and leaves the earlier run alone"),
        Next.Contains(TEXT(" / Motor Team Powers Actinium 21.5T / ")) && !Next.Contains(TEXT("13.5T")) &&
        First.Contains(TEXT("13.5T")));
    for (const auto* Bad:{TEXT("13.5TT"),TEXT("13.5V"),TEXT("4.5T"),TEXT("36T"),TEXT("T"),TEXT("NaN")})
        TestTrue(TEXT("Invalid edits keep the previous value"),!Wind->Assign(Bad) && Setup.power.motor.wind==21.5);
    auto* Saved=UB74BoardSave::FromSetup(Setup,{});
    if (!TestTrue(TEXT("Save the numeric winding without a display suffix"),
        Saved && Saved->Power.FindRef(TEXT("Wind T"))==TEXT("21.5"))) return false;
    Saved->Power.Add(TEXT("Motor model"),TEXT("Team Powers Actinium 13.5T"));
    B74::Setup Restored;
    TestTrue(TEXT("A legacy product label cannot overwrite the winding that was driven"),
        Saved->Restore(Restored) && Restored.power.motor.model=="Actinium" &&
        Restored.power.motor.wind==21.5 && B74Motor::Label(Restored.power.motor)==TEXT("Team Powers Actinium 21.5T"));
    Saved->Power.Add(TEXT("Motor model"),TEXT("Team Powers 13.5T"));
    Saved->Power.Add(TEXT("Wind T"),TEXT("17.5"));
    TestTrue(TEXT("A legacy manufacturer-only label does not duplicate the brand"),
        Saved->Restore(Restored) && B74Motor::Label(Restored.power.motor)==TEXT("Team Powers 17.5T"));
    auto* Pass=NewObject<UB74Comparison>();
    Pass->Previous.Metrics.Init(1.,B74::MetricCount);
    Pass->Previous.State=B74::Complete;
    Pass->Previous.Settings=B74Snapshot(Restored);
    Pass->Previous.Settings.Add(TEXT("Motor model"),TEXT("Team Powers 13.5T"));
    Pass->Previous.Settings.Add(TEXT("Wind T"),TEXT("17.50T"));
    Pass->Current=Pass->Previous;
    Restored.power.motor.wind=13.5;
    Pass->Current.Settings=B74Snapshot(Restored);
    Pass->LastCorner=Pass->Previous;
    Pass->Corner=Pass->Current;
    Pass->LastCorner.Drive.Init(1.,B74::DriveStats::Count);
    Pass->Corner.Drive=Pass->LastCorner.Drive;
    TestTrue(TEXT("Straight and corner reports use each recorded winding, even with stale label text"),
        Pass->Report().Contains(TEXT("Winding | 17.5T | 13.5T |")) &&
        Pass->Notes().Contains(TEXT("Team Powers 17.5T → Team Powers 13.5T")) &&
        !Pass->Notes().Contains(TEXT("Multiple")) &&
        Pass->DriveReport().Contains(TEXT("Team Powers 17.5T / Team Powers 13.5T")) &&
        Pass->Previous.Settings.FindRef(TEXT("Motor model"))==TEXT("Team Powers 13.5T"));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FB74SaveTest,"ClubCircuit.Carpet.Powertrain",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FB74SaveTest::RunTest(const FString& Parameters)
{
    for (int Version=1;Version<=UB74BoardSave::CurrentVersion;++Version)
    {
        auto* Save=NewObject<UB74BoardSave>();
        Save->Version=Version;
        Save->Revision=FGuid::NewGuid();
        Save->Left=91;
        Save->Right=87;
        Save->Inner=true;
        B74::Setup Stock;
        for (auto A:Stock.suspension.corner)
        {
            Save->Collars.Add(.25);
            Save->Links.Add(A.length+.1);
        }
        if (Version>1)
        {
            Save->Spacers={1,2};
            Save->Holes={2,1};
        }
        if (Version>=3)
        {
            Stock.tires[0]={B74::Tread::FuzzFront,true,B74::TirePart::Supplied,B74::TirePart::Flex,false,true};
            Stock.tires[1]={B74::Tread::MiniDart,false,B74::TirePart::ClosedCell,B74::TirePart::Schumacher,true,false};
            Stock.power.gear.pinion=26;
            Stock.power.weights[0]={5,1.00000000000001};
            Stock.power.weights[1]={5,13.00000000000001};
            auto& F=Stock.suspension.shocks[0];
            auto& R=Stock.suspension.shocks[1];
            F.maker=R.maker="Core RC";
            F.spring="Orange"; R.spring="Black";
            F.piston="#91933"; R.piston="#91934";
            F.cupName=R.cupName="Schumacher Cougar Laydown";
            Stock.drivetrain.axle[0].oil=12.5;
            Stock.drivetrain.axle[1].oil=200;
            Stock.suspension.geometry.wheel[3].toe=1.25;
            Stock.suspension.geometry.wheel[0].reverseOuter=true;
            Stock.suspension.geometry.wheel[0].rackSpace=0;
            Stock.suspension.geometry.wheel[1].rackSpace=1;
            Stock.suspension.geometry.wheel[2].outerSpace=0;
            Stock.suspension.geometry.hardware[1].arm="#92298";
            Stock.suspension.geometry.hardware[0].armDrop=.5;
            Stock.suspension.geometry.hardware[1].towerLift=.5;
            Stock.suspension.geometry.wheel[2].linkSpace=1;
            Save->CapturePower(Stock);
            for (const auto& Field:B74Fields(Stock))
                if (Field.Since()>Version) Save->Power.Remove(Field.Key);
            Save->Power.Add(TEXT("Radio reference"),TEXT("NB4 / carpet"));
        }
        TArray<uint8> Bytes;
        TestTrue(TEXT("Serialize board"),UGameplayStatics::SaveGameToMemory(Save,Bytes));
        auto* Loaded=Cast<UB74BoardSave>(UGameplayStatics::LoadGameFromMemory(Bytes));
        B74::Setup S;
        if (!TestTrue(TEXT("Migrate board"),Loaded && Loaded->Restore(S))) return false;
        TestTrue(TEXT("Retain fitted dimensions and migrate earlier geometry"),
            S.suspension.geometry.hardware[0].armDrop==(Version>=8?.5:0) &&
            S.suspension.geometry.hardware[1].towerLift==(Version>=8?.5:0) &&
            S.suspension.geometry.wheel[2].linkSpace==(Version>=8?1:2));
        TestTrue(TEXT("Distinguish bare mounts from v7 factory stacks"),
            S.suspension.geometry.wheel[0].rackSpace==(Version>=8?0:3) &&
            S.suspension.geometry.wheel[1].rackSpace==(Version>=7?1:3) &&
            S.suspension.geometry.wheel[2].outerSpace==(Version>=8?0:2));
        TestTrue(TEXT("Geometry migration"),S.suspension.geometry.wheel[3].toe==(Version>=7?1.25:0) &&
            S.suspension.geometry.wheel[0].reverseOuter==(Version>=7) &&
            S.suspension.geometry.hardware[1].arm==(Version>=7?"#92298":"Kit"));
        TestTrue(TEXT("Retain steering"),S.leftEPA==91 && S.rightEPA==87 && S.innerHole);
        TestTrue(TEXT("Retain links and collars"),S.suspension.corner[0].length==Save->Links[0] &&
            S.suspension.corner[3].collar==.25);
        TestTrue(TEXT("Retain ball studs"),S.suspension.front[0].hole==(Version==1?0:2) &&
            S.suspension.front[1].washers==(Version==1?0:2));
        TestTrue(TEXT("Nor-Cal defaults"),S.power.gear.pinion==(Version>=3?26:25) &&
            S.power.motor.timing==30 && S.power.battery.offset==0 && S.power.esc.brake==-1);
        if (Version>=3) TestTrue(TEXT("External reference"),S.power.radio.reference=="NB4 / carpet");
        if (Version>=3)
            TestTrue(TEXT("Touching tiles round trip exactly"),S.power.weights[0].x==Stock.power.weights[0].x &&
                S.power.weights[1].x==Stock.power.weights[1].x);
        if (Version>=5)
        {
            const auto& Front=S.suspension.shocks[0];
            const auto& Rear=S.suspension.shocks[1];
            TestTrue(TEXT("Levin front and rear packages"),Front.spring=="Orange" && Rear.spring=="Black" &&
                Front.piston=="#91933" && Rear.piston=="#91934" && Front.diameter==1.7 && Rear.diameter==1.8 &&
                Front.oil==37.5 && Rear.oil==32.5 && Front.external==6 && Rear.external==4 &&
                Front.stroke==23.5 && Rear.stroke==28 && Front.eyelet==2 && Rear.eyelet==0 &&
                Front.cupName=="Schumacher Cougar Laydown" && Rear.cupName==Front.cupName);
        }
        auto Snapshot=B74Snapshot(S);
        TestEqual(TEXT("K front"),Snapshot.FindRef(TEXT("Front diff oil")),FString(Version>=6?TEXT("12.5K"):TEXT("?")));
        TestEqual(TEXT("K rear"),Snapshot.FindRef(TEXT("Rear diff oil")),FString(Version>=6?TEXT("200K"):TEXT("?")));
        TestEqual(TEXT("No center fluid on decoupled car"),Snapshot.FindRef(TEXT("Center diff oil")),FString(TEXT("N/A")));
        if (Version<4)
            TestTrue(TEXT("Legacy tire defaults"),S.tires[0].tread==B74::Tread::PinSwag &&
                S.tires[1].tread==B74::Tread::Mezzo && !S.tires[0].glued);
        else
        {
            TestTrue(TEXT("Independent tire assemblies"),S.tires[0].tread==B74::Tread::FuzzFront &&
                S.tires[0].firm && S.tires[0].wheel==B74::TirePart::Flex && S.tires[0].glued &&
                S.tires[1].tread==B74::Tread::MiniDart && S.tires[1].insert==B74::TirePart::ClosedCell &&
                S.tires[1].wheel==B74::TirePart::Schumacher && S.tires[1].scrubbed &&
                !S.tires[1].glued && S.tires[0].insert==B74::TirePart::Supplied);
            S.tires[0].glued=false;
            TestEqual(TEXT("Frozen tire preparation"),Snapshot.FindRef(TEXT("Front sidewall glue")),FString(TEXT("On")));
            Loaded->Power.Add(TEXT("Front insert"),TEXT("Open cell"));
            Loaded->Power.Add(TEXT("Front wheel"),TEXT("Mono 3353W"));
            Loaded->Power.Add(TEXT("Rear wheel"),TEXT("Mono 3348W"));
            TestTrue(TEXT("Early v4 default hardware keeps the rest of the setup"),Loaded->Restore(S) &&
                S.tires[0].wheel==B74::TirePart::Supplied && S.tires[0].insert==B74::TirePart::Supplied &&
                S.tires[1].wheel==B74::TirePart::Supplied && S.tires[1].insert==B74::TirePart::ClosedCell &&
                S.power.gear.pinion==26);
            Loaded->Power.Add(TEXT("Rear tread"),Snapshot.FindRef(TEXT("Front tread")));
            TestFalse(TEXT("Reject a front tire on rear axle"),Loaded->Restore(S));
            Loaded->Power.Remove(TEXT("Rear tread"));
            TestFalse(TEXT("Reject incomplete tire assembly"),Loaded->Restore(S));
        }
        S.power.gear.pinion=24;
        TestEqual(TEXT("Run values independent of later edits"),Snapshot.FindRef(TEXT("Pinion T")),
            FString(Version>=3?TEXT("26"):TEXT("25")));
    }
    auto* Comparison=NewObject<UB74Comparison>();
    auto& First=Comparison->Previous;
    auto& Second=Comparison->Current;
    First.State=B74::Complete;
    First.Settings=B74Snapshot({});
    First.Metrics.Init(1,B74::MetricCount);
    Second=First;
    B74::Setup Factory;
    auto V7=First.Settings;
    for (const auto& F:B74Fields(Factory)) if (F.Since()==8) V7.Remove(F.Key);
    V7.Add(TEXT("FL Rack stack mm"),TEXT("0"));
    V7.Add(TEXT("RR Outer stack mm"),TEXT("0"));
    TestTrue(TEXT("Default new dimensions in complete v7 comparisons only"),
        B74ComparisonFields(V7).OrderIndependentCompareEqual(First.Settings) &&
        !V7.Contains(TEXT("RL Link mount mm")) && V7.FindRef(TEXT("FL Rack stack mm"))==TEXT("0"));
    V7.Remove(TEXT("FL Hex mm"));
    TestTrue(TEXT("Keep incomplete v7 reports unchanged"),B74ComparisonFields(V7).OrderIndependentCompareEqual(V7));
    for (auto F:B74Fields(Factory))
        if (F.Group()==EB74Group::Shocks || F.Group()==EB74Group::Geometry) First.Settings.Remove(F.Key);
    const auto LegacyFields=First.Settings;
    const auto Comparable=B74ComparisonFields(First.Settings);
    TestTrue(TEXT("Geometry comparison keeps the original snapshot and stud keys"),
        !First.Settings.Contains(TEXT("Steering rack")) && Comparable.Contains(TEXT("FL hole")) &&
        !Comparable.Contains(TEXT("FL Row 0 = top")) && Comparable.Contains(TEXT("Steering rack")));
    auto Partial=LegacyFields;
    Partial.Add(TEXT("RL Toe trim °"),TEXT("1"));
    TestTrue(TEXT("Keep partially recorded geometry"),B74ComparisonFields(Partial).OrderIndependentCompareEqual(Partial));
    Comparison->LastCorner=First;
    Comparison->Corner=Second;
    Comparison->LastCorner.Drive.Init(1.,B74::DriveStats::Count);
    Comparison->Corner.Drive.Init(1.,B74::DriveStats::Count);
    TestFalse(TEXT("Legacy corner has no spurious geometry delta"),Comparison->DriveReport().Contains(TEXT("Steering rack")));
    Comparison->Corner.Settings.Add(TEXT("Front bar mm"),TEXT("0"));
    TestTrue(TEXT("Legacy corner reports changed bar"),Comparison->DriveReport().Contains(TEXT("Front bar mm")));
    Second.Settings.Add(TEXT("FL Hex mm"),TEXT("7"));
    TestTrue(TEXT("Only changed geometry differs from legacy pass"),Comparison->Notes().Contains(TEXT("FL Hex mm")) &&
        !Comparison->Notes().Contains(TEXT("Multiple")));
    Second.Settings.Add(TEXT("FL Hex mm"),TEXT("5"));
    for (const auto& Field:B74TireFields(Factory)) First.Settings.Remove(Field.Key);
    TestTrue(TEXT("Legacy stock pass keeps stock tires"),Comparison->Notes().Contains(TEXT("Same setup")));
    Second.Settings.Add(TEXT("Front sidewall glue"),TEXT("On"));
    TestTrue(TEXT("Legacy tire change"),Comparison->Notes().Contains(TEXT("Off → On")) &&
        !Comparison->Notes().Contains(TEXT("Multiple")));
    Second.Settings.Add(TEXT("Front sidewall glue"),TEXT("Off"));
    First=Second;
    First.Settings.Add(TEXT("Front wheel"),TEXT("Mono 3353W"));
    First.Settings.Add(TEXT("Rear wheel"),TEXT("Mono 3348W"));
    First.Settings.Add(TEXT("Rear insert"),TEXT("Open cell"));
    First.Settings.Add(TEXT("Front insert"),TEXT("Open cell"));
    TestTrue(TEXT("Early v4 pass matches current stock"),Comparison->Notes().Contains(TEXT("Same setup")));
    First=Second;
    Second.Settings.Add(TEXT("Pinion T"),TEXT("26"));
    TestTrue(TEXT("Legacy controller"),Comparison->Report().Contains(TEXT("Unknown")));
    Second.Settings.Add(TEXT("Tile 1 mm"),TEXT("-40"));
    TestFalse(TEXT("Removed tile ignored"),Comparison->Notes().Contains(TEXT("Tile 1")));
    TestFalse(TEXT("Pinion only"),Comparison->Notes().Contains(TEXT("Multiple")));
    Second=First;
    Second.Settings.Add(TEXT("Tile 1 mm"),TEXT("-40"));
    Second.Settings.Add(TEXT("Tile 1 g"),TEXT("5"));
    TestTrue(TEXT("New tile"),Comparison->Notes().Contains(TEXT("5 g pack -40 mm")));
    TestFalse(TEXT("Single addition"),Comparison->Notes().Contains(TEXT("Multiple")));
    Swap(First,Second);
    TestFalse(TEXT("Single removal"),Comparison->Notes().Contains(TEXT("Multiple")));
    First=Second;
    First.Controller=TEXT("Xbox");
    Second.Controller=TEXT("Flysky");
    Second.ControllerChanged=true;
    Second.Settings.Add(TEXT("Mechanical °"),TEXT("30.4"));
    TestTrue(TEXT("Timing precision"),Comparison->Report().Contains(TEXT("30 | 30.4 | +0.4")));
    TestTrue(TEXT("Different sources"),Comparison->Notes().Contains(TEXT("Different launch controllers")));
    TestTrue(TEXT("Changed in pass"),Comparison->Notes().Contains(TEXT("controller changed during pass")));
    Second.Settings.Add(TEXT("Pinion T"),TEXT("26"));
    Second.Settings.Add(TEXT("Max brake %"),TEXT("60"));
    Second.Metrics[B74::Grip]=.7;
    Second.Metrics[B74::Entry]=2;
    Second.State=B74::Interrupted;
    Second.Drive.Init(1.,B74::DriveStats::Count);
    const int32 BoundRows=Comparison->Rows().Num();
    Second.Drive.Reset();
    TestEqual(TEXT("Removing drive telemetry preserves bound row indices"),Comparison->Rows().Num(),BoundRows);
    auto Warnings=Comparison->Notes();
    for (auto Word:{TEXT("Pinion"),TEXT("Max brake"),TEXT("Grip"),TEXT("Entry speed"),TEXT("Multiple"),TEXT("Interrupted")})
        TestTrue(Word,Warnings.Contains(Word));
    return true;
}
#endif
