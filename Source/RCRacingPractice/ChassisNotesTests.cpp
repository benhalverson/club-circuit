#include "ChassisNotes.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ChassisNotesPicker.h"
#include "Input/DragAndDrop.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChassisNotesDropTest, "ClubCircuit.Carpet.ChassisNotes.EmailLink",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FChassisNotesDropTest::RunTest(const FString& Parameters)
{
    // Exercise the native handoff with a synthetic link and no network requests.
    const FString Link = FString(ChassisNotes::Production) + ChassisNotes::VerifyPath + TEXT("?token=example&callbackURL=%2Fgarage");
    int32 Received = 0;
    const auto Target = SNew(SChassisNotesEmailLink).OnLink_Lambda([&](const FString& Token) {
        if (Token == TEXT("example")) ++Received;
    });
    const FDragDropEvent Event(FPointerEvent{}, FExternalDragOperation::NewText(Link));
    TestTrue(TEXT("Offer a ChassisNotes link"), Target->OnDragOver(FGeometry(), Event).IsEventHandled());
    TestEqual(TEXT("Hover does not redeem a link"), Received, 0);
    TestTrue(TEXT("Accept a deliberate drop"), Target->OnDrop(FGeometry(), Event).IsEventHandled());
    for (const FString Bad : {FString(TEXT("ordinary text")), Link + TEXT("&token=other"),
        Link.Replace(ChassisNotes::Production, ChassisNotes::Local), Link.Replace(TEXT("chassisnotes.com"), TEXT("chassisnotes.com.example"))})
    {
        const FDragDropEvent Invalid(FPointerEvent{}, FExternalDragOperation::NewText(Bad));
        TestFalse(TEXT("Do not offer to accept an invalid link"), Target->OnDragOver(FGeometry(), Invalid).IsEventHandled());
        TestFalse(TEXT("Reject non-ChassisNotes data"), Target->OnDrop(FGeometry(), Invalid).IsEventHandled());
    }
    TestEqual(TEXT("Only one deliberate valid link was sent"), Received, 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChassisNotesLinkTest, "ClubCircuit.Carpet.ChassisNotes.Links",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FChassisNotesLinkTest::RunTest(const FString& Parameters)
{
    using namespace ChassisNotes;
    TestTrue(TEXT("Car and setup IDs"), ValidId(TEXT("B74_2-stock")));
    TestFalse(TEXT("Empty ID"), ValidId(TEXT("")));
    TestFalse(TEXT("ID cannot change the path"), ValidId(TEXT("car/setup")));
    TestFalse(TEXT("Non-ASCII ID"), ValidId(TEXT("café")));
    FString EmbeddedNull(TEXT("car"));
    EmbeddedNull[1] = 0;
    TestFalse(TEXT("Check the entire ID"), ValidId(EmbeddedNull));
    const FString Link = FString(Production) + VerifyPath + TEXT("?token=sample-123_abc");
    TestEqual(TEXT("Local override remains one encoded token"), VerificationRequest(TEXT("test+/=&other")),
        FString(TEXT("/api/auth/magic-link/verify?token=test%2B%2F%3D%26other")));
    for (const FString Callback : {TEXT(""), TEXT("&callbackURL=%2F"), TEXT("&callbackURL=%2Fgarage"),
        TEXT("&callbackURL=https%3A%2F%2Fchassisnotes.com%2Fgarage")})
        TestEqual(TEXT("Only the token is forwarded"), VerificationToken(Link + Callback), FString(TEXT("sample-123_abc")));
    for (const FString Bad : {
        Link + TEXT("&token=x"), Link + TEXT("#fragment"), Link + TEXT("&callbackURL=https%3A%2F%2Fexample.com"),
        Link + TEXT("%0D%0A"), Link + TEXT("&next=/"), Link.Replace(Production, Local),
        Link.Replace(Production, TEXT("https://chassisnotes.com.example.com")),
        Link.Replace(Production, TEXT("https://chassisnotes.com@example.com")), Link.Replace(TEXT("verify"), TEXT("verify/extra")),
        Link.Replace(TEXT("sample-123_abc"), TEXT(""))})
        TestTrue(TEXT("Reject untrusted verification URL"), VerificationToken(Bad).IsEmpty());
    const FString Pair = (Origin() == Local ? FString(TEXT("better-auth.session_token=")) :
        FString(TEXT("__Secure-better-auth.session_token="))) + TEXT("ABC.X%2By%3D");
    TestEqual(TEXT("Store just the session cookie"), SessionCookie(Pair + TEXT("; HttpOnly; Path=/")), Pair);
    TestTrue(TEXT("Ignore other Set-Cookie headers"), SessionCookie(TEXT("other=abc; HttpOnly")).IsEmpty());
    TestTrue(TEXT("Signed cookie stays encoded"), ValidSession(TEXT("better-auth.session_token=ABC.X%2By%3D"), Local));
    TestTrue(TEXT("Secure cookie"), ValidSession(TEXT("__Secure-better-auth.session_token=ABC.X%2By%3D"), Production));
    TestFalse(TEXT("Local cookie in production"), ValidSession(TEXT("better-auth.session_token=abc"), Production));
    TestFalse(TEXT("Unrelated cookie"), ValidSession(TEXT("other=abc"), Local));
    TestFalse(TEXT("Empty session"), ValidSession(TEXT("better-auth.session_token="), Local));
    TestFalse(TEXT("Cookie injection"), ValidSession(TEXT("better-auth.session_token=abc\r\nx:1"), Local));
    TestFalse(TEXT("Attributes are not cookies"), ValidSession(TEXT("better-auth.session_token=abc; Path=/"), Local));
    const FString Verified = TEXT(R"({"user":{"email":"driver@example.test","emailVerified":true}})");
    TestTrue(TEXT("Match the submitted address as normalized by rc-mech"),
        VerifiedEmailMatches(Verified, TEXT(" Driver@Example.test ")));
    TestFalse(TEXT("An older local link cannot open another account"),
        VerifiedEmailMatches(Verified, TEXT("another@example.test")));
    TestFalse(TEXT("No identity returned"), VerifiedEmailMatches(TEXT("{}"), TEXT("driver@example.test")));
    TestFalse(TEXT("Empty addresses never match"), VerifiedEmailMatches(TEXT(R"({"user":{"email":"","emailVerified":true}})"), TEXT(" ")));
    TestFalse(TEXT("Unverified identity"), VerifiedEmailMatches(
        TEXT(R"({"user":{"email":"driver@example.test","emailVerified":false}})"), TEXT("driver@example.test")));
    TestFalse(TEXT("Invalid identity response"), VerifiedEmailMatches(TEXT("{"), TEXT("driver@example.test")));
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
    TestFalse(TEXT("Current endpoint can return null"), Review(Car, Catalog.Current(), TEXT(R"({"setup":null})")).CanApply());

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
