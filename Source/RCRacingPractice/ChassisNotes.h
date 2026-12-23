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

struct FCatalog
{
    TArray<FSummary> Setups;
    FString CurrentId;
    int32 CurrentSetupVersion = 0;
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
// An empty expected ID means the dedicated /current endpoint.
FReview Review(const FCar& Car, int32 CurrentSetupVersion, const FString& ExpectedId, const FString& Body);
FReview Original(const FChassisNotesSource& Source);
void MapSections(const FJsonObject& Setup, FReview& Result);

bool ValidId(const FString& Id);
bool VerificationPath(const FString& Link, const FString& Base, FString& Path);
bool ValidSession(const FString& Cookie, const FString& Base);
}
