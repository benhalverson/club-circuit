#pragma once

#include "B74Settlement.h"
#include "ChassisNotesSource.h"

class FJsonObject;

namespace ChassisNotes
{
inline constexpr TCHAR Local[] = TEXT("http://localhost:8787");
inline constexpr TCHAR Production[] = TEXT("https://chassisnotes.com");
inline constexpr TCHAR VerifyPath[] = TEXT("/api/auth/magic-link/verify");
FString Origin();

struct FCar
{
    FString Id, Name, Model, Make, Scale, VehicleType, PowerType;
};

struct FSummary
{
    FString Id, Name, Track, Surface;
    int32 Version = 0;
};

struct FSelection
{
    enum class ERoute { Current, Saved };
    ERoute Route;
    FString SetupId;
    int32 CurrentSetupVersion;
    bool IsCurrent() const { return Route == ERoute::Current; }
};

struct FCatalog
{
    TArray<FSummary> Setups;
    FString CurrentId;
    int32 CurrentSetupVersion = 0;

    FSelection Current() const { return {FSelection::ERoute::Current, CurrentId, CurrentSetupVersion}; }
    FSelection Saved(const FString& Id) const { return {FSelection::ERoute::Saved, Id, CurrentSetupVersion}; }
};

struct FReview
{
    FChassisNotesSource Source;
    B74::Setup Working;
    TArray<FString> Imported, Warnings, Stock;
    FString Notes, Problem;
    bool CanApply() const { return Source.IsSet() && Problem.IsEmpty(); }
};

bool ParseCars(const FString& Body, TArray<FCar>& Cars);
bool ParseCatalog(const FString& Body, const FString& CarId, FCatalog& Catalog);
FReview Review(const FCar& Car, const FSelection& Choice, const FString& Body);
FReview Original(const FChassisNotesSource& Source);
void MapSections(const FJsonObject& Setup, FReview& Result);
enum class EDrive { Unknown, TwoWheel, FourWheel };
EDrive DriveType(const FString& Description);

bool ValidId(const FString& Id);
FString VerificationRequest(const FString& Token);
FString VerificationToken(const FString& Link);
FString SessionCookie(const FString& Header);
bool ValidSession(const FString& Cookie, const FString& Base);
bool VerifiedEmailMatches(const FString& Body, const FString& SubmittedEmail);
}
