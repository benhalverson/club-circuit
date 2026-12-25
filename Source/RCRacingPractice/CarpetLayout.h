#pragma once

#include "DriverStand.h"
#include "CarpetLayout.generated.h"

class USplineComponent;

enum class ECarpetPath : uint8 { Center, Left, Right };
constexpr double CmPerFoot = 30.48;

USTRUCT()
struct FEdgeHandle
{
    GENERATED_BODY()

    // Integer part identifies the center segment, fraction is its spline parameter.
    UPROPERTY() double Key = 0;
    // Centimeters along the tangent and toward the driver's right.
    UPROPERTY() FVector2D Local = FVector2D::ZeroVector;
};

USTRUCT()
struct FPracticeRange
{
    GENERATED_BODY()
    UPROPERTY() double Minimum = 11.;
    UPROPERTY() double Maximum = 240.;

    bool IsValid() const
    {
        return FMath::IsFinite(Minimum) && FMath::IsFinite(Maximum) && Minimum > 0 && Maximum >= Minimum;
    }
};

USTRUCT()
struct FCarpetSketch
{
    GENERATED_BODY()

    UPROPERTY() TArray<FVector2D> Center;
    UPROPERTY() TArray<FEdgeHandle> Left;
    UPROPERTY() TArray<FEdgeHandle> Right;
    UPROPERTY() FVector TangentScale = FVector(1.05, 1.05, 1.05);
    UPROPERTY() bool bClosed = false;
    UPROPERTY() bool bHasStart = false;
    UPROPERTY() FVector2D Start = FVector2D::ZeroVector;
    UPROPERTY() double Yaw = 0;
    UPROPERTY() bool bTimingLoop = false;
    UPROPERTY() bool bReverseLoop = false;
    UPROPERTY() double LoopKey = 0;
    // Stable editor indices. Resolve their race order relative to the main loop.
    UPROPERTY() TArray<double> SectorKeys;
    UPROPERTY() FPracticeRange LapRange;
    UPROPERTY() bool bHasSection = false;
    UPROPERTY() FVector2D SectionStart = FVector2D::ZeroVector;
    UPROPERTY() double SectionYaw = 0;

    void ClearLoop() { bTimingLoop = bReverseLoop = false; LoopKey = 0; SectorKeys.Reset(); }
    TArray<FEdgeHandle>& Edge(ECarpetPath Path) { return Path == ECarpetPath::Left ? Left : Right; }
    void InsertCenter(int32 Index, FVector2D Position, double Width, double Split = .5,
        TArrayView<struct FCarpetJump> Jumps = {});
    bool RemoveCenter(int32 Index, TArrayView<struct FCarpetJump> Jumps = {});
};

// Kind stays an IntProperty in v2 saves and the PlaceBarrier Blueprint node.
enum class EBarrierKind : int32 { FourFeet = 0, EightFeet = 1, Bend45 = 2, Bend90 = 3, Bend135 = 4, Dot = 5 };

// Surface coordinates survive edits to the length, width and heading of a ramp.
// The catalog piece itself keeps its real size.
USTRUCT()
struct FBarrierMount
{
    GENERATED_BODY()
    UPROPERTY() FGuid JumpId;
    UPROPERTY() int32 Surface = INDEX_NONE;
    UPROPERTY() FVector2D UV = FVector2D::ZeroVector;
    UPROPERTY() double RelativeYaw = 0;
    UPROPERTY() bool bMirror = false;
    // Derived from the current surface. Save only the anchor and heading.
    TArray<FVector2D> ProjectedRail;
};

USTRUCT(BlueprintType)
struct FCarpetBarrier
{
    GENERATED_BODY()
private:
    UPROPERTY(VisibleAnywhere, Category="Layout") int32 Kind = int32(EBarrierKind::FourFeet);

public:
    UPROPERTY(VisibleAnywhere, Category="Layout", meta=(IgnoreForMemberInitializationTest)) FGuid Id = FGuid::NewGuid();
    UPROPERTY(VisibleAnywhere, Category="Layout") FVector2D Position = FVector2D::ZeroVector;
    UPROPERTY(VisibleAnywhere, Category="Layout") double Yaw = 0;
    UPROPERTY(VisibleAnywhere, Category="Layout") bool bMirror = false;
    UPROPERTY() FBarrierMount Mount;

    bool IsMounted() const { return Mount.JumpId.IsValid(); }
    bool Configure(int32 Value, FVector2D Location, double Angle, bool bMirrored);
    bool IsValid() const;
    EBarrierKind Type() const { return EBarrierKind(Kind); }
    void SetType(EBarrierKind Value) { Kind = int32(Value); }
    bool IsDot() const { return Type() == EBarrierKind::Dot; }
    bool IsBend() const { return Type() >= EBarrierKind::Bend45 && Type() <= EBarrierKind::Bend135; }
    double Turn() const;
    double Length() const;
    FVector2D LocalPoint(double Fraction) const;
    FVector2D Point(double Fraction) const;
    TArray<FVector2D> Points() const;
};

UENUM(BlueprintType)
enum class ECarpetJumpType : uint8
{
    Double,
    DropOff,
    CornerTabletop
};

USTRUCT(BlueprintType)
struct FDropOffProfile
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double Width = 213.36;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double Length = 152.4;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double Rise = 12.7;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double Curvature = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") bool bRedFace = false;

    double Incline() const { return FMath::RadiansToDegrees(FMath::Atan2(Rise, Length)); }
};

USTRUCT(BlueprintType)
struct FCornerTabletopProfile
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") bool bRight = true;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double TurnDegrees = 90;
    // At 90 degrees these are the long and cross dimensions of a rectangular
    // deck. The exit edge pivots around its inside corner as the turn changes.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double DeckLength = 213.36;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double DeckWidth = 213.36;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double Height = 25.4;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double EntryLength = 121.92;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double EntryWidth = 182.88;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double EntryCurvature = .5;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double ExitLength = 152.4;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double ExitWidth = 182.88;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double ExitCurvature = .5;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") bool bInsideRail = true;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double RailInset = 7.62;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double RailStart = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double RailExtension = 7.62;

    double Side() const { return bRight ? 1. : -1.; }
    double Turn() const { return Side() * TurnDegrees; }
};

USTRUCT(BlueprintType)
struct FJumpProfile
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double TakeoffLength = 121.92;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double TakeoffHeight = 30.48;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double Curvature = .5;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double LipDegrees = 26;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double BackDegrees = 45;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double Gap = 182.88;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double LandingHeight = 25.4;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double FrontDegrees = 35;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double LandingLength = 152.4;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") double LandingCurvature = .5;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Jump") bool bRoundedLanding = false;

    double BackRun() const { return TakeoffHeight / FMath::Tan(FMath::DegreesToRadians(BackDegrees)); }
    double FrontRun() const { return LandingHeight / FMath::Tan(FMath::DegreesToRadians(FrontDegrees)); }
};

USTRUCT()
struct FJumpAttachment
{
    GENERATED_BODY()
    UPROPERTY() bool bAttached = false;
    UPROPERTY() double Key = 0;
    UPROPERTY() double RelativeYaw = 0;
};

USTRUCT()
struct FJumpApproach
{
    GENERATED_BODY()
    UPROPERTY() bool bSet = false;
    UPROPERTY() FVector2D Local = FVector2D::ZeroVector;
    UPROPERTY() double RelativeYaw = 0;
};

// Derived from the installed floor rails. Each row is longitudinal fraction,
// left and right coordinates in the unextended surface's local frame.
USTRUCT()
struct FJumpSides
{
    GENERATED_BODY()
    UPROPERTY(Transient) TArray<FVector> Rows;

    double WidthAtStart() const { return Rows[0].Z - Rows[0].Y; }
    double WidthAtEnd() const { return Rows.Last().Z - Rows.Last().Y; }
};

USTRUCT()
struct FCarpetJump
{
    GENERATED_BODY()
    UPROPERTY(meta=(IgnoreForMemberInitializationTest)) FGuid Id = FGuid::NewGuid();
    // Anchor at the center of the lip, or where the entry meets the deck.
    UPROPERTY(VisibleAnywhere, Category="Jump") FVector2D Position = FVector2D::ZeroVector;
    UPROPERTY(VisibleAnywhere, Category="Jump") double Yaw = 0;
    UPROPERTY(VisibleAnywhere, Category="Jump") ECarpetJumpType Type = ECarpetJumpType::Double;
    UPROPERTY(VisibleAnywhere, Category="Jump") double Width = 243.84;
    UPROPERTY(VisibleAnywhere, Category="Jump") FJumpProfile Profile;
    UPROPERTY(VisibleAnywhere, Category="Jump") FDropOffProfile Drop;
    UPROPERTY(VisibleAnywhere, Category="Jump") FCornerTabletopProfile Corner;
    UPROPERTY() FJumpAttachment Attachment;
    UPROPERTY() FJumpApproach Approach;
    // The editable width is a minimum. Never shrink through a blocking rail.
    UPROPERTY() bool bFillLane = false;
    UPROPERTY(Transient) TArray<FJumpSides> FittedSides;

    FVector2D World(FVector2D Local) const { return Position + Local.GetRotated(Yaw); }
    int32 SurfaceCount() const
    {
        if (Type == ECarpetJumpType::DropOff) return 1;
        return Type == ECarpetJumpType::CornerTabletop ? 3 : 2;
    }
    double EntryWidth() const
    {
        if (Type == ECarpetJumpType::DropOff) return Drop.Width;
        return Type == ECarpetJumpType::CornerTabletop ? Corner.EntryWidth : Width;
    }
    double EntryInsideFraction() const
    {
        return bFillLane && FittedSides.Num() == 3 ? FittedSides[0].Rows[0].Z : 1.;
    }
    double DeckLengthScale() const
    {
        return Corner.ExitWidth * FittedSides[2].WidthAtStart() / Corner.DeckLength;
    }
    bool InsideRailSegment(FVector2D& Start, FVector2D& End) const;
    FVector2D EndWidths() const
    {
        const double Exit = Type == ECarpetJumpType::CornerTabletop ? Corner.ExitWidth : EntryWidth();
        if (FittedSides.IsEmpty()) return {EntryWidth(),Exit};
        return {EntryWidth()*FittedSides[0].WidthAtStart(), Exit*FittedSides.Last().WidthAtEnd()};
    }
    FCarpetSketch Spawn() const;
};

USTRUCT()
struct FCarpetLayout
{
    GENERATED_BODY()

    static constexpr int32 CurrentVersion = 7;
    UPROPERTY() int32 Version = CurrentVersion;
    UPROPERTY(VisibleAnywhere, Category="Layout") FGuid Id;
    UPROPERTY(VisibleAnywhere, Category="Layout") FString Name;
    UPROPERTY() FVector2D Room = FVector2D(85, 40) * CmPerFoot;
    UPROPERTY() double Lane = 8 * CmPerFoot;
    UPROPERTY() FCarpetSketch Sketch;
    UPROPERTY() FStandSettings Stand;
    UPROPERTY(VisibleAnywhere, Category="Layout") TArray<FCarpetBarrier> Barriers;
    UPROPERTY() FString FittedEdges;
    UPROPERTY(VisibleAnywhere, Category="Layout") TArray<FCarpetJump> Jumps;
    // Keep the original serialized name for saved copies of the Nor-Cal preset.
    UPROPERTY() bool bNorCalWallRides = false;

    bool IsReadable() const;
    bool AnyInsideRail(TFunctionRef<bool(FVector2D, FVector2D)> Matches) const;
    static FCarpetLayout Demo();
    // Estimated from the photos with eight feet clear around the hairpin.
    inline static const FVector2D NorCalRoomFeet{91, 43.5};
    static FCarpetLayout NorCalCCW();
    static FCarpetLayout DoublePractice();
};

UCLASS()
class UCarpetLibrary : public USaveGame
{
    GENERATED_BODY()
public:
    UPROPERTY(VisibleAnywhere, Category="Layout") TArray<FCarpetLayout> Layouts;
    UPROPERTY(VisibleAnywhere, Category="Layout") int64 Revision = 0;

    static UCarpetLibrary* Read(const FString& Slot);
    bool Write(const FString& Slot, const FCarpetLayout& Layout) const;
};

// A subtree covers consecutive segments in spline order. Skip is the
// first node after that subtree, so a query needs no stack or allocation.
struct FCarpetSegmentBounds
{
    FBox2D Box;
    int32 First, End, Skip;
};

// Coordinates in cm relative to the floor center. Closed paths repeat the first
// sample at the end. Keys are in the corresponding Unreal spline's input space.
struct FCarpetPathSamples
{
    TArray<FVector2D> Handles;
    TArray<FVector2D> Points;
    TArray<double> Keys;
    TArray<FCarpetSegmentBounds> Bounds;
    double NearestKey(FVector2D Position, double& Distance) const;
};

struct FCarpetSection
{
    FVector2D Left, Right;
    double Width() const { return FVector2D::Distance(Left, Right); }
};

struct FCarpetGeometry
{
    FCarpetPathSamples Paths[3];
    TArray<FVector2D> Conflicts;
    FString Problem;
    bool bStartInside = false;

    const FCarpetPathSamples& Path(ECarpetPath Which) const { return Paths[int32(Which)]; }
    bool CanDrive() const { return Problem.IsEmpty() && bStartInside; }
    void Build(const FCarpetLayout& Layout, USplineComponent* Center, USplineComponent* Left, USplineComponent* Right);
    TOptional<FCarpetSection> Measure(double CenterKey) const;
    FVector2D ToLocal(double CenterKey, FVector2D Position) const;
    void InsertEdge(FCarpetSketch& Sketch, ECarpetPath Which, double EdgeKey, FVector2D Position) const;
    FVector2D Frame(double Key, FVector2D& Forward) const;
    bool OnCourse(FVector2D Point) const;
    bool InLane(FVector2D Point, bool bClosed) const;

private:
    friend class FCarpetGeometryTest;
    FVector2D HalfRoom = FVector2D::ZeroVector;
    double BankWidth = 0;
    TWeakObjectPtr<USplineComponent> Spine;
    void Validate(const FCarpetLayout& Layout);
};
