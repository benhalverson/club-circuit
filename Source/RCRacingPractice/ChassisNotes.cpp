#include "ChassisNotes.h"

#include "Dom/JsonObject.h"
#include "Internationalization/Regex.h"
#include "Misc/AsciiSet.h"
#include "Serialization/JsonSerializer.h"

namespace ChassisNotes
{
FString Origin()
{
#if !UE_BUILD_SHIPPING
    const TCHAR* Args = FCommandLine::Get();
    if (FParse::Param(Args, TEXT("ChassisNotesProduction"))) return Production;
    if (FParse::Param(Args, TEXT("ChassisNotesLocal")) || FParse::Param(Args, TEXT("BoardFixture"))) return Local;
#endif
    return Production;
}

static constexpr FAsciiSet IdChars("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_");

bool ValidId(const FString& Id)
{
    return !Id.IsEmpty() && Id.Len() <= 128 && FAsciiSet::HasOnly(FStringView(Id), IdChars);
}

static TSharedPtr<FJsonObject> ParseObject(const FString& Body)
{
    TSharedPtr<FJsonObject> Result;
    if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), Result)) return {};
    return Result;
}

static FString TextField(const FJsonObject& Object, const TCHAR* Key)
{
    FString Value;
    if (Object.HasTypedField<EJson::String>(Key)) Object.TryGetStringField(Key, Value);
    return Value.TrimStartAndEnd();
}

static bool ReadVersion(const FJsonObject& Object, const TCHAR* Key, int32 Minimum, int32& Out)
{
    double Value;
    if (!Object.HasTypedField<EJson::Number>(Key) || !Object.TryGetNumberField(Key, Value) ||
        !(Value >= Minimum && Value <= MAX_int32) || Value != FMath::FloorToDouble(Value)) return false;
    Out = int32(Value);
    return true;
}

bool ParseCars(const FString& Body, TArray<FCar>& Cars)
{
    const auto Root = ParseObject(Body);
    const TArray<TSharedPtr<FJsonValue>>* Items;
    if (!Root || !Root->TryGetArrayField(TEXT("cars"), Items)) return false;
    TArray<FCar> Parsed;
    for (const auto& Value : *Items)
    {
        if (Value->Type != EJson::Object) return false;
        const auto& Item = *Value->AsObject();
        if (Item.HasField(TEXT("archivedAt")) && !Item.HasTypedField<EJson::Null>(TEXT("archivedAt"))) continue;
        FCar Car{TextField(Item, TEXT("id")), TextField(Item, TEXT("name")), TextField(Item, TEXT("model")),
            TextField(Item, TEXT("make")), TextField(Item, TEXT("scale")), TextField(Item, TEXT("vehicleType")),
            TextField(Item, TEXT("powerType"))};
        if (!ValidId(Car.Id) || Car.Name.IsEmpty()) return false;
        Parsed.Add(MoveTemp(Car));
    }
    Cars = MoveTemp(Parsed);
    return true;
}

static bool Summary(const FJsonObject& Item, const FString& CarId, FSummary& Out)
{
    Out.Id = TextField(Item, TEXT("id"));
    Out.Name = TextField(Item, TEXT("name"));
    const TSharedPtr<FJsonObject>* Context;
    if (Item.TryGetObjectField(TEXT("context"), Context))
    {
        Out.Track = TextField(**Context, TEXT("track"));
        Out.Surface = TextField(**Context, TEXT("surface"));
    }
    return ValidId(Out.Id) && Out.Id != TEXT("current") && !Out.Name.IsEmpty() &&
        TextField(Item, TEXT("carId")).Equals(CarId, ESearchCase::CaseSensitive) &&
        ReadVersion(Item, TEXT("version"), 1, Out.Version);
}

bool ParseCatalog(const FString& Body, const FString& CarId, FCatalog& Catalog)
{
    const auto Root = ParseObject(Body);
    const TArray<TSharedPtr<FJsonValue>>* Items;
    FCatalog Parsed;
    if (!Root || !Root->TryGetArrayField(TEXT("setups"), Items) ||
        !ReadVersion(*Root, TEXT("currentSetupVersion"), 0, Parsed.CurrentSetupVersion)) return false;
    Parsed.CurrentId = TextField(*Root, TEXT("currentSetupId"));
    if (!Root->HasTypedField<EJson::Null>(TEXT("currentSetupId")) && !ValidId(Parsed.CurrentId)) return false;
    for (const auto& Value : *Items)
    {
        if (Value->Type != EJson::Object || !Summary(*Value->AsObject(), CarId, Parsed.Setups.AddDefaulted_GetRef()))
            return false;
    }
    Catalog = MoveTemp(Parsed);
    return true;
}

static bool IsB74(const FString& Description)
{
    if (DriveType(Description) == EDrive::TwoWheel) return false;
    FString Words = Description.ToUpper();
    for (TCHAR& C : Words)
        if (!FChar::IsAlnum(C) && C != '.') C = ' ';
    TArray<FString> Parts;
    Words.ParseIntoArrayWS(Parts);
    return Parts.Contains(TEXT("B74.2")) || Parts.Contains(TEXT("RC10B74.2")) ||
        Parts.Contains(TEXT("B74.2CE")) || Parts.Contains(TEXT("RC10B74.2CE"));
}

bool Compatible(const FCar& Car, const FJsonObject* Sections)
{
    const TSharedPtr<FJsonObject>* Vehicle;
    bool Identified = false;
    if (Sections && Sections->TryGetObjectField(TEXT("vehicle"), Vehicle))
        for (const auto* Key : {TEXT("chassis"), TEXT("model")})
        {
            const FString Model = TextField(**Vehicle, Key);
            if (Model.IsEmpty()) continue;
            if (!IsB74(Model)) return false;
            Identified = true;
        }
    if (Car.Model.IsEmpty() ? !Identified && !IsB74(Car.Name) : !IsB74(Car.Model)) return false;
    if (Car.PowerType.Contains(TEXT("nitro")) || Car.PowerType.Contains(TEXT("gas")) ||
        DriveType(Car.VehicleType) == EDrive::TwoWheel || Car.VehicleType.Contains(TEXT("truck"))) return false;
    FString Scale = Car.Scale.Replace(TEXT(" "), TEXT(""));
    Scale.RemoveFromEnd(TEXT("scale"));
    if (!Scale.IsEmpty() && Scale != TEXT("1:10") && Scale != TEXT("1/10") &&
        Scale != TEXT("1-10") && Scale != TEXT("10th")) return false;
    return true;
}

static FString SourceLink(const FJsonObject& Item)
{
    const TSharedPtr<FJsonObject>* Source;
    if (Item.TryGetObjectField(TEXT("source"), Source))
        for (auto Key : {TEXT("url"), TEXT("pdfUrl")})
        {
            auto Link = TextField(**Source, Key);
            if ((Link.StartsWith(TEXT("https://")) || Link.StartsWith(TEXT("http://"))) &&
                !Link.Contains(TEXT("\n")) && !Link.Contains(TEXT("\r"))) return Link;
        }
    return {};
}

// Only change the display copy of recognized motor values. Measurements
// can contain unrelated notes alongside their value and unit.
static bool FormatMotorUnits(FJsonObject& Fields, const FString& Parent = {})
{
    static const FRegexPattern Unit(TEXT(R"(([0-9])\s*turns?\b)"), ERegexPatternFlags::CaseInsensitive);
    static const TSet<FString> MotorKeys = {TEXT("motor"), TEXT("motorModel"), TEXT("motorMake"),
        TEXT("motorManufacturer"), TEXT("motorWind"), TEXT("motorWinding"), TEXT("motorTurns")};
    bool Changed = false;
    for (auto& Pair : Fields.Values)
    {
        const FString Key(*Pair.Key);
        const FString Field = Parent + Key;
        const bool Measurement = !Parent.IsEmpty() && (Key == TEXT("value") || Key == TEXT("unit"));
        if (!MotorKeys.Contains(Field) && !Measurement) continue;
        if (!Measurement && Pair.Value->Type == EJson::Object)
            Changed |= FormatMotorUnits(*Pair.Value->AsObject(), Field);
        else if (Pair.Value->Type == EJson::String)
        {
            const FString Text = Pair.Value->AsString();
            const FString Display = Key == TEXT("unit") && (Text == TEXT("turn") || Text == TEXT("turns")) ?
                TEXT("T") : FRegexMatcher(Unit, Text).ReplaceAll(TEXT("$1T"));
            if (Display == Text) continue;
            Pair.Value = MakeShared<FJsonValueString>(Display);
            Changed = true;
        }
    }
    return Changed;
}

FReview Review(const FCar& Car, const FSelection& Choice, const FString& Body)
{
    FReview Result;
    const auto Root = ParseObject(Body);
    const TSharedPtr<FJsonObject>* Item;
    const TSharedPtr<FJsonObject>* Sections;
    FSummary Info;
    bool Current = false;
    if (Root && Choice.IsCurrent() && Root->HasTypedField<EJson::Null>(TEXT("setup")))
        return ReviewStock(Car);
    if (!Root || !ValidId(Car.Id) || !Root->TryGetObjectField(TEXT("setup"), Item) ||
        !Summary(**Item, Car.Id, Info) ||
        (Choice.IsCurrent() && (!(*Item)->TryGetBoolField(TEXT("current"), Current) || !Current)) ||
        !Info.Id.Equals(Choice.SetupId, ESearchCase::CaseSensitive) ||
        !(*Item)->TryGetObjectField(TEXT("sections"), Sections))
        Result.Problem = TEXT("The response does not match the selected car and setup. Refresh the list.");
    else
    {
        auto& Source = Result.Source;
        Source.Origin = Origin();
        Source.CarId = Car.Id;
        Source.CarName = Car.Name;
        Source.Model = Car.Model;
        Source.SetupId = Info.Id;
        Source.SetupName = Info.Name;
        Source.Version = Info.Version;
        Source.CurrentSetupVersion = Choice.CurrentSetupVersion;
        Source.Track = Info.Track;
        Source.Surface = Info.Surface;
        Source.Link = SourceLink(**Item);
        Source.Snapshot = Body;
        // Format metadata before it is shown in warnings. Only sections supply settings.
        bool Changed = false;
        if (Body.Contains(TEXT("turn")))
            for (const auto* Key : {TEXT("rawValues"), TEXT("unmappedValues")})
            {
                const TSharedPtr<FJsonObject>* Fields;
                if ((*Item)->TryGetObjectField(Key, Fields)) Changed |= FormatMotorUnits(**Fields);
            }
        if (!Compatible(Car, Sections->Get()))
            Result.Problem = TEXT("Cannot verify a compatible B74.2 4WD buggy. Check the car model and chassis.");
        else MapSections(**Item, Result);
        if (Body.Contains(TEXT("turn")))
        {
            for (const auto* Section : {TEXT("drivetrain"), TEXT("electronics")})
            {
                const TSharedPtr<FJsonObject>* Fields;
                if ((*Sections)->TryGetObjectField(Section, Fields)) Changed |= FormatMotorUnits(**Fields);
            }
            if (Changed) FJsonSerializer::Serialize(Root.ToSharedRef(), TJsonWriterFactory<>::Create(&Result.SourcePreview));
        }
    }
    return Result;
}

FReview Original(const FChassisNotesSource& Source)
{
    FCar Car{Source.CarId, Source.CarName, Source.Model};
    auto Result = Review(Car, {FSelection::ERoute::Saved, Source.SetupId, Source.CurrentSetupVersion}, Source.Snapshot);
    if (Source.Version != Result.Source.Version)
        Result.Problem = TEXT("The saved source version does not match the snapshot.");
    Result.Source = Source;
    return Result;
}
}
