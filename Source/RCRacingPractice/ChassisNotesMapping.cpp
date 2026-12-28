#include "ChassisNotes.h"

#include "Algo/Find.h"
#include "B74Board.h"
#include "Dom/JsonObject.h"
#include "Misc/AsciiSet.h"
#include "Serialization/JsonSerializer.h"

namespace ChassisNotes
{
namespace
{
// Section values can be numbers, free text, or a measured {value, unit}.
// Only consume named fields. Raw and uncertain values are evidence, never
// a second source of settings.
struct FEntry
{
    FString Path, Text;
    FString Describe() const { return Path + TEXT(" = ") + Text; }
};

FString Normalized(FString Name)
{
    Name.ReplaceInline(TEXT(" "), TEXT(""));
    Name.ReplaceInline(TEXT("\t"), TEXT(""));
    Name.ReplaceInline(TEXT("_"), TEXT(""));
    Name.ReplaceInline(TEXT("-"), TEXT(""));
    Name.ToLowerInline();
    return Name;
}

FString Compact(const TSharedPtr<FJsonValue>& Value)
{
    FString Out;
    if (!Value->TryGetString(Out))
        FJsonSerializer::Serialize(Value, TEXT(""), TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out));
    return Out.TrimStartAndEnd();
}

struct FInputs
{
    TMap<FString, TArray<FEntry>> Fields;
    TArray<FString>& Warnings;

    void Read(const FString& Section, const FJsonObject& Object, const FString& Prefix = {}, int Depth = 0)
    {
        for (const auto& Pair : Object.Values)
        {
            const auto& Value = Pair.Value;
            if (!Value || Value->IsNull()) continue;
            const FString Field = Prefix + *Pair.Key;
            const FString Path = Section + TEXT(".") + Field;
            FString Text;
            if (Value->Type == EJson::Object)
            {
                const auto& Nested = *Value->AsObject();
                if (Nested.HasField(TEXT("value")) && Nested.HasTypedField<EJson::String>(TEXT("unit")))
                {
                    auto Amount = Nested.TryGetField(TEXT("value"));
                    if (Amount->IsNull()) continue;
                    Text = Compact(Amount) + TEXT(" ") + Nested.GetStringField(TEXT("unit"));
                    if (Nested.Values.Num() > 2) Warnings.Add(Path + TEXT(" · Additional metadata in snapshot"));
                }
                else if (Nested.Values.IsEmpty()) continue;
                else if (Depth < 3)
                {
                    Read(Section, Nested, Field + TEXT("."), Depth + 1);
                    continue;
                }
                else
                {
                    Warnings.Add(Path + TEXT(" · Unmapped object"));
                    continue;
                }
            }
            else if (Value->Type == EJson::Array)
            {
                Warnings.Add(Path + TEXT(" · Unmapped list ") + Compact(Value));
                continue;
            }
            else Text = Compact(Value);
            if (Text.IsEmpty()) continue;
            Fields.FindOrAdd(Section + TEXT(".") + Normalized(Field.Replace(TEXT("."), TEXT("")))).Add({Path, Text});
        }
    }

    TArray<FEntry> TakeAll(const FString& Section, std::initializer_list<FString> Aliases)
    {
        TArray<FEntry> Found;
        for (const auto& Alias : Aliases)
        {
            TArray<FEntry> Entries;
            if (Fields.RemoveAndCopyValue(Section + TEXT(".") + Normalized(Alias), Entries))
                Found.Append(MoveTemp(Entries));
        }
        return Found;
    }

    TOptional<FEntry> Unique(const TArray<FEntry>& Found)
    {
        if (Found.Num() == 1) return Found[0];
        for (const auto& Entry : Found) Warnings.Add(Entry.Describe() + TEXT(" · Ambiguous duplicate"));
        return {};
    }

    TOptional<FEntry> Take(const FString& Section, std::initializer_list<FString> Aliases)
    {
        return Unique(TakeAll(Section, Aliases));
    }
};

enum class EUnit { Text, Number, Millimetres, Degrees, Toe, Teeth, Turns, Diff, Shock, Rate, Volts,
    Cells, Grams, Capacity, Percent, Milliseconds, RPM, Arm };

bool Measure(const FString& Text, EUnit Kind, double& Value)
{
    FString Input = Text.TrimStartAndEnd().ToLower().Replace(TEXT("−"), TEXT("-"));
    if (Kind == EUnit::Arm && Input.Len() == 1 && Input[0] >= 'a' && Input[0] <= 'c')
    {
        Value = Input[0] - 'a' + 1;
        return true;
    }
    const FString Number(FAsciiSet::FindPrefixWith(FStringView(Input), FAsciiSet("0123456789.+-")));
    if (!Number.IsNumeric() || !LexTryParseString(Value, *Number) || !FMath::IsFinite(Value)) return false;
    FString Unit = Input.Mid(Number.Len()).TrimStartAndEnd();
    if (Kind == EUnit::Toe && (Unit.EndsWith(TEXT("out")) || Unit.EndsWith(TEXT("in"))))
    {
        if (Value < 0) return false;
        const bool Out = Unit.RemoveFromEnd(TEXT("out"));
        if (!Out) Unit.RemoveFromEnd(TEXT("in"));
        Unit.TrimEndInline();
        if (Out) Value = -Value;
    }
    if (Unit.IsEmpty()) return Kind != EUnit::Diff || Value <= 200;
    switch (Kind)
    {
    case EUnit::Millimetres:
        if (Unit == TEXT("cm")) Value *= 10;
        else if (Unit == TEXT("in") || Unit == TEXT("\"")) Value *= 25.4;
        else return Unit == TEXT("mm");
        return true;
    case EUnit::Degrees:
    case EUnit::Toe: return Unit == TEXT("°") || Unit == TEXT("deg") || Unit == TEXT("degrees");
    case EUnit::Teeth: return Unit == TEXT("t") || Unit == TEXT("teeth");
    case EUnit::Turns: return Unit == TEXT("t") || Unit == TEXT("turns") || Unit == TEXT("turn");
    case EUnit::Diff:
        if (Unit == TEXT("cst")) Value /= 1000;
        else return Unit == TEXT("k") || Unit == TEXT("k cst");
        return true;
    case EUnit::Shock: return Unit == TEXT("wt") || Unit == TEXT("wt.");
    case EUnit::Rate: return Unit == TEXT("n/mm");
    case EUnit::Volts: return Unit == TEXT("v") || Unit == TEXT("volts");
    case EUnit::Cells: return Unit == TEXT("s");
    case EUnit::Grams:
        if (Unit == TEXT("kg")) Value *= 1000;
        else return Unit == TEXT("g");
        return true;
    case EUnit::Capacity:
        if (Unit == TEXT("ah")) Value *= 1000;
        else return Unit == TEXT("mah");
        return true;
    case EUnit::Percent: return Unit == TEXT("%");
    case EUnit::Milliseconds:
        if (Unit == TEXT("s")) Value *= 1000;
        else return Unit == TEXT("ms");
        return true;
    case EUnit::RPM: return Unit == TEXT("rpm");
    default: return false;
    }
}

struct FAxleNames
{
    const TCHAR* Section;
    const TCHAR* Field;
    const TCHAR* Label;
    const TCHAR* Left;
    const TCHAR* Right;
};

constexpr FAxleNames Axles[] = {
    {TEXT("frontSuspension"), TEXT("front"), TEXT("Front "), TEXT("FL "), TEXT("FR ")},
    {TEXT("rearSuspension"), TEXT("rear"), TEXT("Rear "), TEXT("RL "), TEXT("RR ")}
};

struct FTarget
{
    int Axle;
    B74::Field Field;
    double Value;
    FString Description;
    double Reading(const B74::Reading& R, int Side) const
    {
        int I = 2 * Axle + Side;
        if (Field == B74::Field::Height) return R.height[I];
        if (Field == B74::Field::Camber) return R.camber[I];
        return R.Toe(I);
    }
};

struct FMapper
{
    FReview& Review;
    FInputs Inputs;
    TArray<FB74Field> Board;
    TSet<FString> Mapped;
    TArray<FTarget> Targets;

    explicit FMapper(FReview& Result) : Review(Result), Inputs{{}, Result.Warnings}, Board(B74Fields(Result.Working)) {}

    void Warn(const FEntry& Entry, const FString& Why)
    {
        Review.Warnings.Add(Entry.Describe() + TEXT(" · ") + Why);
    }

    // Use exactly the board's validation and serialization. For a paired
    // setting both sides have identical limits and choice lists.
    void Assign(const FEntry& Entry, const FString& Key, EUnit Kind, int Axle = -1, const FString& BoardValue = {})
    {
        FString Value = BoardValue.IsEmpty() ? Entry.Text : BoardValue;
        if (Kind != EUnit::Text)
        {
            double Amount;
            if (!Measure(Value, Kind, Amount))
            {
                Warn(Entry, TEXT("Check units or value"));
                return;
            }
            Value = FString::Printf(TEXT("%.17g"), Amount);
        }
        const auto* Field = Algo::FindBy(Board, Axle >= 0 ? Axles[Axle].Left + Key : Key, &FB74Field::Key);
        if (!Field || !Field->Available(Review.Working))
        {
            Warn(Entry, TEXT("Hardware not fitted"));
            return;
        }
        for (const auto& Choice : Field->Options)
            if (Choice.Name.Equals(Value, ESearchCase::IgnoreCase)) Value = Choice.Name;
        if (!Field->Assign(Value))
        {
            Warn(Entry, TEXT("Unsupported part or outside board limits"));
            return;
        }
        Mapped.Add(Field->Key);
        if (Axle >= 0)
        {
            const auto* Mate = Algo::FindBy(Board, Axles[Axle].Right + Key, &FB74Field::Key);
            if (!Mate || !Mate->Assign(Value))
            {
                Review.Problem = TEXT("Cannot fit both sides of ") + Key;
                return;
            }
            Mapped.Add(Mate->Key);
        }
        const FString Label = Axle >= 0 ? Axles[Axle].Label : TEXT("");
        Review.Imported.Add(Entry.Describe() + TEXT("  →  ") + Label + Key + TEXT("  ") + Field->Value());
    }

    void Map(const FString& Section, std::initializer_list<FString> Aliases, const FString& Key,
        EUnit Kind = EUnit::Text, int Axle = -1)
    {
        if (const auto Entry = Inputs.Take(Section, Aliases)) Assign(*Entry, Key, Kind, Axle);
    }

    void Target(const FEntry& Entry, int Axle, B74::Field Field, EUnit Kind)
    {
        double Value;
        if (!Measure(Entry.Text, Kind, Value))
        {
            Warn(Entry, TEXT("Check units or direction"));
            return;
        }
        const FString Name = Field == B74::Field::Height ? TEXT("ride height mm") :
            Field == B74::Field::Camber ? TEXT("camber °") : TEXT("toe ° (+ in)");
        const FString Key = Axles[Axle].Label + Name;
        Targets.Add({Axle, Field, Value, Entry.Describe() + TEXT("  →  ") + Key + FString::Printf(TEXT("  %.6g"), Value)});
        Mapped.Add(Key);
    }

    void Suspension(int Axle, const TArray<FEntry>& CommonHeight);
    void Shocks(int Axle);
    void Tires(int Axle);
    void Drivetrain();
    void Motor();
    void Electronics();
    void Finish();
};

void FMapper::Suspension(int Axle, const TArray<FEntry>& CommonHeight)
{
    const FString Section = Axles[Axle].Section;
    const FString End = Axles[Axle].Field;
    const FString Prefix = Axles[Axle].Label;
    auto Heights = Inputs.TakeAll(Section, {TEXT("rideHeight"), End + TEXT("RideHeight"), TEXT("rideHeightMm")});
    Heights.Append(Inputs.TakeAll(TEXT("vehicle"), {End + TEXT("RideHeight"), End + TEXT("RideHeightMm"),
        TEXT("rideHeight") + End}));
    Heights.Append(CommonHeight);
    if (!Heights.IsEmpty())
    {
        double First = 0;
        const bool Measured = Measure(Heights[0].Text, EUnit::Millimetres, First);
        const bool Conflict = Heights.Num() > 1 && Heights.ContainsByPredicate([&](const FEntry& Height) {
            double Value;
            return !Measured || !Measure(Height.Text, EUnit::Millimetres, Value) || !FMath::IsNearlyEqual(First, Value);
        });
        if (Conflict)
            for (const auto& Height : Heights) Warn(Height, Prefix + TEXT("ride height conflict · using stock"));
        else Target(Heights[0], Axle, B74::Field::Height, EUnit::Millimetres);
    }
    if (auto Camber = Inputs.Take(Section, {TEXT("camber"), End + TEXT("Camber"), TEXT("camberDeg")}))
        Target(*Camber, Axle, B74::Field::Camber, EUnit::Degrees);

    Map(Section, {TEXT("swayBar"), TEXT("antiRollBar"), TEXT("swayBarMm")}, Prefix + TEXT("bar mm"), EUnit::Millimetres);
    Map(Section, {TEXT("arm"), TEXT("armId")}, Prefix + TEXT("arm ID"));
    Map(Section, {TEXT("tower"), TEXT("towerId")}, Prefix + TEXT("tower ID"));
    Map(Section, {TEXT("axleType")}, Prefix + TEXT("axle type"));
    Map(Section, {TEXT("armDrop")}, Prefix + TEXT("arm drop mm"), EUnit::Millimetres);
    Map(Section, {TEXT("towerLift")}, Prefix + TEXT("tower lift mm"), EUnit::Millimetres);
    auto Pair = [&](std::initializer_list<FString> Aliases, const TCHAR* Key, EUnit Kind = EUnit::Millimetres) {
        Map(Section, Aliases, Key, Kind, Axle);
    };
    Pair({TEXT("hex"), TEXT("wheelHex"), TEXT("hexWidth")}, TEXT("Hex mm"));
    Pair({TEXT("axleHeight")}, TEXT("Axle height"), EUnit::Number);
    Pair({TEXT("shimForward")}, TEXT("Shim forward mm"));
    Pair({TEXT("innerCamberLinkSpacer"), TEXT("camberLinkInnerSpacer"), TEXT("innerCamberLinkSpacers"),
          TEXT("innerBallStudSpacer"), TEXT("innerStackMm")}, TEXT("Inner stack mm"));
    Pair({TEXT("outerCamberLinkSpacer"), TEXT("camberLinkOuterSpacer"), TEXT("outerCamberLinkSpacers"),
          TEXT("outerBallStudSpacer"), TEXT("outerStackMm")}, TEXT("Outer stack mm"));
    Pair({TEXT("outerCamberLinkPosition"), TEXT("camberLinkOuterHole"), TEXT("outerHole")}, TEXT("Outer hole"), EUnit::Number);
    bool HasPill = false;
    for (const FString Block : {Axle ? TEXT("C") : TEXT("A"), Axle ? TEXT("D") : TEXT("B")})
    {
        Map(Section, {Block + TEXT("Block")}, Block + TEXT(" block"));
        const auto Out = Inputs.TakeAll(Section, {Block + TEXT("BlockPillOut"), Block + TEXT("BlockOut")});
        const auto Up = Inputs.TakeAll(Section, {Block + TEXT("BlockPillUp"), Block + TEXT("BlockUp")});
        const auto Positions = Inputs.TakeAll(Section, {Block + TEXT("BlockPill"), Block + TEXT("BlockPillPosition"),
            End + Block + TEXT("BlockPill")});
        const bool Coordinates = !Out.IsEmpty() || !Up.IsEmpty();
        HasPill |= Coordinates || !Positions.IsEmpty();
        if (auto Value = Inputs.Unique(Out)) Assign(*Value, Block + TEXT(" out"), EUnit::Number, Axle);
        if (auto Value = Inputs.Unique(Up)) Assign(*Value, Block + TEXT(" up"), EUnit::Number, Axle);
        if (auto Pill = Inputs.Unique(Positions))
        {
            const FString Position = Normalized(Pill->Text);
            if (Coordinates) Warn(*Pill, TEXT("Separate grid coordinates supplied"));
            else if (Position == TEXT("center") || Position == TEXT("center/center"))
            {
                Assign(*Pill, Block + TEXT(" out"), EUnit::Number, Axle, TEXT("0"));
                Assign(*Pill, Block + TEXT(" up"), EUnit::Number, Axle, TEXT("0"));
            }
            else Warn(*Pill, TEXT("Specify offsets on the 5 × 5 grid · the direction alone has two possible steps"));
        }
    }
    // ChassisNotes retains the old rear toe scalar after C/D pill edits.
    if (auto Toe = Inputs.Take(Section, {TEXT("toe"), End + TEXT("Toe"), TEXT("toeDeg")}))
    {
        if (Axle && HasPill) Warn(*Toe, TEXT("Legacy rear toe · C/D pill settings take precedence"));
        else Target(*Toe, Axle, B74::Field::Toe, EUnit::Toe);
    }
    if (Axle)
    {
        Pair({TEXT("innerCamberLinkPosition"), TEXT("camberLinkInnerHole"), TEXT("innerHole")}, TEXT("Inner hole"), EUnit::Number);
        Pair({TEXT("hubForward")}, TEXT("Hub forward mm"));
        Pair({TEXT("linkMountSpacer"), TEXT("linkMountMm")}, TEXT("Link mount mm"));
        return;
    }
    Pair({TEXT("caster"), TEXT("casterBlock")}, TEXT("Caster block °"), EUnit::Degrees);
    Pair({TEXT("steeringRackSpacer"), TEXT("rackStackMm"), TEXT("steeringLinkRackSpacer")}, TEXT("Rack stack mm"));
    Pair({TEXT("steeringPlateSpacer"), TEXT("plateStackMm"), TEXT("steeringLinkPlateSpacer")}, TEXT("Plate stack mm"));
    Pair({TEXT("steeringRackHole"), TEXT("rackHole")}, TEXT("Rack hole"), EUnit::Number);
    Map(Section, {TEXT("steeringRack")}, TEXT("Steering rack"));
    Map(Section, {TEXT("steeringPlate")}, TEXT("Plate ID"));
    Map(Section, {TEXT("steeringPlateOffset")}, TEXT("Plate offset mm"), EUnit::Millimetres);
    const auto Column = Inputs.Take(Section, {TEXT("innerCamberLinkColumn"), TEXT("camberLinkInnerColumn"), TEXT("innerColumn")});
    if (Column) Assign(*Column, TEXT("Inner column"), EUnit::Number, 0);
    if (auto Position = Inputs.Take(Section, {TEXT("innerCamberLinkPosition"), TEXT("camberLinkInnerPosition"), TEXT("innerBallStudPosition")}))
    {
        // A sheet number alone does not identify the row and column.
        FString Named = Normalized(Position->Text);
        if (Named == TEXT("5insidemiddle")) Named = TEXT("insidemiddle");
        const bool Inside = Named.RemoveFromStart(TEXT("inside"));
        const bool Outside = Named.RemoveFromStart(TEXT("outside"));
        const int Row = Named == TEXT("top") ? 0 : Named == TEXT("middle") ? 1 : Named == TEXT("bottom") ? 2 : -1;
        if (Row < 0 || (Inside && Outside) || (Column && (Inside || Outside)))
            Warn(*Position, TEXT("Ambiguous front inner mount"));
        else
        {
            if (Inside || Outside)
                Assign(*Position, TEXT("Inner column"), EUnit::Number, 0, Inside ? TEXT("1") : TEXT("2"));
            Assign(*Position, TEXT("Row 0 = top"), EUnit::Number, 0, FString::FromInt(Row));
        }
    }
}

void FMapper::Shocks(int Axle)
{
    const FString End = Axles[Axle].Field;
    const FString Prefix = FString(Axles[Axle].Label) + TEXT("shock ");
    auto Part = [&](const TCHAR* Field, const TCHAR* Key, EUnit Kind = EUnit::Text) {
        Map(TEXT("shocks"), {End + Field, End + TEXT("Shock") + Field}, Prefix + Key, Kind);
    };
    Part(TEXT("Oil"), TEXT("Oil wt"), EUnit::Shock);
    Part(TEXT("Spring"), TEXT("Spring ID"));
    Part(TEXT("SpringMake"), TEXT("Spring make"));
    Part(TEXT("SpringRate"), TEXT("Rate N/mm (0 auto)"), EUnit::Rate);
    Part(TEXT("FreeLength"), TEXT("Free length mm"), EUnit::Millimetres);
    Part(TEXT("Piston"), TEXT("Piston"));
    Part(TEXT("PistonHoles"), TEXT("Holes"), EUnit::Number);
    Part(TEXT("PistonBore"), TEXT("Bore mm"), EUnit::Millimetres);
    Part(TEXT("PistonThickness"), TEXT("Thickness mm"), EUnit::Millimetres);
    Part(TEXT("InternalLimiter"), TEXT("Internal mm"), EUnit::Millimetres);
    Part(TEXT("ExternalLimiter"), TEXT("External mm"), EUnit::Millimetres);
    Part(TEXT("Stroke"), TEXT("Stroke mm"), EUnit::Millimetres);
    Part(TEXT("EyeletOffset"), TEXT("Eyelet +mm"), EUnit::Millimetres);
    Part(TEXT("Cup"), TEXT("Cup"));
    Part(TEXT("CupOffset"), TEXT("Cup offset mm"), EUnit::Millimetres);
    Part(TEXT("TowerHole"), TEXT("Tower hole"), EUnit::Number);
    Part(TEXT("ArmHole"), TEXT("Arm (1=A)"), EUnit::Arm);
}

void FMapper::Tires(int Axle)
{
    const FString End = Axles[Axle].Field;
    const FString Prefix = Axles[Axle].Label;
    if (auto Tread = Inputs.Take(TEXT("tires"), {End, End + TEXT("Tread"), End + TEXT("Tire")}))
    {
        // Resolve only exact catalog aliases for the selected axle. An
        // unknown compound, part number, or axle must not silently match.
        const FString Tire = Normalized(Tread->Text);
        FString Matched;
        for (const auto& Product : B74::TireCatalog)
        {
            if (Product.front != (Axle == 0)) continue;
            const FString Full = UTF8_TO_TCHAR(Product.name);
            FString Name = Tire;
            Name.RemoveFromStart(Product.tread == B74::Tread::Mezzo || Product.tread == B74::Tread::MiniDart ?
                TEXT("schumacher") : TEXT("jconcepts"));
            FString WithoutId, Id;
            Full.Split(TEXT(" "), &WithoutId, &Id, ESearchCase::CaseSensitive, ESearchDir::FromEnd);
            const FString Short = Product.tread == B74::Tread::PinSwag ? TEXT("pinswag") :
                Product.tread == B74::Tread::Mezzo ? TEXT("mezzo") :
                Product.tread == B74::Tread::MiniDart ? TEXT("minidart") : TEXT("fuzzbite");
            if (Name == Normalized(WithoutId) || Name == Normalized(Id) || Name == Short || Name == Normalized(Full))
                Matched = Full;
        }
        Assign(*Tread, Prefix + TEXT("tread"), EUnit::Text, -1, Matched);
    }
    Map(TEXT("tires"), {End + TEXT("Insert")}, Prefix + TEXT("insert"));
    Map(TEXT("tires"), {End + TEXT("Wheel"), End + TEXT("Wheels")}, Prefix + TEXT("wheel"));
    Map(TEXT("tires"), {End + TEXT("Compound")}, Prefix + TEXT("compound"));
    Map(TEXT("tires"), {End + TEXT("Preparation")}, Prefix + TEXT("preparation"));
    Map(TEXT("tires"), {End + TEXT("SidewallGlue")}, Prefix + TEXT("sidewall glue"));
}

void FMapper::Drivetrain()
{
    const FString Section = TEXT("drivetrain");
    for (const auto& Drive : Inputs.TakeAll(Section, {TEXT("driveType"), TEXT("configuration"),
        TEXT("drivetrainConfiguration"), TEXT("layout")}))
    {
        switch (DriveType(Drive.Text))
        {
        case EDrive::TwoWheel:
            Review.Problem = TEXT("The B74.2 requires four-wheel drive. Check ") + Drive.Describe();
            return;
        case EDrive::FourWheel: Review.Imported.Add(Drive.Describe() + TEXT(" · B74.2")); break;
        default: Warn(Drive, TEXT("Unrecognized drive configuration")); break;
        }
    }
    Map(Section, {TEXT("pinion"), TEXT("pinionTeeth")}, TEXT("Pinion T"), EUnit::Teeth);
    Map(Section, {TEXT("spur"), TEXT("spurTeeth")}, TEXT("Spur T"), EUnit::Teeth);
    Map(Section, {TEXT("internalRatio")}, TEXT("Internal"), EUnit::Number);
    const auto Centers = Inputs.TakeAll(Section, {TEXT("centerSlipper"), TEXT("centerDrive"), TEXT("centerDriveConfiguration")});
    auto Oil = Inputs.Take(Section, {TEXT("centerDiffOil"), TEXT("centerDifferentialOil")});
    // The API preserves oil even when a slipper has replaced the diff.
    // Only infer a center diff when there is no center choice at all.
    if (auto Center = Inputs.Unique(Centers))
    {
        const auto Name = Normalized(Center->Text);
        FString Layout;
        if (Name == TEXT("coupled") || Name == TEXT("coupledslipper") || Name == TEXT("coupledcenterslipper") ||
            Name == TEXT("centerslipper")) Layout = TEXT("Slipper");
        if (Name == TEXT("centerdifferential") || Name == TEXT("differential") || Name == TEXT("centerdiff"))
            Layout = TEXT("Center diff");
        if (Name == TEXT("decoupledslipper") || Name == TEXT("decoupledcenterslipper")) Layout = TEXT("Decoupled");
        Assign(*Center, TEXT("Center drive"), EUnit::Text, -1, Layout);
    }
    else if (Centers.IsEmpty() && Oil)
    {
        double Amount;
        if (Measure(Oil->Text, EUnit::Diff, Amount) && Amount >= 1 && Amount <= 200)
            Assign(*Oil, TEXT("Center drive"), EUnit::Text, -1, TEXT("Center diff"));
    }
    for (const FString End : {TEXT("Front"), TEXT("Rear"), TEXT("Center")})
    {
        const FString Prefix = End + TEXT(" diff ");
        Map(Section, {End + TEXT("DiffType")}, Prefix + TEXT("type"));
        Map(Section, {End + TEXT("DiffGears")}, Prefix + TEXT("gears"));
        Map(Section, {End + TEXT("DiffBuild")}, Prefix + TEXT("build"));
        if (End == TEXT("Center")) continue;
        Map(Section, {End + TEXT("DiffOil"), End + TEXT("DifferentialOil")}, Prefix + TEXT("oil"), EUnit::Diff);
        Map(Section, {End + TEXT("DiffHeight"), End + TEXT("DifferentialHeight")}, Prefix + TEXT("height"), EUnit::Millimetres);
    }
    if (Oil) Assign(*Oil, TEXT("Center diff oil"), EUnit::Diff);
    Map(Section, {TEXT("slipperPadMaterial")}, TEXT("Pad material"));
    Map(Section, {TEXT("slipperPadStack")}, TEXT("Pad stack"));
    Map(Section, {TEXT("slipperPadCount")}, TEXT("Pad count"), EUnit::Number);
    Map(Section, {TEXT("slipperTurns"), TEXT("turnsFromLocked"), TEXT("slipperTurnsFromLocked")}, TEXT("Turns from locked"), EUnit::Turns);
}

void FMapper::Motor()
{
    // Dedicated settings take precedence over evidence in product labels.
    // Resolve equal values numerically, independently of section and JSON order.
    const auto* Field = Algo::FindBy(Board, FString(B74Motor::WindKey), &FB74Field::Key);
    check(Field);
    TArray<FEntry> Makes, Products, Names;
    TArray<double> Explicit, Standalone, Inferred;
    for (const auto* Section : {TEXT("drivetrain"), TEXT("electronics")})
    {
        Makes.Append(Inputs.TakeAll(Section, {TEXT("motorMake"), TEXT("motorManufacturer")}));
        Products.Append(Inputs.TakeAll(Section, {TEXT("motorModel")}));
        for (const auto& Entry : Inputs.TakeAll(Section, {TEXT("motorTurns"), TEXT("motorWind"), TEXT("motorWinding")}))
        {
            double Value;
            if (Measure(Entry.Text, EUnit::Turns, Value)) Explicit.AddUnique(Value);
            else Review.Warnings.Add(TEXT("Invalid motor winding · check the source"));
        }
        for (const auto& Entry : Inputs.TakeAll(Section, {TEXT("motor")}))
        {
            double Value;
            if (Measure(Entry.Text, EUnit::Turns, Value) &&
                (!Entry.Text.IsNumeric() || (Value >= Field->Min && Value <= Field->Max))) Standalone.AddUnique(Value);
            else Products.Add(Entry);
        }
    }

    if (auto Manufacturer = Inputs.Unique(Makes))
    {
        B74Motor::SplitProduct(Manufacturer->Text, {}, &Inferred);
        if (!Manufacturer->Text.IsEmpty()) Assign(*Manufacturer, TEXT("Manufacturer"), EUnit::Text);
    }
    const FString Make = UTF8_TO_TCHAR(Review.Working.power.motor.make.c_str());
    for (auto& Entry : Products)
    {
        B74Motor::SplitProduct(Entry.Text, Make, &Inferred);
        if (!Entry.Text.IsEmpty() && !Names.ContainsByPredicate([&](const FEntry& Other) { return Other.Text == Entry.Text; }))
            Names.Add(Entry);
    }
    if (auto Name = Inputs.Unique(Names)) Assign(*Name, TEXT("Motor model"), EUnit::Text);

    // A bare motor value is a measurement, even when a separate model also carries a suffix.
    if (Explicit.IsEmpty()) Explicit = MoveTemp(Standalone);
    else for (double Value : Standalone) Inferred.AddUnique(Value);
    const auto& Candidates = Explicit.IsEmpty() ? Inferred : Explicit;
    if (Candidates.IsEmpty()) return;
    if (Candidates.Num() == 1 && Field->Assign(B74Motor::Winding(Candidates[0])))
    {
        Mapped.Add(Field->Key);
        Review.Imported.Add(Field->Caption() + TEXT("  ") + Field->Value());
        for (double Value : Inferred)
            if (Value != Candidates[0])
                Review.Warnings.Add(TEXT("Motor label says ") + B74Motor::Winding(Value) +
                    TEXT(" · using explicit winding ") + Field->Value());
    }
    else
    {
        const FString Reason = Candidates.Num() > 1 ? TEXT("Conflicting winding ") : TEXT("Unsupported winding ");
        for (double Value : Candidates)
            Review.Warnings.Add(Reason + B74Motor::Winding(Value) + TEXT(" · using stock ") + Field->Value());
    }
}

void FMapper::Electronics()
{
    const FString Section = TEXT("electronics");
    Motor();
    Map(Section, {TEXT("motorTiming"), TEXT("motorTimingDeg")}, TEXT("Mechanical °"), EUnit::Degrees);
    Map(Section, {TEXT("motorRpm")}, TEXT("Base RPM"), EUnit::RPM);
    Map(Section, {TEXT("esc"), TEXT("escModel")}, TEXT("ESC model"));
    Map(Section, {TEXT("escSettings"), TEXT("escReference")}, TEXT("ESC reference"));
    Map(Section, {TEXT("escMaxBrake"), TEXT("maxBrake")}, TEXT("Max brake %"), EUnit::Percent);
    Map(Section, {TEXT("escDragBrake"), TEXT("dragBrake")}, TEXT("Drag brake %"), EUnit::Percent);
    Map(Section, {TEXT("escPunch")}, TEXT("Punch %"), EUnit::Percent);
    Map(Section, {TEXT("escResponse")}, TEXT("Response ms"), EUnit::Milliseconds);
    Map(Section, {TEXT("escBoost"), TEXT("boost")}, TEXT("Boost °"), EUnit::Degrees);
    Map(Section, {TEXT("escTurbo"), TEXT("turbo")}, TEXT("Turbo °"), EUnit::Degrees);
    Map(Section, {TEXT("servo"), TEXT("servoModel")}, TEXT("Servo model"));
    Map(Section, {TEXT("becVoltage"), TEXT("servoVoltage")}, TEXT("BEC volts"), EUnit::Volts);
    Map(Section, {TEXT("servoDeadband")}, TEXT("Deadband"), EUnit::Number);
    Map(Section, {TEXT("battery"), TEXT("batteryModel")}, TEXT("Battery model"));
    Map(Section, {TEXT("batteryChemistry")}, TEXT("Chemistry"));
    Map(Section, {TEXT("batteryCells")}, TEXT("Cells"), EUnit::Cells);
    Map(Section, {TEXT("batteryVoltage")}, TEXT("Pack V"), EUnit::Volts);
    Map(Section, {TEXT("batteryCapacity"), TEXT("batteryCapacityMah")}, TEXT("Capacity mAh"), EUnit::Capacity);
    Map(Section, {TEXT("batteryWeight"), TEXT("batteryMass")}, TEXT("Pack g"), EUnit::Grams);
    Map(Section, {TEXT("batteryOffset")}, TEXT("Offset mm"), EUnit::Millimetres);
}

void FMapper::Finish()
{
    for (const auto& Pair : Inputs.Fields)
    {
        FString Reason = TEXT("Unmapped · retained in source");
        if (Pair.Key.Contains(TEXT("spacer"))) Reason = TEXT("Ambiguous mount · specify the stud");
        if (Pair.Key == TEXT("tires.insert") || Pair.Key == TEXT("tires.wheels"))
            Reason = TEXT("Specify front or rear");
        if (Pair.Key.StartsWith(TEXT("drivetrain.diff")) || Pair.Key.StartsWith(TEXT("drivetrain.geardiff")))
            Reason = TEXT("Specify front, rear or center");
        for (const auto& Entry : Pair.Value) Warn(Entry, Reason);
    }

    B74::Reading Settled;
    if (!B74::Settle(Review.Working, Settled))
    {
        Review.Problem = TEXT("This combination cannot settle. Check pack voltage, mounts, spring and shock travel.");
        return;
    }

    // Like the board's alignment tool, solve after installing the hardware.
    // A later link or collar change can disturb an earlier target.
    bool Matched = Targets.IsEmpty();
    for (int Pass = 0; Pass < 12 && !Matched; ++Pass)
    {
        for (const auto& T : Targets)
            if (!B74::Adjust(Review.Working, Settled, T.Axle, 0, T.Field, T.Value))
            {
                Review.Problem = TEXT("Outside adjustment limits · ") + T.Description;
                return;
            }
        Matched = true;
        for (const auto& T : Targets)
            for (int Side : {0, 1}) Matched &= FMath::Abs(T.Reading(Settled, Side) - T.Value) < .005;
    }
    if (!Matched)
    {
        Review.Problem = TEXT("Cannot match all requested ride heights, camber and toe together.");
        return;
    }
    for (const auto& T : Targets)
    {
        Review.Imported.Add(T.Description);
        if (T.Field != B74::Field::Toe) continue;
        for (const FString Side : {Axles[T.Axle].Left, Axles[T.Axle].Right})
            Mapped.Add(Side + TEXT("Toe trim °"));
    }
    for (int Axle : {0, 1})
    {
        const int L = 2 * Axle, R = L + 1;
        const auto AddSettled = [&](const TCHAR* Name, double Left, double Right) {
            const FString Key = FString(Axles[Axle].Label) + Name;
            if (!Mapped.Contains(Key))
                Review.Stock.Add(Key + FString::Printf(TEXT("  ·  settled L %.2f  /  R %.2f"), Left, Right));
        };
        AddSettled(TEXT("ride height mm"), Settled.height[L], Settled.height[R]);
        AddSettled(TEXT("camber °"), Settled.camber[L], Settled.camber[R]);
        AddSettled(TEXT("toe ° (+ in)"), Settled.Toe(L), Settled.Toe(R));
    }
    for (const auto& F : Board)
        if (F.Available(Review.Working) && !Mapped.Contains(F.Key))
            Review.Stock.Add((F.Key == B74Motor::WindKey ? F.Caption() : F.Key) + TEXT("  ") + F.Value());
}
}

EDrive DriveType(const FString& Description)
{
    const FString Name = Normalized(Description);
    if (Name.Contains(TEXT("2wd")) || Name.Contains(TEXT("twowheel")) ||
        Name.Contains(TEXT("2wheel")) || Name == TEXT("rwd") || Name == TEXT("fwd")) return EDrive::TwoWheel;
    if (Name.Contains(TEXT("4wd")) || Name.Contains(TEXT("fourwheel")) || Name.Contains(TEXT("4wheel")))
        return EDrive::FourWheel;
    return EDrive::Unknown;
}

FReview ReviewStock(const FCar& Car)
{
    FReview Result;
    if (!ValidId(Car.Id) || !Compatible(Car))
        Result.Problem = TEXT("Cannot verify a compatible B74.2 4WD buggy. Check the car model and chassis.");
    else
        FMapper(Result).Finish();
    return Result;
}

void MapSections(const FJsonObject& Setup, FReview& Result)
{
    FMapper Mapper(Result);
    const auto& Sections = *Setup.GetObjectField(TEXT("sections"));
    for (const auto& Pair : Sections.Values)
    {
        if (Pair.Value->IsNull()) continue;
        if (Pair.Value->Type == EJson::Object) Mapper.Inputs.Read(*Pair.Key, *Pair.Value->AsObject());
        else Result.Warnings.Add(FString(*Pair.Key) + TEXT(" · Expected a section object"));
    }
    if (auto Notes = Mapper.Inputs.Take(TEXT("notes"), {TEXT("setupNotes")}))
        Result.Notes = Notes->Text;
    else Setup.TryGetStringField(TEXT("notes"), Result.Notes);
    if (auto Unmapped = Setup.TryGetField(TEXT("unmappedValues")); Unmapped && !Unmapped->IsNull())
    {
        if (Unmapped->Type == EJson::Object)
        {
            for (auto& Value : Unmapped->AsObject()->Values)
                Result.Warnings.Add(TEXT("ChassisNotes · ") + FString(*Value.Key) + TEXT(" = ") + Compact(Value.Value));
        }
        else Result.Warnings.Add(TEXT("ChassisNotes · ") + Compact(Unmapped));
    }
    for (auto Field : {TEXT("chassis"), TEXT("model")})
        if (auto Model = Mapper.Inputs.Take(TEXT("vehicle"), {Field})) Result.Imported.Add(Model->Describe());
    auto Height = Mapper.Inputs.TakeAll(TEXT("vehicle"), {TEXT("rideHeight"), TEXT("chassisRideHeight"), TEXT("rideHeightMm")});
    for (int Axle : {0, 1})
    {
        Mapper.Suspension(Axle, Height);
        Mapper.Shocks(Axle);
        Mapper.Tires(Axle);
    }
    Mapper.Drivetrain();
    if (!Result.Problem.IsEmpty()) return;
    Mapper.Electronics();
    Mapper.Finish();
}
}
