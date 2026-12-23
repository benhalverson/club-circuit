#include "ChassisNotes.h"

#include "Dom/JsonObject.h"
#include "GenericPlatform/GenericPlatformHttp.h"
#include "Serialization/JsonSerializer.h"

namespace ChassisNotes
{
FString Origin()
{
#if !UE_BUILD_SHIPPING
    if (!FParse::Param(FCommandLine::Get(), TEXT("ChassisNotesProduction"))) return Local;
#endif
    return Production;
}

static bool SafeCharacters(const FString& Value, const TCHAR* Extra)
{
    if (Value.IsEmpty()) return false;
    for (TCHAR C : Value)
        if (!((C >= 'a' && C <= 'z') || (C >= 'A' && C <= 'Z') || (C >= '0' && C <= '9') ||
            (C != 0 && FCString::Strchr(Extra, C)))) return false;
    return true;
}

bool ValidId(const FString& Id)
{
    return Id.Len() <= 128 && SafeCharacters(Id, TEXT("-_"));
}

FString VerificationRequest(const FString& Token)
{
    return FString(VerifyPath) + TEXT("?token=") + FGenericPlatformHttp::UrlEncode(Token);
}

bool VerificationPath(const FString& Link, const FString& Base, FString& Path)
{
    Path.Reset();
    FString Query = Link.TrimStartAndEnd();
    if ((Base != Local && Base != Production) || Query.Len() > 2048 ||
        !Query.RemoveFromStart(Base + VerifyPath + TEXT("?"), ESearchCase::CaseSensitive)) return false;

    // Better Auth returns JSON and Set-Cookie when callbackURL is omitted.
    // Never navigate to the supplied URL or forward a redirect destination.
    FString Token;
    bool HasCallback = false;
    TArray<FString> Parts;
    Query.ParseIntoArray(Parts, TEXT("&"), false);
    for (const auto& Part : Parts)
    {
        FString Key, Value;
        if (!Part.Split(TEXT("="), &Key, &Value)) return false;
        if (Key == TEXT("token") && Token.IsEmpty() && Value.Len() <= 512 && SafeCharacters(Value, TEXT("-_.~")))
            Token = Value;
        else if (Key == TEXT("callbackURL") && !HasCallback)
        {
            // The sign-in page uses the absolute URL. rc-mech's local flow
            // uses the relative garage path. Neither is followed here.
            const FString Callback = FGenericPlatformHttp::UrlDecode(Value);
            if (Callback != TEXT("/") && Callback != TEXT("/garage") &&
                Callback != Base + TEXT("/garage") && Callback != Base + TEXT("/")) return false;
            HasCallback = true;
        }
        else return false;
    }
    if (Token.IsEmpty()) return false;
    Path = VerificationRequest(Token);
    return true;
}

bool ValidSession(const FString& Cookie, const FString& Base)
{
    FString Value = Cookie;
    const TCHAR* Prefix = Base == Local ? TEXT("better-auth.session_token=") : TEXT("__Secure-better-auth.session_token=");
    return (Base == Local || Base == Production) && Cookie.Len() <= 1024 &&
        Value.RemoveFromStart(Prefix, ESearchCase::CaseSensitive) && SafeCharacters(Value, TEXT("-_.%~+=/"));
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

bool VerifiedEmailMatches(const FString& Body, const FString& SubmittedEmail)
{
    const auto Root = ParseObject(Body);
    const TSharedPtr<FJsonObject>* User;
    bool Verified = false;
    const FString Email = SubmittedEmail.TrimStartAndEnd();
    return !Email.IsEmpty() && Root && Root->TryGetObjectField(TEXT("user"), User) &&
        (*User)->HasTypedField<EJson::Boolean>(TEXT("emailVerified")) &&
        (*User)->TryGetBoolField(TEXT("emailVerified"), Verified) && Verified &&
        TextField(**User, TEXT("email")).Equals(Email, ESearchCase::IgnoreCase);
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
    return Parts.Contains(TEXT("B74.2")) || Parts.Contains(TEXT("RC10B74.2"));
}

EDrive DriveType(const FString& Description)
{
    const FString Name = Description.Replace(TEXT(" "), TEXT("")).Replace(TEXT("-"), TEXT(""))
        .Replace(TEXT("_"), TEXT("")).Replace(TEXT("\t"), TEXT(""));
    if (Name.Contains(TEXT("2WD")) || Name.Contains(TEXT("twowheel")) ||
        Name.Contains(TEXT("2wheel")) || Name == TEXT("RWD") || Name == TEXT("FWD")) return EDrive::TwoWheel;
    if (Name.Contains(TEXT("4WD")) || Name.Contains(TEXT("fourwheel")) ||
        Name.Contains(TEXT("4wheel"))) return EDrive::FourWheel;
    return EDrive::Unknown;
}

static bool Compatible(const FCar& Car, const FJsonObject& Sections)
{
    const TSharedPtr<FJsonObject>* Vehicle;
    bool Identified = false;
    if (Sections.TryGetObjectField(TEXT("vehicle"), Vehicle))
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

FReview Review(const FCar& Car, const FSelection& Choice, const FString& Body)
{
    FReview Result;
    const auto Root = ParseObject(Body);
    const TSharedPtr<FJsonObject>* Item;
    const TSharedPtr<FJsonObject>* Sections;
    FSummary Info;
    bool Current = false;
    if (Root && Choice.IsCurrent() && Root->HasTypedField<EJson::Null>(TEXT("setup")))
        Result.Problem = TEXT("This car has no current setup. Choose a saved setup.");
    else if (!Root || !ValidId(Car.Id) || !Root->TryGetObjectField(TEXT("setup"), Item) ||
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
        if (!Compatible(Car, **Sections))
            Result.Problem = TEXT("Cannot verify a compatible B74.2 4WD buggy. Check the car model and chassis.");
        else MapSections(**Item, Result);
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
