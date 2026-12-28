#include "ChassisNotes.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "B74Board.h"
#include "ChassisNotesClient.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChassisNotesPageTest, "ClubCircuit.Carpet.ChassisNotes.Browser",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FChassisNotesPageTest::RunTest(const FString& Parameters)
{
    using namespace ChassisNotes;
    TestTrue(TEXT("Sign-in page"), TrustedPage(Origin() + TEXT("/sign-in?returnTo=%2Fsign-in")));
    TestTrue(TEXT("After passkey login"), TrustedPage(Origin() + TEXT("/sign-in")));
    for (const FString& Url : {Origin() + TEXT(".example.com/sign-in"), Origin() + TEXT("@other.example/garage"),
        Origin() + TEXT("/sign-in/other"), Origin() + TEXT("/sign-in?returnTo=%2Fgarage"), Origin() + TEXT("/garage"),
        FString(Origin() == Local ? Production : Local) + TEXT("/sign-in"), FString(TEXT("about:blank"))})
        TestFalse(TEXT("Reject unexpected destinations"), TrustedPage(Url));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChassisNotesIdTest, "ClubCircuit.Carpet.ChassisNotes.Identifiers",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FChassisNotesIdTest::RunTest(const FString& Parameters)
{
    using namespace ChassisNotes;
    TestTrue(TEXT("Car and setup IDs"), ValidId(TEXT("B74_2-stock")));
    TestFalse(TEXT("Empty ID"), ValidId(TEXT("")));
    TestFalse(TEXT("ID cannot change the path"), ValidId(TEXT("car/setup")));
    TestFalse(TEXT("Non-ASCII ID"), ValidId(TEXT("café")));
    FString EmbeddedNull(TEXT("car"));
    EmbeddedNull[1] = 0;
    TestFalse(TEXT("Check the entire ID"), ValidId(EmbeddedNull));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChassisNotesImportTest, "ClubCircuit.Carpet.ChassisNotes.Setup",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FChassisNotesImportTest::RunTest(const FString& Parameters)
{
    using namespace ChassisNotes;
    TArray<FCar> Cars;
    TestTrue(TEXT("Owned cars"), ParseCars(TEXT(R"({"cars":[{"id":"b7420000-0000-4000-8000-000000000001",
        "name":"Race buggy","make":"Team Associated","model":"RC10B74.2","scale":"1:10","vehicleType":"buggy",
        "powerType":"electric","archivedAt":null},{"id":"old","name":"Other","archivedAt":"2026-01-01"}]})"), Cars));
    if (!TestEqual(TEXT("Active car only"), Cars.Num(), 1)) return false;
    const auto Car = Cars[0];
    TestFalse(TEXT("Bad identifier"), ParseCars(TEXT(R"({"cars":[{"name":"buggy","id":"../x"}]})"), Cars));
    FCatalog Catalog;
    TestTrue(TEXT("No current setup"), ParseCatalog(TEXT(R"({"currentSetupVersion":0,"currentSetupId":null,"setups":[]})"),
        Car.Id, Catalog) && Catalog.CurrentId.IsEmpty() && Catalog.Setups.IsEmpty());
    const auto Defaults = Review(Car, Catalog.Current(), TEXT(R"({"setup":null})"));
    TestTrue(TEXT("A null current setup offers stock without inventing a source"), Defaults.CanApply() &&
        Defaults.IsStockOnly() && !Defaults.Source.IsSet() && Defaults.Imported.IsEmpty());
    TestFalse(TEXT("A missing saved setup is not a stock selection"),
        Review(Car, Catalog.Saved(TEXT("missing")), TEXT(R"({"setup":null})")).CanApply());
    TestFalse(TEXT("A malformed current response is not a stock selection"),
        Review(Car, Catalog.Current(), TEXT("{}")).CanApply());

    FString Body;
    if (!TestTrue(TEXT("Read serialized ChassisNotes response"),
        FFileHelper::LoadFileToString(Body, *(FPaths::ProjectDir() / TEXT("Tests/chassisnotes-current.json"))))) return false;
    const FString Alternate = TEXT(R"({"setup":{"id":"other","carId":"b7420000-0000-4000-8000-000000000001",
        "name":"Other","version":2,"current":false,"sections":{"shocks":{"rearOil":"40 wt"}}}})");
    const FString List = TEXT(R"({"currentSetupId":"b7420000-0000-4000-8000-000000000013","currentSetupVersion":42,"setups":[
        {"id":"b7420000-0000-4000-8000-000000000013","carId":"b7420000-0000-4000-8000-000000000001",
         "name":"Friday carpet","version":7,"current":true},
        {"id":"other","carId":"b7420000-0000-4000-8000-000000000001","name":"Other","version":2,"current":false}]})");
    if (!TestTrue(TEXT("Current and alternate choices"), ParseCatalog(List, Car.Id, Catalog) && Catalog.Setups.Num() == 2))
        return false;
    const auto Current = Catalog.Current();
    auto Result = Review(Car, Current, Body);
    if (!TestTrue(TEXT("Settle representative import · ") + Result.Problem, Result.CanApply())) return false;
    const auto& Source = Result.Source;
    TestTrue(TEXT("Setup and selection versions are independent"), Source.Version == 7 && Source.CurrentSetupVersion == 42);
    TestTrue(TEXT("Car, setup and context"), Source.CarId == Car.Id && Source.SetupId == Catalog.CurrentId &&
        Source.CarName == TEXT("Race buggy") && Source.SetupName == TEXT("Friday carpet") &&
        Source.Track == TEXT("Nor-Cal Hobbies") && Source.Surface == TEXT("Carpet") &&
        Source.Link == TEXT("https://example.com/setup/13"));
    TestTrue(TEXT("Source snapshot and notes retained"), Source.Snapshot == Body && Body.Contains(TEXT("rawValues")) &&
        Body.Contains(TEXT("unmappedValues")) && Body.Contains(TEXT("pdfPage")) && Result.Notes == TEXT("Check rear grip after two laps."));
    auto& S = Result.Working;
    B74::Reading Readings;
    TestTrue(TEXT("Four tires supported"), B74::Settle(S, Readings));
    for (int I = 0; I < 4; ++I)
    {
        TestTrue(TEXT("cm to mm and both camber targets"), FMath::Abs(Readings.height[I] - 12) < .005 &&
            FMath::Abs(Readings.camber[I] - (I < 2 ? -1 : -2)) < .005);
        if (I < 2)
        {
            TestTrue(TEXT("Zero toe"), FMath::Abs(Readings.Toe(I)) < .005);
            const auto& Wheel = S.suspension.geometry.wheel[I];
            TestTrue(TEXT("Inner column, middle row, outer spacer, no inferred washers"),
                S.suspension.front[I].hole == 1 && S.suspension.front[I].washers == 0 && Wheel.inner == 1 &&
                Wheel.outerSpace == 2 && Wheel.rackSpace == B74::Alignment::RackStack && Wheel.plateSpace == 0);
        }
        else TestTrue(TEXT("Rear mount distinct from stud"), S.suspension.geometry.wheel[I].linkSpace == 0 &&
            S.suspension.geometry.wheel[I].outerSpace == 2);
    }
    TestTrue(TEXT("Gear oils in K and zero turns"), S.drivetrain.axle[0].oil == 30 &&
        S.drivetrain.axle[1].oil == 10 && S.drivetrain.turns == 0 && S.power.gear.pinion == 26);
    TestTrue(TEXT("Zero settings and capacity conversion"), S.power.motor.timing == 0 && S.power.esc.drag == 0 &&
        S.power.battery.capacity == 5200 && S.power.battery.grams == 200 && S.suspension.geometry.hardware[1].bar == 0);
    TestTrue(TEXT("Axle-specific tires"), S.tires[0].tread == B74::Tread::FuzzFront &&
        S.tires[1].tread == B74::Tread::MiniDart && S.tires[0].insert == B74::TirePart::ClosedCell &&
        S.tires[1].wheel == B74::TirePart::Mono3348);
    TestTrue(TEXT("No assumed shock cSt/wt conversion"), S.suspension.shocks[0].oil == 35 &&
        S.suspension.shocks[1].oil == 32.5 && S.suspension.shocks[0].spring == "Blue" &&
        S.suspension.shocks[1].spring == "Green");
    const FString Warnings = FString::Join(Result.Warnings, TEXT("\n"));
    TestTrue(TEXT("Review uncertain, unsupported and ambiguous entries"), Warnings.Contains(TEXT("450 cSt")) &&
        Warnings.Contains(TEXT("steeringLinkSpacers")) && Warnings.Contains(TEXT("spacers")) &&
        Warnings.Contains(TEXT("unspecified")) && Warnings.Contains(TEXT("wheelbase")) && !Result.Stock.IsEmpty());

    S.power.gear.pinion = 24;
    const auto OriginalSetup = Original(Source);
    TestTrue(TEXT("Edits independent of exact source"), OriginalSetup.CanApply() && Source.Snapshot == Body &&
        OriginalSetup.Working.power.gear.pinion == 26);
    Result = Review(Car, Catalog.Saved(TEXT("other")), Alternate);
    TestTrue(TEXT("Alternate resets every omitted setting to stock"), Result.CanApply() && Result.Source.Version == 2 &&
        S.power.gear.pinion == 25 && S.power.esc.drag == -1 && S.suspension.front[0].hole == 0 &&
        S.suspension.geometry.wheel[2].linkSpace == 2 && S.tires[1].tread == B74::Tread::Mezzo &&
        S.suspension.shocks[1].oil == 40 && S.drivetrain.axle[0].oil == -1);
    TestFalse(TEXT("Mismatched setup"), Review(Car, Catalog.Saved(TEXT("wrong")), Alternate).CanApply());
    TestFalse(TEXT("Changed current selection"), Review(Car, Current, Alternate.Replace(TEXT("false"), TEXT("true"))).CanApply());
    TestFalse(TEXT("Current endpoint must return current"), Review(Car, Current, Body.Replace(TEXT("true"), TEXT("false"))).CanApply());
    FCatalog NoSelection;
    TestTrue(TEXT("Saved setups without a current choice"),
        ParseCatalog(TEXT(R"({"currentSetupVersion":1,"currentSetupId":null,"setups":[
            {"id":"other","carId":"b7420000-0000-4000-8000-000000000001","name":"Other","version":2}]})"),
            Car.Id, NoSelection) && NoSelection.CurrentId.IsEmpty() && NoSelection.Setups.Num() == 1 &&
        Review(Car, NoSelection.Saved(NoSelection.Setups[0].Id), Alternate).CanApply());
    auto OtherCar = Car;
    OtherCar.Id = TEXT("different");
    TestFalse(TEXT("Mismatched car"), Review(OtherCar, Current, Body).CanApply());
    OtherCar = Car;
    OtherCar.Model = TEXT("B74.20");
    TestFalse(TEXT("Incompatible model"), Review(OtherCar, Current, Body).CanApply());
    OtherCar = Car;
    OtherCar.Scale = TEXT("1:100");
    TestFalse(TEXT("Incompatible scale"), Review(OtherCar, Current, Body).CanApply());
    TestFalse(TEXT("Conflicting chassis"), Review(Car, Current, Body.Replace(TEXT("\"vehicle\": {"),
        TEXT("\"vehicle\": {\"chassis\":\"B74.2\",\"model\":\"B7\","))).CanApply());
    TestFalse(TEXT("Incompatible drive"), Review(Car, Current, Body.Replace(TEXT("4WD"), TEXT("2WD"))).CanApply());
    TestFalse(TEXT("Impossible ride"), Review(Car, Current, Body.Replace(TEXT("1.2 cm"), TEXT("5 cm"))).CanApply());
    TestFalse(TEXT("Missing sections"), Review(Car, Current, Body.Replace(TEXT("sections"), TEXT("missing"))).CanApply());

    auto CarpetBuggy = Car;
    CarpetBuggy.Model = TEXT("B74.2ce");
    Result = Review(CarpetBuggy, Current, Body);
    TestTrue(TEXT("B74.2ce accepts an existing compatible setup"), Result.CanApply() && !Result.IsStockOnly());
    Result.Working.power.gear.pinion = 29;
    Result = ReviewStock(CarpetBuggy);
    TestTrue(TEXT("An empty garage entry starts fresh with every stock board setting"),
        Result.CanApply() && Result.IsStockOnly() && Result.Source.Snapshot.IsEmpty() &&
        Result.Source.SetupId.IsEmpty() && Result.Imported.IsEmpty() && !Result.Stock.IsEmpty() &&
        B74Snapshot(Result.Working).OrderIndependentCompareEqual(B74Snapshot(B74::Setup{})));
    const auto StockValues = FString::Join(Result.Stock, TEXT("\n"));
    TestTrue(TEXT("Show the settled stock readings on both sides"), StockValues.Contains(TEXT("Front ride height mm")) &&
        StockValues.Contains(TEXT("Rear toe ° (+ in)")) && StockValues.Contains(TEXT("settled L")) &&
        StockValues.Contains(TEXT("/  R")) && !StockValues.Contains(TEXT("No target")));
    TestFalse(TEXT("A blank review cannot be applied"), FReview{}.CanApply());
    CarpetBuggy.VehicleType = TEXT("2WD buggy");
    TestFalse(TEXT("Stock fallback still requires a compatible 4WD car"), ReviewStock(CarpetBuggy).CanApply());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChassisNotesMountTest, "ClubCircuit.Carpet.ChassisNotes.Mounts",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FChassisNotesMountTest::RunTest(const FString& Parameters)
{
    using namespace ChassisNotes;
    const FCar Car{TEXT("buggy"), TEXT("Indoor"), TEXT("B74.2")};
    const FString Body = TEXT(R"({"setup":{"id":"stock","carId":"buggy","version":1,"current":true,"name":"Indoor",
        "sections":{"frontSuspension":{"steeringPlateSpacer":"1 mm","steeringRackSpacer":0,"outerCamberLinkSpacer":0,
            "innerCamberLinkSpacer":"1.0 mm","innerCamberLinkPosition":"outside top"},
        "rearSuspension":{"outerCamberLinkSpacer":"1 mm","linkMountSpacer":"0.3 cm","innerCamberLinkSpacer":0},
        "drivetrain":{"centerDifferentialOil":"10k","diffOil":"7K"},
        "tires":{"front":"JConcepts Fuzz Bite","rear":"Schumacher Mini Dart","insert":"unknown"},
        "electronics":{"motor":"13.5T","escResponse":"0.05 s"}}}})");
    const auto Import = Review(Car, {FSelection::ERoute::Current, TEXT("stock"), 3}, Body);
    if (!TestTrue(TEXT("Separate mounts settle · ") + Import.Problem, Import.CanApply())) return false;
    const auto& S = Import.Working;
    for (int Side : {0, 1})
    {
        const auto& Front = S.suspension.geometry.wheel[Side];
        const auto& Rear = S.suspension.geometry.wheel[Side + 2];
        TestTrue(TEXT("Bare front rack and stud, independent plate and inner mount"),
            Front.rackSpace == 0 && Front.plateSpace == 1 && Front.outerSpace == 0 &&
            Front.inner == 2 && S.suspension.front[Side].washers == 1);
        TestTrue(TEXT("Rear bracket, inner and outer stud are distinct"),
            Rear.linkSpace == 3 && Rear.innerSpace == 0 && Rear.outerSpace == 1);
    }
    TestTrue(TEXT("Center oil selects a gear diff, unlocated fluid stays unassigned"),
        S.drivetrain.CenterDiff() && S.drivetrain.center.oil == 10 && S.drivetrain.axle[0].oil == -1 &&
        S.drivetrain.axle[1].oil == -1);
    TestTrue(TEXT("Manufacturer tire names and electronics units"), S.tires[0].tread == B74::Tread::FuzzFront &&
        S.tires[1].tread == B74::Tread::MiniDart && S.power.motor.wind == 13.5 && S.power.esc.response == 50);
    const auto LeftOut = FString::Join(Import.Warnings, TEXT("\n"));
    TestTrue(TEXT("Unspecified axle needs review"), LeftOut.Contains(TEXT("diffOil")) && LeftOut.Contains(TEXT("tires.insert")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChassisNotesMotorTest, "ClubCircuit.Carpet.ChassisNotes.Motor",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FChassisNotesMotorTest::RunTest(const FString& Parameters)
{
    using namespace ChassisNotes;
    const auto Import = [](const FString& Sections, const FString& Metadata = {}) {
        return Review({TEXT("buggy"), TEXT("Indoor"), TEXT("B74.2")}, {FSelection::ERoute::Saved, TEXT("s"), 2},
            FString(TEXT(R"({"setup":{"id":"s","carId":"buggy","version":1,"current":false,"name":"Test","sections":)")) +
            Sections + Metadata + TEXT("}}"));
    };
    const auto ImportMotor = [&](const FString& Label) {
        return Import(FString(TEXT("{\"electronics\":{\"motor\":\"")) + Label + TEXT("\"}}"));
    };
    const auto Combined = ImportMotor(TEXT("Team Powers 13.5T"));
    const auto& Power = Combined.Working.power;
    TestTrue(TEXT("A combined label supplies the winding without becoming the model"),
        Combined.CanApply() && Combined.Warnings.IsEmpty() && Power.motor.make == "Team Powers" &&
        Power.motor.model == B74::Motor{}.model && Power.motor.wind == 13.5);
    const auto Output = B74::Powertrain{}.Step(Power, .01, 1, 0, true, 0);
    TestTrue(TEXT("The reviewed motor drives the 13.5T curve"),
        FMath::IsNearlyEqual(Output.rpmLimit, 24629.62963, .00001) &&
        FMath::IsNearlyEqual(Output.peakTorque, .233333333, .000001));
    const auto Conflict = Import(TEXT(R"({"drivetrain":{"motor":"Team Powers Actinium 13.5T"},
        "electronics":{"motorTurns":21.5}})"));
    const auto Warning = FString::Join(Conflict.Warnings, TEXT("\n"));
    TestTrue(TEXT("Review flags a conflicting suffix and keeps the explicit winding"),
        Conflict.CanApply() && Conflict.Working.power.motor.wind == 21.5 &&
        Conflict.Working.power.motor.model == "Actinium" && Warning.Contains(TEXT("13.5T")) &&
        Warning.Contains(TEXT("21.5T")));
    const auto Agree = Import(TEXT(R"({"electronics":{"motor":"Team Powers 13.5T","motorWind":"13.50 T"}})"));
    TestTrue(TEXT("A matching explicit value and suffix agree"),
        Agree.CanApply() && Agree.Working.power.motor.wind == 13.5 && Agree.Warnings.IsEmpty());
    for (const FString Part : {TEXT("TP-13.5T"), TEXT("TP/13.5T"), TEXT("540")})
    {
        const auto Product = ImportMotor(Part);
        TestTrue(TEXT("Keep the part ID ") + Part,
            Product.CanApply() && Product.Working.power.motor.model == TCHAR_TO_UTF8(*Part) &&
            Product.Working.power.motor.wind == B74::Motor{}.wind);
    }
    const auto Named = Import(TEXT(R"({"electronics":{"motorMake":"Hobbywing","motorModel":"Hobbywing V10 G4 13.5 t"},
        "drivetrain":{"motor":"13.5T"}})"));
    TestTrue(TEXT("Keep the manufacturer, model digits and one matching winding"),
        Named.CanApply() && Named.Warnings.IsEmpty() && Named.Working.power.motor.model == "V10 G4" &&
        B74Motor::Label(Named.Working.power.motor) == TEXT("Hobbywing V10 G4 13.5T"));
    const auto Separate = Import(TEXT(R"({"drivetrain":{"motor":"13.5T"},
        "electronics":{"motorModel":"Team Powers Actinium 21.5T"}})"));
    TestTrue(TEXT("A standalone winding takes precedence over a conflicting model suffix"),
        Separate.CanApply() && FString::Join(Separate.Warnings, TEXT("\n")).Contains(TEXT("21.5T")) &&
        B74Motor::Label(Separate.Working.power.motor) == TEXT("Team Powers Actinium 13.5T"));
    for (const FString Label : {TEXT("Team Powers (13.5T)"), TEXT("Team Powers (13.5 turns)")})
    {
        const auto Grouped = ImportMotor(Label);
        TestTrue(TEXT("Recognize the grouped winding in ") + Label,
            Grouped.CanApply() && Grouped.Warnings.IsEmpty() && Grouped.Working.power.motor.wind == 13.5 &&
            B74Motor::Label(Grouped.Working.power.motor) == TEXT("Team Powers 13.5T"));
    }
    const auto Attached = ImportMotor(TEXT("Team Powers Actinium(13.5T)"));
    TestTrue(TEXT("An opening parenthesis also separates a winding from the product name"),
        Attached.Working.power.motor.wind == 13.5 && Attached.Working.power.motor.model == "Actinium" &&
        Attached.Warnings.IsEmpty());
    const auto Legacy = ImportMotor(TEXT("Team Powers 21.5 turns"));
    const auto Rows = FString::Join(Legacy.Imported, TEXT("\n"));
    TestTrue(TEXT("Legacy units are normalized in review and retained verbatim in the source"),
        Legacy.CanApply() && Legacy.Working.power.motor.wind == 21.5 && Rows.Contains(TEXT("21.5T")) &&
        !Rows.Contains(TEXT("turn")) && Legacy.Source.Snapshot.Contains(TEXT("21.5 turns")));
    const auto Measured = Import(TEXT(R"({"electronics":{"motorWinding":{"value":13.5,"unit":"turns","notes":"Back off by 3 turns"}},
        "drivetrain":{"slipperTurns":"2 turns"}})"));
    TestTrue(TEXT("Only the displayed motor unit changes, including a measured winding"),
        Measured.Working.power.motor.wind == 13.5 && Measured.SourcePreview.Contains(TEXT("\"T\"")) &&
        Measured.SourcePreview.Contains(TEXT("2 turns")) && Measured.SourcePreview.Contains(TEXT("Back off by 3 turns")) &&
        Measured.Source.Snapshot.Contains(TEXT("\"turns\"")));
    const auto Metadata = Import(TEXT("{}"), TEXT(R"(,"rawValues":{"motor":"13.5 turns"},"unmappedValues":{"motor":"21.5 turns"})"));
    TestTrue(TEXT("The viewer and warnings format raw motor values without fitting them"),
        Metadata.Working.power.motor.wind == B74::Motor{}.wind && Metadata.SourcePreview.Contains(TEXT("13.5T")) &&
        Metadata.SourcePreview.Contains(TEXT("21.5T")) && FString::Join(Metadata.Warnings, TEXT("\n")).Contains(TEXT("21.5T")) &&
        Metadata.Source.Snapshot.Contains(TEXT("13.5 turns")) && Metadata.Source.Snapshot.Contains(TEXT("21.5 turns")));
    const auto Duplicate = Import(TEXT(R"({"electronics":{"motorWind":"13.5T","motorTurns":13.5},
        "drivetrain":{"motor":"Team Powers 13.50T"}})"));
    TestTrue(TEXT("Equivalent sources do not silently fall back to stock"),
        Duplicate.CanApply() && Duplicate.Warnings.IsEmpty() && Duplicate.Working.power.motor.wind == 13.5);
    const auto Ambiguous = Import(TEXT(R"({"electronics":{"motor":"Team Powers 13.5T"},
        "drivetrain":{"motor":"Team Powers 21.5T"}})"));
    TestTrue(TEXT("Conflicting labels require review and leave the stock winding"),
        !Ambiguous.Warnings.IsEmpty() && Ambiguous.Working.power.motor.wind == B74::Motor{}.wind);
    for (const FString Options : {TEXT("13.5T / 21.5T"), TEXT("13.5T/21.5T"), TEXT("13.5 turns/21.5 turns"),
        TEXT("13.5 T/21.5 T"), TEXT("13.5T, 21.5T"), TEXT("13.5T or 21.5T"),
        TEXT("(13.5 turns / 21.5 turns)"), TEXT("(13.5T,21.5T)")})
    {
        const auto List = ImportMotor(TEXT("Team Powers ") + Options);
        TestTrue(TEXT("Review ambiguous windings in ") + Options,
            !List.Warnings.IsEmpty() && B74Motor::Label(List.Working.power.motor) == TEXT("Team Powers 17.5T"));
    }
    const auto Invalid = ImportMotor(TEXT("Team Powers 41.5T"));
    TestTrue(TEXT("An unsupported winding is flagged and the review shows the actual fallback"),
        Invalid.CanApply() && FString::Join(Invalid.Warnings, TEXT("\n")).Contains(TEXT("17.5T")) &&
        B74Motor::Label(Invalid.Working.power.motor) == TEXT("Team Powers 17.5T"));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChassisNotesConflictTest, "ClubCircuit.Carpet.ChassisNotes.Conflicts",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FChassisNotesConflictTest::RunTest(const FString& Parameters)
{
    using namespace ChassisNotes;
    FCar Car{TEXT("buggy"), TEXT("Indoor"), TEXT("B74.2")};
    const auto Import = [&Car](const FString& Sections) {
        return Review(Car, {FSelection::ERoute::Saved, TEXT("s"), 2},
            FString(TEXT(R"({"setup":{"id":"s","carId":"buggy","version":1,"current":false,"name":"Test","sections":)")) +
            Sections + TEXT("}}"));
    };
    for (const auto* Name : {TEXT("two-wheel drive"), TEXT("Two wheel"), TEXT("2 WD"), TEXT("2_WD"), TEXT("RWD")})
    {
        const auto Bad = FString::Printf(TEXT(R"({"drivetrain":{"layout":"4WD","drive_type":"%s"}})"), Name);
        TestFalse(TEXT("Conflicting 2WD alias blocks import"), Import(Bad).CanApply());
        Car.VehicleType = Name;
        TestFalse(TEXT("Incompatible car metadata"), Import(TEXT("{}")).CanApply());
        Car.VehicleType.Reset();
    }
    Car.Model.Reset();
    Car.Name = TEXT("B74.2 2WD");
    TestFalse(TEXT("The fallback car name must also be compatible"), Import(TEXT("{}")).CanApply());
    Car.Name = TEXT("RC10B74.2 4WD");
    TestTrue(TEXT("A compatible name can identify the buggy without model metadata"), Import(TEXT("{}")).CanApply());
    const auto Slipper = Import(TEXT(R"({"drivetrain":{"layout":"four-wheel drive","centerDrive":"Decoupled center slipper",
        "centerDifferentialOil":"10k","slipperTurns":0}})"));
    TestTrue(TEXT("Recognize ChassisNotes descriptions and preserve zero turns"), Slipper.CanApply() &&
        Slipper.Working.drivetrain.layout == "Decoupled" && Slipper.Working.drivetrain.turns == 0 &&
        Slipper.Warnings.Num() == 1 && Slipper.Warnings[0].Contains(TEXT("centerDifferentialOil")));
    const auto Duplicate = Import(TEXT(R"({"drivetrain":{"centerSlipper":"Decoupled",
        "centerDrive":"Decoupled center slipper","centerDiffOil":"10k"}})"));
    TestTrue(TEXT("Retained oil cannot replace duplicated slipper settings"), Duplicate.CanApply() &&
        Duplicate.Working.drivetrain.layout == "Decoupled" && Duplicate.Working.drivetrain.center.oil == -1 &&
        Duplicate.Warnings.Num() == 3);
    const auto Rear = Import(TEXT(R"({"rearSuspension":{"cBlockPill":"center/center","dBlockPill":"up/in","toe":"50°"}})"));
    const auto Warnings = FString::Join(Rear.Warnings, TEXT("\n"));
    TestTrue(TEXT("Pills override retained rear toe and only center maps exactly"), Rear.CanApply() &&
        Rear.Imported.Num() == 2 && Warnings.Contains(TEXT("5 × 5")) && Warnings.Contains(TEXT("Legacy rear toe")) &&
        Rear.Working.suspension.geometry.wheel[2].toe == 0);
    const auto Heights = Import(TEXT(R"({"vehicle":{"rideHeight":"11 mm","frontRideHeight":"12 mm","rearRideHeight":"1.2 cm"}})"));
    TestTrue(TEXT("Conflicting heights leave both axles stock and explain the common value"), Heights.CanApply() &&
        Heights.Imported.IsEmpty() && Heights.Warnings.Num() == 4 &&
        FString::Join(Heights.Warnings, TEXT("\n")).Contains(TEXT("vehicle.rideHeight = 11 mm")));
    const auto Same = Import(TEXT(R"({"vehicle":{"rideHeight":"12 mm","frontRideHeight":"1.2 cm"}})"));
    TestTrue(TEXT("Equivalent units agree"), Same.CanApply() && Same.Warnings.IsEmpty() && Same.Imported.Num() == 2);
    return true;
}
#endif
