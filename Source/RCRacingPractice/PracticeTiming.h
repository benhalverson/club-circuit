#pragma once

#include "CarpetLayout.h"
#include "PracticeTiming.generated.h"

USTRUCT()
struct FPracticeLap
{
    GENERATED_BODY()
    UPROPERTY() int32 Number = 0;
    UPROPERTY() double Start = 0;
    UPROPERTY() double Duration = 0;
    UPROPERTY() bool bValid = true;
    UPROPERTY() FString Reason;
    // Durations, including the last split to the finish. A cut can leave a prefix.
    UPROPERTY() TArray<double> SectorTimes;
    FString SectorSummary() const;
    bool HasValidTimes(int32 SectorCount) const;
};

USTRUCT()
struct FRecoveryEvent
{
    GENERATED_BODY()
    UPROPERTY() FString Action;
    UPROPERTY() double At = 0;
    UPROPERTY() double Delay = 0;
    UPROPERTY() FVector2D From = FVector2D::ZeroVector;
    UPROPERTY() FVector2D To = FVector2D::ZeroVector;
};

UCLASS()
class UPracticePreferences : public USaveGame
{
    GENERATED_BODY()
public:
    UPROPERTY() double MarshalDelay = 3.;
};

UCLASS()
class UPracticeRun : public USaveGame
{
    GENERATED_BODY()
public:
    // Existing slots may omit the version when it matched the class default.
    UPROPERTY() int32 Version = 2;
    UPROPERTY() FGuid Id;
    UPROPERTY() FGuid LayoutId;
    UPROPERTY() FString LayoutName;
    UPROPERTY() FString LayoutRevision;
    UPROPERTY() bool bReverse = false;
    UPROPERTY() int32 SectorCount = 0;
    UPROPERTY() FString Setup;
    UPROPERTY() TMap<FString, FString> SetupFields;
    UPROPERTY() FPracticeRange LapRange;
    UPROPERTY() FDateTime StartedUtc;
    UPROPERTY() FDateTime EndedUtc;
    UPROPERTY() double Duration = 0;
    UPROPERTY() double MarshalDelay = 3.;
    UPROPERTY() TArray<FPracticeLap> Laps;
    UPROPERTY() bool bInterruptedAtEnd = false;
    int32 CompletedCount() const { return Laps.Num() - (bInterruptedAtEnd && !Laps.IsEmpty() ? 1 : 0); }
    UPROPERTY() TArray<FRecoveryEvent> Recoveries;
    UPROPERTY() TArray<FRecoveryEvent> OutLapRecoveries;
    void RecordMarshal(double Elapsed, double SessionStart, FVector2D From, FVector2D To);

    void Begin(const FCarpetLayout& Layout, FString Identity);
    void CompleteLap(double Start, double Seconds, FString Reason = {}, TArray<double> SectorTimes = {});
    static FString SlotPrefix();
    static UPracticeRun* Read(const FString& RunSlot);
    FString Statistics() const;
    bool IsEnded() const { return EndedUtc.GetTicks()!=0; }
    FString Slot() const;
    FString Summary() const;
};

struct FPracticeSample
{
    double Time;
    FVector2D Position;
    double Speed;
};

struct FTimingLine
{
    FVector2D Center, Forward;
    FCarpetSection Line;
    double Key = 0;
    int32 EditorIndex = INDEX_NONE;
    TOptional<double> Crossing(FVector2D From, FVector2D To) const;
};

struct FTimingLoop : FTimingLine
{
    TArray<FTimingLine> Sectors;
    int32 OverlapCount = 0;
    static TOptional<FTimingLoop> Resolve(const FCarpetSketch& S, const FCarpetGeometry& G);
};

// The sketch supplies lap progress. The current layout supplies the white
// barriers, which can move independently of the sketch in the editor.
struct FPracticeCourse
{
    const FCarpetLayout& Layout;
    const FCarpetGeometry& Lane;
    bool OnCourse(FVector2D Position) const;
    bool NearBoundary(FVector2D Position, double Margin) const;
    bool CrossesRail(FVector2D From, FVector2D To) const;
    double NearestKey(FVector2D Position) const;
};

// All geometry and run object access stays on the game thread.
class FPracticeClock
{
public:
    void Start(const FTimingLoop& Loop, const FCarpetGeometry& Lane);
    void Step(FPracticeSample Sample, const FPracticeCourse& Course, UPracticeRun& Run);
    FString Status(double Elapsed, const UPracticeRun& Run) const;
    double LastTime = 0;
    double SessionStart = -1;
    void Finish(UPracticeRun& Run, double Elapsed) const;
    double TimedDuration(double Elapsed) const
    {
        return SessionStart < 0 ? 0. : FMath::Max(Elapsed, LastTime) - SessionStart;
    }
    double LapStart = -1;
    TOptional<FVector2D> LastOnCourse() const;
    void MarshalAt(FVector2D Position, const FPracticeCourse& Course, bool bReverse);
private:
    FTimingLoop Gate;
    TArray<double> Arc;
    TOptional<FPracticeSample> Previous;
    TOptional<FPracticeSample> BeforeExit;
    double ExitTravel = 0;
    double ExitStart = -1;
    double InvalidStart = -1;
    double PreviousArc = 0;
    double Travel = 0;
    bool bArmed = false;
    double LoopStation = 0;
    double RaceDirection = 1;
    TArray<double> SectorEnds;
    TArray<double> SectorTimes;
    double SectorStart = 0;
    bool bSkippedSector = false;
    FString MissedSector() const;
    FString InterruptionReason() const;
    void CrossLines(const FPracticeSample& From, const FPracticeSample& To, double Advance, UPracticeRun& Run);
    void CrossLoop(double Time, double Progress, UPracticeRun& Run);
    double Station(const FPracticeCourse& Course, FVector2D P) const;
    double StationAtKey(const FCarpetPathSamples& Path, double Key) const;
    double DistanceFromLoop(double AtStation) const;
    void Invalidate();
};
