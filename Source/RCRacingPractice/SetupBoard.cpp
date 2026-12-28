#include "B74Board.h"
#include "B74Comparison.h"
#include "B74Presentation.h"
#include "CarpetEditor.h"
#include "CarpetOverlay.h"
#include "ChassisNotesPicker.h"
#include "Framework/Application/SlateApplication.h"
#include "StandOverlay.h"
#include "Algo/Find.h"
#include "Materials/MaterialInterface.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "InputKeyEventArgs.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
const FLinearColor BoardInk(.012f,.021f,.035f,.98f), BoardMint(.22f,.93f,.66f), Amber(1,.63f,.2f);
constexpr float BoardWidth=456.f;
constexpr float MarkerRadius=15.f;
const TCHAR* CornerNames[]={TEXT("FL"),TEXT("FR"),TEXT("RL"),TEXT("RR")};
struct FB74Page { int Index; EB74Group Group; };
constexpr FB74Page HardwarePages[]={
    {1,EB74Group::Power},{3,EB74Group::Tires},{4,EB74Group::Shocks},
    {5,EB74Group::Drive},{6,EB74Group::Geometry}
};
struct FB74GeometryTarget { const TCHAR* Letter; const TCHAR* Label; const TCHAR* Field; };
constexpr FB74GeometryTarget InnerLink[]={
    {TEXT("I"),TEXT("Inner link"),TEXT("Inner column")},
    {TEXT("I"),TEXT("Inner link"),TEXT("Inner hole")}
};
constexpr FB74GeometryTarget OuterLink{TEXT("O"),TEXT("Outer link"),TEXT("Outer hole")};
constexpr FB74GeometryTarget ArmBlocks[][2]={
    {{TEXT("A"),TEXT("A block"),TEXT("A out")},{TEXT("B"),TEXT("B block"),TEXT("B out")}},
    {{TEXT("C"),TEXT("C block"),TEXT("C out")},{TEXT("D"),TEXT("D block"),TEXT("D out")}}
};
constexpr FB74GeometryTarget RackBall{TEXT("R"),TEXT("Rack"),TEXT("Rack hole")};
constexpr FB74GeometryTarget PlateBall{TEXT("P"),TEXT("Steering plate"),TEXT("Plate stack mm")};
const FVector Bench(0,0,800);
FString PowerMarker(EB74Panel Panel,int Index)
{
    switch (Panel)
    {
    case EB74Panel::Motor: return TEXT("M");
    case EB74Panel::ESC: return TEXT("E");
    case EB74Panel::Servo: return TEXT("S");
    case EB74Panel::Battery: return TEXT("B");
    case EB74Panel::Ballast: return FString::FromInt(Index+1);
    default: return TEXT("");
    }
}
FText BoardLabel(const FString& S) { return FText::FromString(S); }
}

class SB74Board final : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SB74Board) {}
    SLATE_END_ARGS()
    TWeakObjectPtr<ACarpetEditor> Editor;
    TWeakObjectPtr<APlayerController> PC;
    TWeakObjectPtr<AActor> PreviousView, Stage;
    TWeakObjectPtr<ACameraActor> Camera;
    TWeakObjectPtr<UB74PresentationComponent> Hero;
    bool WasMovable=false, Shell=true;
    B74::Setup Draft;
    FChassisNotesSource Source;
    TSharedPtr<ChassisNotes::FClient> Chassis;
    TSharedPtr<SChassisNotesPicker> Picker;
    TSharedPtr<SWidget> BoardControls;
    B74::Reading Current,Previous;
    B74::SuspensionSetup Prior;
    FString Notice;
    int Axle=0,Side=0,Tool=0;
    const FB74GeometryTarget* GeoTarget=nullptr;
    TMap<FString,TWeakPtr<SWidget>> GeometryRows;
    int Page=0,Tile=0,Mode=0;
    EB74Panel Panel=EB74Panel::Gearing;
    TSharedPtr<SScrollBox> Scroll;
    TArray<TArray<FString>> ComparisonRows;
    FString DriveSummary;
    double Azimuth=-55,Elevation=31,Zoom=1;
    FVector Pan=FVector::ZeroVector;
    FVector2f ViewSize=FVector2f::ZeroVector;

    void BrowseChassisNotes(bool Original)
    {
        if (Picker || (Original && !Source.IsSet())) return;
        if (!Chassis) Chassis=MakeShared<ChassisNotes::FClient>();
        TWeakPtr<SB74Board> Weak=SharedThis(this);
        SAssignNew(Picker,SChassisNotesPicker,Chassis.ToSharedRef(),
            [Weak](const ChassisNotes::FReview* Import) {
                if (auto Board=Weak.Pin()) Board->ReturnToBoard(Import);
            },Original?&Source:nullptr);
        ChildSlot[Picker.ToSharedRef()];
        FSlateApplication::Get().SetKeyboardFocus(Picker);
    }

    void ReturnToBoard(const ChassisNotes::FReview* Import)
    {
        if (Import)
        {
            if (!Import->CanApply() || !ApplyPower(Import->Working)) return;
            Source=Import->Source;
            SelectPage(0);
            Notice=TEXT("Working copy applied · Save to keep it");
        }
        Chassis->Cancel();
        ChildSlot[BoardControls.ToSharedRef()];
        Picker.Reset();
        FSlateApplication::Get().SetKeyboardFocus(SharedThis(this));
    }

    void Refresh()
    {
        if (!Stage.IsValid()) return;
        Stage->SetActorLocationAndRotation(Bench+FVector(0,0,.1*Current.heave),
            FQuat::FindBetweenNormals(FVector(Current.pitch,Current.roll,1).GetSafeNormal(),FVector::UpVector));
        Hero->ShowPose(Current.pose,Draft.suspension,Shell);
        Hero->PlacePack(Draft.power);
    }

    void SelectPage(int Index)
    {
        Page=Index;
        if (Page==6) { Side=0; GeoTarget=nullptr; }
        if (Page==1 || Page==6) { Shell=false; Preset(4); }
        Notice.Reset();
        Refresh();
        if (Scroll) Scroll->ScrollToStart();
    }

    bool ChangePower(const FString& Name,const FString& Value,bool Pair=false)
    {
        auto Candidate=Draft;
        for (const auto& F:B74Fields(Candidate))
        {
            if (F.Key!=Name) continue;
            if (!F.Available(Candidate)) { Notice=TEXT("Not fitted"); return false; }
            if (!F.Assign(Value)) { Notice=TEXT("Invalid value for ")+Name; return false; }
            if (F.Panel==EB74Panel::Motor && F.Label)
            {
                TArray<double> Pasted;
                auto& Motor=Candidate.power.motor;
                B74Motor::CleanName(Motor,&Pasted);
                if (Pasted.ContainsByPredicate([&](double Wind){return Wind!=Motor.wind;}))
                {
                    Notice=TEXT("Edit Winding separately · currently ")+B74Motor::Winding(Motor.wind);
                    return false;
                }
            }
            if (Pair && F.Corner>=0)
            {
                const FString Other=FString(CornerNames[F.Corner^1])+Name.Mid(2);
                bool Applied=false;
                for (const auto& Mate:B74Fields(Candidate))
                    if (Mate.Key==Other) Applied=Mate.Assign(Value);
                if (!Applied) return false;
            }
            for (auto& W:Candidate.power.weights)
                if (F.Mount==&W.mount) W.x=FMath::Clamp(W.x,W.MinX(),W.MaxX());
            auto& B=Candidate.power.battery;
            if (F.Number==&B.cells) B.volts*=B.cells/Draft.power.battery.cells;
            if (B.volts/B.cells<2.5 || B.volts/B.cells>4.4)
            {
                Notice=TEXT("Use 2.5–4.4 volts per cell");
                return false;
            }
            return ApplyPower(Candidate);
        }
        return false;
    }

    bool ApplyPower(const B74::Setup& Candidate)
    {
        B74::Reading Next;
        if (!B74::Settle(Candidate,Next))
        {
            Notice=Page==6?TEXT("Cannot settle · Reduce offsets or check link lengths and shock travel"):TEXT("Check tile clearance, pack travel and suspension");
            return false;
        }
        Prior=Draft.suspension;
        Previous=Current;
        Current=Next;
        Draft=Candidate;
        Notice.Reset();
        Refresh();
        return true;
    }

    FString AlignmentReadout() const
    {
        const auto& Loads=Current.load;
        const double Total=Loads[0]+Loads[1]+Loads[2]+Loads[3];
        const double Cross=Total>0 ? 100.*(Loads[1]+Loads[2])/Total : 0.;
        const auto& Front=Current.pose.front;
        return FString::Printf(TEXT("At neutral (+ right)    FL %+.2f°    FR %+.2f°\nCross weight (FR + RL) %.1f%%    %s horn"),
            Front[0].yaw,Front[1].yaw,Cross,Draft.innerHole?TEXT("Inner"):TEXT("Outer"));
    }

    FString PowerReadout() const
    {
        const auto& P=Draft.power;
        const auto M=B74::Weigh(P);
        const auto& L=Current.load;
        double Front=100*(L[0]+L[1])/(M.grams*.0098),Left=100*(L[0]+L[2])/(M.grams*.0098);
        return FString::Printf(TEXT("%.0f / %.0f T    FDR %.3f    %.1f mm/rev\n%.0f wheel RPM · no load    %.0f g\nF/R %.2f / %.2f%%    L/R %.2f / %.2f%%\nCOM mm   X %.2f   Y %.2f   Z %.2f"),
            P.gear.spur,P.gear.pinion,P.gear.Ratio(),P.gear.Rollout(),B74::Powertrain::UnloadedWheelRPM(P),M.grams,
            Front,100-Front,Left,100-Left,M.center.x,M.center.y,M.center.z);
    }

    void Aim()
    {
        if (!Camera.IsValid() || !PC.IsValid()) return;
        auto Direction=FRotator(Elevation,Azimuth,0).Vector();
        int W,H;
        PC->GetViewportSize(W,H);
        // Center the car in the space beside the controls, using the panel's Slate units.
        const double PanelFraction=FMath::Min(.8,BoardWidth/double(ViewSize.X>0 ? ViewSize.X : FMath::Max(W,1)));
        double Span=Zoom*FMath::Max(52./(1.-PanelFraction),44.*W/FMath::Max(H,1));
        auto Rotation=(-Direction).Rotation();
        FVector Target=Bench+Pan+FVector(0,0,4.5)-Rotation.RotateVector(FVector::RightVector)*Span*PanelFraction*.5;
        Camera->GetCameraComponent()->SetFieldOfView(FMath::RadiansToDegrees(2*FMath::Atan(Span/180)));
        Camera->SetActorLocationAndRotation(Target+Direction*90,Rotation);
        if (PC->GetViewTarget()!=Camera.Get()) PC->SetViewTarget(Camera.Get());
        PC->UpdateCameraManager(0);
    }

    virtual void Tick(const FGeometry& G,double Now,float Delta) override
    {
        SCompoundWidget::Tick(G,Now,Delta);
        const FVector2f Size(G.GetLocalSize());
        if (!PC.IsValid() || !Camera.IsValid()) return;
        // A late stand update can replace the view after F3. Paused worlds
        // may also retain the old camera pose until explicitly refreshed.
        const auto* Manager=PC->PlayerCameraManager.Get();
        if (ViewSize!=Size || PC->GetViewTarget()!=Camera.Get() ||
            (Manager && !Manager->GetCameraLocation().Equals(Camera->GetActorLocation(),1.)))
        {
            ViewSize=Size;
            Aim();
        }
    }

    void Preset(int View)
    {
        Azimuth=View==1?0:View==2?180:View==0?-55:-90;
        Elevation=View==4?89.9:View==0?31:9;
        Pan=FVector::ZeroVector;
        Zoom=1;
        Aim();
    }

    bool Change(int A,int S,int Field,double Value,bool Relative)
    {
        if (Field<0 || Field>int(B74::Field::Toe)) return false;
        auto Next=Current;
        auto Before=Draft.suspension;
        if (!B74::Adjust(Draft,Next,A,S,B74::Field(Field),Value,Relative))
        {
            Notice=TEXT("Outside travel or adjustment limits");
            return false;
        }
        Prior=Before;
        Previous=Current;
        Current=Next;
        Notice=TEXT("Settled   /   4 tires on board");
        Refresh();
        return true;
    }

    FString Readout(int I) const
    {
        auto& A=Draft.suspension.corner[I];
        return FString::Printf(TEXT("%s  %.2f → %.2f mm   %+.2f → %+.2f°\n       Collar %+.2f mm    Link %.2f mm"),
            CornerNames[I],Previous.height[I],Current.height[I],Previous.camber[I],Current.camber[I],A.collar,A.length);
    }

    void Construct(const FArguments&,ACarpetEditor* Owner,APlayerController* Controller)
    {
        Editor=Owner;
        PC=Controller;
        Draft=LoadB74Setup(nullptr,&Source);
        if (Owner->Comparison->Current.Valid()) Mode=Owner->Comparison->Current.Mode;
        Prior=Draft.suspension;
        B74::Settle(Draft,Current);
        Previous=Current;
        auto Column=SNew(SVerticalBox);
        auto Add=[&](TSharedRef<SWidget> Widget,float Gap=3) {
            Column->AddSlot().AutoHeight().Padding(0,Gap)[Widget];
        };
        auto Text=[&](TFunction<FString()> Get,FLinearColor Color,int Size=16) {
            Add(SNew(STextBlock).Text_Lambda([Get]{return BoardLabel(Get());})
                .Font(FCoreStyle::GetDefaultFontStyle("Bold",Size)).ColorAndOpacity(Color).AutoWrapText(true));
        };
        auto Row=[&]() { auto Box=SNew(SHorizontalBox); Add(Box); return Box; };
        auto Button=[](TSharedRef<SHorizontalBox> Box,FString Name,TFunction<void()> Act,TFunction<bool()> Selected={},float SlotWeight=1.f) {
            auto Control=SNew(SButton)
                .HAlign(HAlign_Center).ContentPadding(FMargin(3,5))
                .ButtonColorAndOpacity_Lambda([Selected]{return FSlateColor(Selected && Selected()?BoardMint:FLinearColor::White);})
                .OnClicked_Lambda([Act]{Act();return FReply::Handled();})
                [SNew(STextBlock).Text(BoardLabel(Name)).Font(FCoreStyle::GetDefaultFontStyle("Bold",15))];
            Box->AddSlot().FillWidth(SlotWeight).Padding(1,0)[Control];
            return Control;
        };
        Text([] {return TEXT("B74.2    /    SETUP BOARD");},BoardMint,22);
        Button(Row(),TEXT("Load from ChassisNotes"),[this]{BrowseChassisNotes(false);})->SetTag(TEXT("ChassisNotesOpen"));
        auto Original=Row();
        Original->SetVisibility(TAttribute<EVisibility>::CreateLambda([this]{
            return Source.IsSet()?EVisibility::Visible:EVisibility::Collapsed;
        }));
        Original->AddSlot().FillWidth(1.8f).VAlign(VAlign_Center)[SNew(STextBlock)
            .Text_Lambda([this]{return BoardLabel(Source.Label());}).ColorAndOpacity(BoardMint)
            .Font(FCoreStyle::GetDefaultFontStyle("Regular",14)).AutoWrapText(true)];
        Button(Original,TEXT("View source"),[this]{BrowseChassisNotes(true);})->SetTag(TEXT("ChassisNotesOriginal"));
        auto Tabs=Row();
        Button(Tabs,TEXT("Suspension"),[this]{SelectPage(0);},[this]{return Page==0;},1.6f);
        Button(Tabs,TEXT("Power"),[this]{SelectPage(1);},[this]{return Page==1;});
        Button(Tabs,TEXT("Tires"),[this]{SelectPage(3);},[this]{return Page==3;});
        Button(Tabs,TEXT("Test"),[this]{SelectPage(2);},[this]{return Page==2;});
        auto HardwareTabs=Row();
        Button(HardwareTabs,TEXT("Shocks"),[this]{SelectPage(4);},[this]{return Page==4;});
        Button(HardwareTabs,TEXT("Drivetrain"),[this]{SelectPage(5);},[this]{return Page==5;});
        Button(HardwareTabs,TEXT("Geometry"),[this]{SelectPage(6);},[this]{return Page==6;});
        auto RootColumn=Column;
        auto Section=[&](int Index) {
            Column=SNew(SVerticalBox);
            RootColumn->AddSlot().AutoHeight()[SNew(SBox).Visibility_Lambda([this,Index]{
                return (Index==-1?Page!=2:Page==Index)?EVisibility::Visible:EVisibility::Collapsed;
            })[Column]];
        };
        Section(-1);
        auto Views=Row();
        const TCHAR* Names[]={TEXT("Orbit"),TEXT("Front"),TEXT("Rear"),TEXT("Side"),TEXT("Top")};
        for (int I=0;I<5;++I) Button(Views,Names[I],[this,I]{Preset(I);});
        auto Cover=Row();
        Button(Cover,TEXT("Body on"),[this]{Shell=true;Refresh();},[this]{return Shell;});
        Button(Cover,TEXT("Body off"),[this]{Shell=false;Refresh();},[this]{return !Shell;});
        Text([this] {
            if (Page==6) return TEXT("Select I / O for inner / outer links, R / P for rack / plate, A–D for arm mounts.");
            if (Page==5) return TEXT("Oil 1K–200K · Enter 12.5 or 12.5K. ? = unknown (stock split / torque). Coupling is provisional.");
            if (Page==4) return TEXT("Simulated rates and damping · Inspect mounts with body off. Adjust collars or target height in Suspension.");
            if (Page==3) return TEXT("Select a tire for each axle. The 3D tread is illustrative.");
            return Page?TEXT("Select a marker · Drag B or a tile up to move forward"):TEXT("Drag to orbit · Right-drag to pan\nScroll to zoom · Drag a collar or link to adjust");
        },FLinearColor(.74f,.83f,.92f),14);
        Section(0);
        auto Axles=Row();
        auto Sides=Row();
        for (int I=0;I<2;++I) Button(Axles,I?TEXT("Rear"):TEXT("Front"),[this,I]{Axle=I;},[this,I]{return Axle==I;});
        const TCHAR* Options[]={TEXT("Both"),TEXT("Left"),TEXT("Right")};
        for (int I=0;I<3;++I) Button(Sides,Options[I],[this,I]{Side=I;},[this,I]{return Side==I;});
        Text([]{return TEXT("FRONT INNER STUDS    /    S");},BoardMint);
        auto Holes=Row();
        const TCHAR* HoleNames[]={TEXT("Top"),TEXT("Middle"),TEXT("Bottom")};
        for (int I=0;I<3;++I)
            Button(Holes,HoleNames[I],[this,I]{Axle=0;Tool=2;Change(0,Side,4,I,false);},[this,I]{
                const auto* M=Draft.suspension.front;
                return (Side==2 || M[0].hole==I) && (Side==1 || M[1].hole==I);
            });
        auto Washers=Row();
        for (int Sign:{-1,1}) Button(Washers,Sign<0?TEXT("− 1 mm spacer"):TEXT("+ 1 mm spacer"),[this,Sign]{
            Axle=0;Tool=2;Change(0,Side,5,Sign,true);
        });
        Text([this]{
            auto SideText=[&](int I){
                auto A=Prior.front[I],B=Draft.suspension.front[I];
                return FString::Printf(TEXT("%s  H%d → H%d  %d → %d mm"),CornerNames[I],A.hole+1,B.hole+1,A.washers,B.washers);
            };
            return SideText(0)+TEXT("     ")+SideText(1);
        },FLinearColor::White,14);
        Text([] {return TEXT("TARGETS AND ADJUSTERS");},BoardMint);
        using B74::Field;
        struct FAdjuster { Field Parameter; const TCHAR* Label; };
        const FAdjuster Adjusters[]={{Field::Height,TEXT("Ride height (mm)")},{Field::Camber,TEXT("Camber  °")},
            {Field::Toe,TEXT("Toe  °  (+ in)")},{Field::Collar,TEXT("Collar  mm")},{Field::Length,TEXT("Link  mm")}};
        for (const auto& Adjuster:Adjusters)
        {
            const int I=int(Adjuster.Parameter);
            auto Box=Row();
            Box->AddSlot().VAlign(VAlign_Center).FillWidth(2.9)[SNew(STextBlock).Text(BoardLabel(Adjuster.Label))
                .Font(FCoreStyle::GetDefaultFontStyle("Bold",16))
                .ColorAndOpacity_Lambda([this,I]{return FSlateColor(I==Tool?Amber:FLinearColor::White);})];
            Box->AddSlot().FillWidth(1.7)[SNew(SEditableTextBox).Text_Lambda([this,I]{
                int Index=Axle*2+(Side==2);
                auto Value=[&](int J){
                    const auto& A=Draft.suspension.corner[J];
                    if (I==int(Field::Toe)) return Current.Toe(J);
                    return I==0?A.collar:I==1?A.length:I==2?Current.height[J]:Current.camber[J];
                };
                if (!Side && FMath::Abs(Value(Index)-Value(Index+1))>.005) return BoardLabel(TEXT("Mixed"));
                return BoardLabel(FString::Printf(TEXT("%.2f"),Value(Index)));
            })
                .Font(FCoreStyle::GetDefaultFontStyle("Bold",17))
                .SelectAllTextWhenFocused(true).OnTextCommitted_Lambda([this,I](const FText& T,ETextCommit::Type How){
                    if (How!=ETextCommit::OnEnter) return;
                    double V;
                    if (LexTryParseString(V,*T.ToString()) && T.ToString().IsNumeric()) Change(Axle,Side,I,V,false);
                    else Notice=TEXT("Enter a number and press Enter");
                })];
            for (int Sign:{-1,1}) Button(Box,Sign<0?TEXT("−"):TEXT("+"),[this,I,Sign]{
                if (I!=int(Field::Toe)) Tool=I%2;
                Change(Axle,Side,I,Sign*(I==1?.05:.1),true);
            });
        }
        Text([] {return TEXT("RIDE HEIGHT & CAMBER  /  BEFORE → AFTER");},BoardMint,15);
        for (int I=0;I<4;++I) Text([this,I]{return Readout(I);},FLinearColor::White);
        auto Reset=Row();
        Button(Reset,TEXT("Settle"),[this]{B74::Settle(Draft,Current);Refresh();});
        Button(Reset,TEXT("Fusion reset"),[this]{
            Previous=Current;
            Prior=Draft.suspension;
            Draft.suspension={};
            B74::Settle(Draft,Current);
            Notice.Reset();
            Refresh();
        });
        Section(1);
        Text([]{return TEXT("POWER & ELECTRONICS");},BoardMint,18);
        Text([this]{return B74Motor::Label(Draft.power.motor);},BoardMint,17);
        const TCHAR* Panels[]={TEXT("Radio"),TEXT("Servo"),TEXT("ESC"),TEXT("Motor"),TEXT("Gearing"),TEXT("Battery"),TEXT("Ballast")};
        auto Components=Row();
        for (int I=0;I<7;++I)
        {
            if (I==4) Components=Row();
            auto Tab=Button(Components,Panels[I],[this,I]{Panel=EB74Panel(I);},[this,I]{return int(Panel)==I;});
            if (EB74Panel(I)==EB74Panel::Motor) Tab->SetTag(TEXT("BoardMotor"));
        }
        Text([this]{
            switch (Panel)
            {
            case EB74Panel::Radio:return TEXT("Local EPA only · Set Flysky EPA, D/R and expo on the transmitter.");
            case EB74Panel::Servo:return TEXT("PTK-7819-BK · Independent servo supply");
            case EB74Panel::ESC:return TEXT("? = unknown · Effective defaults in brackets. Enter ? to reset.");
            case EB74Panel::Motor:return TEXT("Base RPM and torque use the stock curve at 30° and 7.4 V.");
            case EB74Panel::Battery:return TEXT("95.8 × 46.5 × 19.8 mm · −4.10 to +0.88 mm\n? = unknown · Electrical values provisional");
            case EB74Panel::Ballast:return Draft.power.weights[Tile].mount==B74::Mount::Chassis?
                TEXT("Left chassis pad · ±6 mm · 1–10 g\nSpace tiles at least 12 mm apart"):
                TEXT("Pack · −40 to +22 mm from center · 1–10 g\nSpace tiles at least 12 mm apart");
            default:return TEXT("Representative gear meshes · Set center drive on Drivetrain");
            }
        },Amber,14);
        auto PowerColumn=Column;
        auto EditField=[&](FB74Field F,TSharedRef<SHorizontalBox> Line) {
            FString Caption=F.Caption();
            if (F.Fallback>=0) Caption+=FString::Printf(TEXT(" [%.0f]"),F.Fallback);
            Line->AddSlot().FillWidth(4.6f).VAlign(VAlign_Center)[SNew(STextBlock).Text(BoardLabel(Caption))
                .Font(FCoreStyle::GetDefaultFontStyle("Bold",14)).ColorAndOpacity(FLinearColor::White)];
            Line->AddSlot().FillWidth(F.Label?6.f:2.6f)[SNew(SEditableTextBox)
                .Font(FCoreStyle::GetDefaultFontStyle("Bold",15)).SelectAllTextWhenFocused(true)
                .Text_Lambda([F]{return BoardLabel(F.Value());})
                .OnTextCommitted_Lambda([this,F](const FText& Value,ETextCommit::Type How){
                    if (How!=ETextCommit::OnCleared && (Value.ToString()!=F.Value() || (F.Corner>=0 && !Side && How==ETextCommit::OnEnter))) ChangePower(F.Key,Value.ToString(),!Side);
                })];
            if (F.Number || F.Stud) for (int Sign:{-1,1}) Button(Line,Sign<0?TEXT("−"):TEXT("+"),[this,F,Sign]{
                double Start=F.Stud?*F.Stud:*F.Number;
                if (Start==-1 && F.Fallback>=-1) Start=FMath::Max(F.Fallback,F.Min);
                if (Start==0 && F.Group()==EB74Group::Shocks)
                {
                    const int End=F.Panel==EB74Panel::RearShock;
                    if (F.Number==&Draft.suspension.shocks[End].rate) Start=B74::AutoRate(2*End);
                }
                double Next=FMath::Clamp(Start+F.Step*Sign,F.Min,F.Max);
                ChangePower(F.Key,FString::Printf(TEXT("%.15g"),Next),!Side);
            });
        };
        auto FieldsForPage=B74Fields(Draft);
        for (int I=0;I<7;++I)
        {
            auto Group=EB74Panel(I);
            Column=SNew(SVerticalBox);
            PowerColumn->AddSlot().AutoHeight()[SNew(SBox).Visibility_Lambda([this,Group]{
                return Group==Panel?EVisibility::Visible:EVisibility::Collapsed;
            })[Column]];
            if (Group==EB74Panel::Servo)
            {
                auto Horn=Row();
                for (bool Inner:{false,true}) Button(Horn,Inner?TEXT("Inner"):TEXT("Outer"),[this,Inner]{
                    auto Candidate=Draft; Candidate.innerHole=Inner; ApplyPower(Candidate);
                },[this,Inner]{return Draft.innerHole==Inner;});
            }
            if (Group==EB74Panel::Ballast)
            {
                auto Tiles=Row();
                for (int N=0;N<4;++N) Button(Tiles,FString::FromInt(N+1),[this,N]{Tile=N;},[this,N]{return Tile==N;});
                auto Actions=Row();
                Button(Actions,TEXT("Add 5 g"),[this]{
                    auto& Weights=Draft.power.weights;
                    for (int N=0;N<4;++N)
                    {
                        if (Weights[N].grams) continue;
                        auto Trial=Draft;
                        for (int X=B74::Ballast::Rear;X<=B74::Ballast::Front;++X)
                        {
                            Trial.power.weights[N]={5,double(X)};
                            if (!Trial.power.Fits()) continue;
                            Tile=N;
                            ApplyPower(Trial);
                            return;
                        }
                    }
                    Notice=TEXT("No free tile position");
                });
                Button(Actions,TEXT("Remove"),[this]{ChangePower(FString::Printf(TEXT("Tile %d g"),Tile+1),TEXT("0"));});
                auto Mounts=Row();
                for (int N:{0,1}) Button(Mounts,N?TEXT("Left chassis"):TEXT("Pack"),[this,N]{
                    ChangePower(FString::Printf(TEXT("Tile %d chassis"),Tile+1),FString::FromInt(N));
                },[this,N]{return int(Draft.power.weights[Tile].mount)==N;});
            }
            int TileField=0;
            for (auto F:FieldsForPage)
            {
                if (F.Panel!=Group) continue;
                if (F.Mount) continue;
                auto Line=Row();
                if (Group==EB74Panel::Ballast)
                    Line->SetVisibility(TAttribute<EVisibility>::CreateLambda([this,N=TileField++/2]{
                        return N==Tile?EVisibility::Visible:EVisibility::Collapsed;
                    }));
                EditField(F,Line);
            }
            if (Group==EB74Panel::Battery)
                Button(Row(),TEXT("Fusion position"),[this]{ChangePower(TEXT("Offset mm"),TEXT("0"));});
        }
        Column=PowerColumn;
        Text([this]{return PowerReadout();},BoardMint,15);
        for (int I=0;I<4;++I) Text([this,I]{
            return FString::Printf(TEXT("%s   %.1f g    %.2f mm    %+.2f°"),CornerNames[I],Current.load[I]/.0098,Current.height[I],Current.camber[I]);
        },FLinearColor::White,15);
        Section(3);
        auto TireAxles=Row();
        for (int I=0;I<2;++I) Button(TireAxles,I?TEXT("Rear"):TEXT("Front"),
            [this,I]{Axle=I;},[this,I]{return Axle==I;});
        Text([]{return TEXT("Carpet response is provisional. Firm overrides the listed compound for this axle.");},Amber,14);
        auto Sets=Row();
        for (int I=0;I<2;++I)
        {
            Button(Sets,I?TEXT("Save pair B"):TEXT("Save pair A"),[this,I]{Editor->TireSet(I,true);});
            Button(Sets,I?TEXT("Load B"):TEXT("Load A"),[this,I]{Editor->TireSet(I,false);});
        }
        auto TireColumn=Column;
        for (int I=0;I<2;++I)
        {
            Column=SNew(SVerticalBox);
            TireColumn->AddSlot().AutoHeight()[SNew(SBox).Visibility_Lambda([this,I]{
                return Axle==I?EVisibility::Visible:EVisibility::Collapsed;
            })[Column]];
            for (const auto& F:FieldsForPage)
            {
                if (F.Panel!=(I?EB74Panel::RearTires:EB74Panel::FrontTires)) continue;
                Text([Key=F.Key]{return Key;},BoardMint,15);
                auto Line=Row();
                int Count=0;
                for (const auto& Option:F.Options)
                {
                    if (Count && Count%(F.Pattern?1:2)==0) Line=Row();
                    ++Count;
                    Button(Line,Option.Name,[this,Key=F.Key,Name=Option.Name]{ChangePower(Key,Name);},
                        [F,Name=Option.Name]{return F.Value()==Name;});
                }
            }
        }
        auto Packages=[&](int Index) {
            auto Slots=Row();
            for (int I:{0,1})
            {
                Button(Slots,I?TEXT("Save B"):TEXT("Save A"),[this,I,Index]{Editor->PackageSet(Index,I,true);});
                Button(Slots,I?TEXT("Load B"):TEXT("Load A"),[this,I,Index]{Editor->PackageSet(Index,I,false);});
            }
        };
        Section(4);
        Packages(4);
        Text([Report=Owner->LandingReport()]{return Report.IsEmpty()?FString(TEXT("Jumps → Test jump · End Run 1.5 s after landing to compare.")):Report;},Amber,14);
        auto Ends=Row();
        for (int I:{0,1}) Button(Ends,I?TEXT("Rear"):TEXT("Front"),[this,I]{Axle=I;},[this,I]{return Axle==I;});
        Button(Ends,TEXT("Reset both"),[this]{
            auto Trial=Draft;
            for (int I:{0,1}) Trial.suspension.shocks[I]=B74::Shock::Stock(I!=0);
            ApplyPower(Trial);
        });
        for (int I=0;I<4;++I) Text([this,I]{return Readout(I);},FLinearColor::White,14);
        Text([this]{
            const int I=2*Axle;
            auto Range=B74::Limits(I,Draft.suspension.shocks[Axle],&Draft.suspension);
            return FString::Printf(TEXT("Left wheel · droop %.2f / bump %.2f mm"),Current.travel[I]-Range.low,Range.high-Current.travel[I]);
        },BoardMint,14);
        for (auto F:FieldsForPage) if (F.Group()==EB74Group::Shocks)
        {
            auto Line=Row();
            Line->SetVisibility(TAttribute<EVisibility>::CreateLambda([this,Rear=F.Panel==EB74Panel::RearShock]{
                return Axle==int(Rear)?EVisibility::Visible:EVisibility::Collapsed;
            }));
            EditField(F,Line);
        }
        Section(6);
        Packages(6);
        auto GeoPresets=Row();
        for (bool Island:{false,true})
            Button(GeoPresets,Island?TEXT("Island 2024"):TEXT("Fusion geometry"),[this,Island]{
                if (Editor.IsValid()) Editor->PreviewGeometry(Island);
            });
        Button(Row(),TEXT("Set 11 mm ride · −2° camber · 0° front toe"),[this]{
            if (Editor.IsValid()) Editor->MatchIslandAlignment();
        });
        auto GeoEnds=Row();
        for (int I:{0,1}) Button(GeoEnds,I?TEXT("Rear"):TEXT("Front"),[this,I]{Axle=I;GeoTarget=nullptr;},[this,I]{return Axle==I;});
        auto GeoSides=Row();
        for (int I=0;I<3;++I) Button(GeoSides,Options[I],[this,I]{Side=I;},[this,I]{return Side==I;});
        Text([this]{
            const int L=2*Axle,R=L+1;
            auto Summary=[&](const B74::Reading& Reading,const B74::SuspensionSetup& S){
                const auto& P=Reading.pose;
                auto Span=[&](int I){return (P.Wheel(I).center.x+P.Wheel(I+1).center.x)*.5;};
                const double Track=P.Wheel(R).center.y-P.Wheel(L).center.y;
                const double RC=(B74::Reaction(L,S,P.Wheel(L)).centerHeight+B74::Reaction(R,S,P.Wheel(R)).centerHeight)*.5;
                FString Line=FString::Printf(TEXT("WB %.2f   Track %.2f mm\nRoll center %.2f mm   Toe %+.2f° / %+.2f°"),
                    Span(0)-Span(2),Track,RC,Reading.Toe(L),Reading.Toe(R));
                Line+=FString::Printf(TEXT("\nOuter shaft joint %.1f° / %.1f°"),
                    B74::FittedShaft(L,S,P.Wheel(L)).JointDegrees(),B74::FittedShaft(R,S,P.Wheel(R)).JointDegrees());
                if (!Axle)
                {
                    auto Caster=[&](int I){
                        auto Axis=P.front[I].steer.axis;
                        return std::atan2(-Axis.x,Axis.z)/B74::Rad;
                    };
                    Line+=FString::Printf(TEXT("\nCaster %.1f° / %.1f°"),Caster(0),Caster(1));
                }
                return Line;
            };
            return TEXT("Before · ")+Summary(Previous,Prior)+TEXT("\nNow · ")+Summary(Current,Draft.suspension);
        },BoardMint,14);
        for (int I:{0,1}) Text([this,I]{return Readout(2*Axle+I);},FLinearColor::White,14);
        Text([]{return TEXT("Both shows left values and sets both sides. Positive toe points in. Positive inserts move out or up. Bar 0 off, ? stock. Enter arm drop and tower lift separately from part IDs. Joint angles and rates are estimates.");},Amber,14);
        // Source part shortcuts from the same preset used for the complete
        // build. Keep free text for hardware outside the reference catalog.
        B74::Setup ReferenceCar;
        ReferenceCar.suspension.IslandGeometry();
        TMap<FString,FString> ReferenceParts;
        for (const auto& Field:B74Fields(ReferenceCar))
            if (Field.Group()==EB74Group::Geometry && Field.Label)
                ReferenceParts.Add(Field.Key,Field.Value());
        for (auto F:FieldsForPage)
        {
            if (F.Group()!=EB74Group::Geometry) continue;
            auto Line=Row();
            Line->SetVisibility(TAttribute<EVisibility>::CreateLambda([this,F]{
                const bool Rear=F.Panel==EB74Panel::RearGeometry;
                const bool Show=Axle==int(Rear) && (F.Corner<0 || F.Corner%2==int(Side==2));
                return Show?EVisibility::Visible:EVisibility::Collapsed;
            }));
            GeometryRows.Add(F.Key,Line);
            if (F.Flag)
            {
                Line->AddSlot().VAlign(VAlign_Center)[SNew(STextBlock).Text(BoardLabel(F.Caption()))];
                for (auto Choice:F.Options)
                    Button(Line,Choice.Name,[this,F,Choice]{ChangePower(F.Key,Choice.Name,!Side);},
                        [F,Choice]{return F.Value()==Choice.Name;});
            }
            else
            {
                EditField(F,Line);
                if (F.Label)
                {
                    const auto Part=ReferenceParts.FindRef(F.Key);
                    const bool Shaft=F.Key.EndsWith(TEXT("axle type"));
                    if (Shaft || Part!=TEXT("Kit"))
                    {
                        auto Choices=Row();
                        Choices->SetVisibility(TAttribute<EVisibility>::CreateLambda([this,F]{
                            return Axle==int(F.Panel==EB74Panel::RearGeometry)?EVisibility::Visible:EVisibility::Collapsed;
                        }));
                        for (auto Option:{FString(Shaft?TEXT("CVA"):TEXT("Kit")),Shaft?FString(TEXT("DCV")):Part})
                            Button(Choices,Option,[this,F,Option]{ChangePower(F.Key,Option);},
                                [F,Option]{return F.Value()==Option;});
                    }
                }
            }
        }
        DriveSummary=Owner->Comparison->DriveReport();
        Text([this]{return DriveSummary;},Amber,14);
        Section(5);
        Packages(5);
        Text([this]{return DriveSummary;},Amber,14);
        Text([this]{return Draft.drivetrain.CenterDiff()?TEXT("Slipper · N/A"):TEXT("Center differential · N/A");},BoardMint,14);
        for (auto F:FieldsForPage)
        {
            if (F.Group()!=EB74Group::Drive) continue;
            auto Visible=TAttribute<EVisibility>::CreateLambda([this,F]{
                return F.Available(Draft)?EVisibility::Visible:EVisibility::Collapsed;
            });
            auto Line=Row();
            Line->SetVisibility(Visible);
            if (F.Options.Num())
            {
                Line->AddSlot().AutoWidth().VAlign(VAlign_Center)[SNew(STextBlock).Text(BoardLabel(F.Key))];
                for (auto Choice:F.Options)
                    Button(Line,Choice.Name,[this,F,Choice]{ChangePower(F.Key,Choice.Name);},
                        [F,Choice]{return F.Value()==Choice.Name;});
            }
            else EditField(F,Line);
            if (F.OilK)
            {
                int Count=0;
                for (int K:{1,2,3,5,7,10,15,20,25,30,40,50,60,75,80,100,150,200})
                {
                    if (Count++%6==0) { Line=Row(); Line->SetVisibility(Visible); }
                    auto Label=FString::Printf(TEXT("%dK"),K);
                    Button(Line,Label,[this,F,Label]{ChangePower(F.Key,Label);},[F,K]{return *F.Number==K;});
                }
            }
        }
        Section(2);
        Text([]{return TEXT("POWERTRAIN TEST    /    NOR-CAL");},BoardMint,17);
        auto Tests=Row();
        const TCHAR* Modes[]={TEXT("Accel"),TEXT("Brake"),TEXT("Coast")};
        for (int I=0;I<3;++I) Button(Tests,Modes[I],[this,I]{Mode=I;},[this,I]{return Mode==I;});
        Text([this]{return Mode==B74::Coast?
            TEXT("Save and launch. Auto coast at 7 m. Use light throttle to stop before the end wall."):
            TEXT("Save and launch from rest. Drive straight to 10 m. Brake test applies the brake at 7 m.");},FLinearColor::White,14);
        auto Actions=Row();
        Button(Actions,TEXT("Start / Repeat Pass"),[this]{
            if (Editor.IsValid()) Editor->PowertrainTest(Mode);
        });
        Button(Actions,TEXT("Edit Setup"),[this]{SelectPage(1);});
        Text([this]{return AlignmentReadout();},BoardMint,14);
        Button(Row(),TEXT("Preview factory alignment"),[this]{
            if (ApplyPower(B74::FactoryAlignment(Draft)))
                Notice=TEXT("Factory alignment in draft. Cancel to discard.");
        });
        Text([]{return TEXT("Resets collars, camber link lengths, toe trim and front inner studs. Uses the outer horn. Keeps the remaining geometry. Starting a pass saves this draft.");},FLinearColor::White,14);
        Button(Row(),TEXT("Clear Comparison"),[this]{
            if (!Editor->Comparison->Clear()) Notice=TEXT("Could not clear saved comparison");
            else
            {
                ComparisonRows=Editor->Comparison->Rows();
                DriveSummary=Editor->Comparison->DriveReport();
                Notice=TEXT("Comparison cleared");
            }
        });
        ComparisonRows=Owner->Comparison->Rows();
        for (int J=0;J<ComparisonRows.Num();++J)
        {
            auto Line=Row();
            for (int I=0;I<4;++I)
                Line->AddSlot().FillWidth(I==0?1.55f:1.f).HAlign(I?HAlign_Right:HAlign_Left)
                [SNew(STextBlock).Text_Lambda([this,J,I]{return BoardLabel(ComparisonRows[J][I]);}).Font(FCoreStyle::GetDefaultFontStyle("Bold",14))
                    .ColorAndOpacity(I==2?BoardMint:FLinearColor::White)];
        }
        Text([this]{return Editor.IsValid()?Editor->Comparison->Notes():FString();},Amber,14);
        Column=RootColumn;
        auto Exit=SNew(SHorizontalBox);
        Button(Exit,TEXT("Cancel"),[this]{if (Editor.IsValid()) Editor->CloseBoard(false);},{},.8f);
        const bool Ready=Owner->StartReady();
        if (!Owner->Stand)
            Button(Exit,TEXT("Save Setup"),[this]{
                if (Editor.IsValid()) Editor->FinishBoard(ACarpetEditor::EBoardExit::Save);
            },[Ready]{return !Ready;});
        if (Ready || Owner->Stand)
            Button(Exit,TEXT("Save & Drive"),[this]{if (Editor.IsValid()) Editor->CloseBoard(true);},[]{return true;},1.15f);
        BoardControls=SNew(SBox).HAlign(HAlign_Left)[SNew(SBox).WidthOverride(BoardWidth)
            [SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(BoardInk).Padding(15)
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().FillHeight(1)
                    [SAssignNew(Scroll,SScrollBox).ConsumeMouseWheel(EConsumeMouseWheel::Always)+SScrollBox::Slot()[Column]]
                    + SVerticalBox::Slot().AutoHeight().Padding(0,8)
                    [SNew(STextBlock).Text_Lambda([this]{
                        return BoardLabel(Notice.IsEmpty()?FString::Printf(TEXT("Provisional mass   /   %.0f g"),B74::Weigh(Draft.power).grams):Notice);
                    }).Font(FCoreStyle::GetDefaultFontStyle("Bold",16)).ColorAndOpacity(Amber).AutoWrapText(true)]
                    + SVerticalBox::Slot().AutoHeight()[Exit]
                ]]];
        ChildSlot[BoardControls.ToSharedRef()];
    }

    virtual bool SupportsKeyboardFocus() const override { return true; }
    virtual FReply OnKeyDown(const FGeometry&,const FKeyEvent& Event) override
    {
        if (Event.GetKey()==EKeys::F3 && !Event.IsRepeat() && Editor.IsValid()) Editor->CloseBoard(false);
        return FReply::Handled();
    }

    struct FMarker { FVector2f Anchor,Screen; int Corner,Kind; const FB74GeometryTarget* Geometry=nullptr; };
    TArray<FMarker> Markers(const FGeometry& G) const
    {
        TArray<FMarker> Result;
        if (Picker) return Result;
        if (!PC.IsValid() || !Stage.IsValid()) return Result;
        int W,H;
        PC->GetViewportSize(W,H);
        if (!W || !H || (Page>=2 && Page!=6)) return Result;
        struct FTarget { B74::Point Position; int Index,Kind; const FB74GeometryTarget* Geometry=nullptr; };
        TArray<FTarget> Targets;
        if (Page==1)
        {
            const auto& P=Draft.power;
            Targets.Add({B74::CAD(-30,142,28),0,int(EB74Panel::Motor)});
            Targets.Add({B74::CAD(-36,227,30),0,int(EB74Panel::ESC)});
            Targets.Add({B74::CAD(31,227,24),0,int(EB74Panel::Servo)});
            Targets.Add({B74::PackCenter(P)+B74::Z*10,0,int(EB74Panel::Battery)});
            for (int I=0;I<4;++I)
                if (P.weights[I].grams) Targets.Add({B74::TileCenter(P,P.weights[I]),I,int(EB74Panel::Ballast)});
        }
        else
        for (int I=0;I<4;++I)
        {
            auto Geo=Draft.suspension.shocks[I/2].Anchors(I,Draft.suspension.Resolve(I));
            const auto& Wheel=Current.pose.Wheel(I);
            if (Page==6)
            {
                if (I/2!=Axle) continue;
                auto Mark=[&](B74::Point P,const FB74GeometryTarget& Target){Targets.Add({P,I,0,&Target});};
                Mark(Draft.suspension.Mount(I),InnerLink[Axle]);
                Mark(Wheel.Carrier(Geo.upper),OuterLink);
                Mark(Geo.hinge+Geo.pin*20,ArmBlocks[Axle][0]);
                Mark(Geo.hinge-Geo.pin*20,ArmBlocks[Axle][1]);
                if (I<2)
                {
                    Mark(Wheel.inner,RackBall);
                    Mark(Wheel.Hub(Draft.suspension.PlateBall(I)),PlateBall);
                }
                continue;
            }
            auto Collar=Geo.top+(Wheel.arm.Move(Geo.foot)-Geo.top).Unit()*
                ((I<2?21.4:21.3)+Draft.suspension.corner[I].collar);
            auto Rod=(Draft.suspension.Mount(I)+Wheel.Carrier(Geo.upper))*.5;
            for (int K=0;K<(I<2?3:2);++K)
                Targets.Add({K==2?Draft.suspension.Mount(I):K?Rod:Collar,I,K});
        }
        for (const auto& Target:Targets)
        {
                auto P=Target.Position;
                FVector2D Pixel;
                if (!PC->ProjectWorldLocationToScreen(Stage->GetActorTransform().TransformPosition(FVector(P.x,P.y,P.z)*.1),Pixel)) continue;
                const FVector2f Size(G.GetLocalSize());
                const FVector2f Anchor=FVector2f(Pixel/FVector2D(W,H))*Size;
                if (Anchor.X<=BoardWidth || Anchor.X>=Size.X || Anchor.Y<=0 || Anchor.Y>=Size.Y) continue;

                // Orbiting can project a stud and a collar onto the same pixel.
                // Keep the nearest free square for both painting and picking.
                constexpr float Margin=MarkerRadius+3;
                if (Size.X<BoardWidth+2*Margin || Size.Y<2*Margin) continue;
                const FVector2f Center(FMath::Clamp(Anchor.X,BoardWidth+Margin,Size.X-Margin),
                    FMath::Clamp(Anchor.Y,Margin,Size.Y-Margin));
                FVector2f Screen=Center;
                float Best=MAX_flt;
                auto TryPosition=[&](FVector2f P) {
                    if (P.X<BoardWidth+Margin || P.X>Size.X-Margin || P.Y<Margin || P.Y>Size.Y-Margin) return;
                    const float Distance=(P-Anchor).SizeSquared();
                    if (Distance>=Best) return;
                    for (const auto& Other:Result)
                        if ((P-Other.Screen).GetAbsMax()<2*Margin-.01f) return;
                    Best=Distance;
                    Screen=P;
                };
                TryPosition(Center);
                if (Best==MAX_flt)
                    for (const auto& Other:Result)
                        for (float Offset:{-2*Margin,2*Margin})
                        {
                            TryPosition({Other.Screen.X+Offset,Center.Y});
                            TryPosition({Center.X,Other.Screen.Y+Offset});
                        }
                Result.Add({Anchor,Screen,Target.Index,Target.Kind,Target.Geometry});
        }
        return Result;
    }

    virtual int32 OnPaint(const FPaintArgs& Args,const FGeometry& G,const FSlateRect& Clip,FSlateWindowElementList& Out,
        int32 Layer,const FWidgetStyle& Style,bool Enabled) const override
    {
        for (auto M:Markers(G))
        {
            bool Active=Page==1?int(Panel)==M.Kind && (Panel!=EB74Panel::Ballast || M.Corner==Tile):
                Axle==M.Corner/2 && (!Side || Side==1+M.Corner%2) && Tool==M.Kind;
            FString Letter=Page==1?PowerMarker(EB74Panel(M.Kind),M.Corner):
                (M.Kind==0?TEXT("C"):M.Kind==1?TEXT("L"):TEXT("S"));
            if (M.Geometry)
            {
                Letter=M.Geometry->Letter;
                Active=Side==M.Corner%2+1 && GeoTarget==M.Geometry;
            }
            FLinearColor C=Active?Amber:(M.Kind || M.Geometry)?BoardMint:FLinearColor(.27f,.74f,1);
            if ((M.Screen-M.Anchor).Size()>MarkerRadius)
            {
                const TArray<FVector2f> Line{M.Anchor,M.Screen};
                FSlateDrawElement::MakeLines(Out,Layer,G.ToPaintGeometry(),Line,ESlateDrawEffect::None,C,true,2.f);
            }
            float R=Active?MarkerRadius+2:MarkerRadius;
            auto Square=[&](int L,float Size,FLinearColor Color){
                FVector2f Half(Size,Size);
                FSlateDrawElement::MakeBox(Out,L,G.ToPaintGeometry(Half*2,FSlateLayoutTransform(M.Screen-Half)),
                    FCoreStyle::Get().GetBrush("WhiteBrush"),ESlateDrawEffect::None,Color);
            };
            Square(Layer+1,R,C);
            Square(Layer+2,R-2,BoardInk);
            FSlateDrawElement::MakeText(Out,Layer+3,G.ToPaintGeometry(FVector2f(24,24),
                FSlateLayoutTransform(M.Screen-FVector2f(6,11))),Letter,
                FCoreStyle::GetDefaultFontStyle("Bold",14),ESlateDrawEffect::None,C);
        }
        return SCompoundWidget::OnPaint(Args,G,Clip,Out,Layer+4,Style,Enabled);
    }

    bool Turning=false;
    double Drag=0;
    virtual FReply OnMouseButtonDown(const FGeometry& G,const FPointerEvent& Event) override
    {
        FVector2f Point=FVector2f(G.AbsoluteToLocal(Event.GetScreenSpacePosition()));
        if (Point.X<=BoardWidth) return FReply::Handled();
        Turning=false;
        Drag=0;
        float Best=MarkerRadius+3;
        if (Event.GetEffectingButton()==EKeys::LeftMouseButton)
            for (auto M:Markers(G))
            {
                float Distance=(Point-M.Screen).GetAbsMax();
                if (Distance>=Best) continue;
                Best=Distance;
                Turning=true;
                if (Page==1)
                {
                    Panel=EB74Panel(M.Kind);
                    Tile=M.Corner;
                    Scroll->ScrollToStart();
                    continue;
                }
                Axle=M.Corner/2;
                Side=1+M.Corner%2;
                if (M.Geometry)
                {
                    GeoTarget=M.Geometry;
                    Turning=false;
                    Notice=FString(CornerNames[M.Corner])+TEXT(" · ")+GeoTarget->Label;
                    const auto Key=FString(CornerNames[M.Corner])+TEXT(" ")+GeoTarget->Field;
                    if (auto Widget=GeometryRows.FindRef(Key).Pin())
                        Scroll->ScrollDescendantIntoView(Widget,true,EDescendantScrollDestination::Center);
                    continue;
                }
                Tool=M.Kind;
            }
        return FReply::Handled().CaptureMouse(SharedThis(this));
    }
    virtual FReply OnMouseMove(const FGeometry&,const FPointerEvent& Event) override
    {
        if (!HasMouseCapture()) return FReply::Unhandled();
        FVector2D Delta=Event.GetCursorDelta();
        if (Turning)
        {
            Drag-=Delta.Y;
            if (Page==1)
            {
                bool Pack=Panel==EB74Panel::Battery;
                if (!Pack && Panel!=EB74Panel::Ballast) return FReply::Handled();
                int Steps=int(Drag/6);
                if (Steps)
                {
                    auto& P=Draft.power;
                    auto Name=Pack?FString(TEXT("Offset mm")):FString::Printf(TEXT("Tile %d mm"),Tile+1);
                    double Next=Pack?FMath::Clamp(P.battery.offset+Steps*.25,B74::Battery::Rear,B74::Battery::Front):
                        FMath::Clamp(P.weights[Tile].x+Steps,P.weights[Tile].MinX(),P.weights[Tile].MaxX());
                    ChangePower(Name,FString::Printf(TEXT("%.15g"),Next));
                    Drag-=Steps*6;
                }
                return FReply::Handled();
            }
            double Pitch=Tool==2?28.:9.;
            int Steps=int(Drag/Pitch);
            if (Steps) { Change(Axle,Side,Tool==2?5:Tool,Steps*(Tool==2?1.:Tool?.05:.1),true); Drag-=Steps*Pitch; }
        }
        else if (Event.IsMouseButtonDown(EKeys::RightMouseButton) && Camera.IsValid())
            Pan+=Camera->GetActorRotation().RotateVector(FVector(0,-Delta.X,Delta.Y))*.04*Zoom;
        else { Azimuth-=Delta.X*.4; Elevation=FMath::Clamp(Elevation+Delta.Y*.3,5.,89.9); }
        Aim();
        return FReply::Handled();
    }
    virtual FReply OnMouseButtonUp(const FGeometry&,const FPointerEvent&) override { return FReply::Handled().ReleaseMouseCapture(); }
    virtual FReply OnMouseWheel(const FGeometry&,const FPointerEvent& Event) override
    {
        Zoom=FMath::Clamp(Zoom*FMath::Pow(.88,Event.GetWheelDelta()),.22,1.65);
        Aim();
        return FReply::Handled();
    }
};

bool ACarpetEditor::OpenBoard()
{
    if (!Player || Board || Preview || GetWorld()->IsPaused() || !Player->SetPause(true)) return false;
    LoadComparison();
    SAssignNew(Board,SB74Board,this,Player.Get());
    Board->PreviousView=Player->GetViewTarget();
    Board->WasMovable=GetWorld()->bIsCameraMoveableWhenPaused;
    GetWorld()->bIsCameraMoveableWhenPaused=true;
    auto* Stage=GetWorld()->SpawnActor<AActor>();
    Board->Stage=Stage;
    auto* Root=NewObject<USceneComponent>(Stage);
    Stage->SetRootComponent(Root);
    Root->RegisterComponent();
    auto* Plane=NewObject<UStaticMeshComponent>(Stage);
    Plane->SetupAttachment(Root);
    Plane->SetStaticMesh(Carpet->GetStaticMesh());
    Plane->SetMaterial(0,CarpetSurface);
    Plane->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Plane->SetAbsolute(true,true,true);
    Plane->SetWorldTransform(FTransform(FQuat::Identity,Bench-FVector(0,0,1),FVector(10,10,.02)));
    Plane->RegisterComponent();
    auto* Hero=NewObject<UB74PresentationComponent>(Stage);
    Hero->RegisterComponent();
    Board->Hero=Hero;
    Board->Camera=GetWorld()->SpawnActor<ACameraActor>();
    if (!Board->Camera.IsValid() || !Hero->BuildParts(Root,NAME_None))
    {
        RemoveBoard();
        return false;
    }
    auto* Lens=Board->Camera->GetCameraComponent();
    Lens->SetConstraintAspectRatio(false);
    Lens->bOverrideAspectRatioAxisConstraint=true;
    Lens->SetAspectRatioAxisConstraint(AspectRatio_MaintainXFOV);
    Overlay->SetVisibility(EVisibility::Collapsed);
    if (Stand && Stand->Overlay) Stand->Overlay->SetVisibility(EVisibility::Collapsed);
    GetWorld()->GetGameViewport()->AddViewportWidgetContent(Board.ToSharedRef(),80);
    // UI-only focus takes the key-up. Release just the opening shortcut so
    // rebuilding the driving mappings cannot start a second F3 action.
    if (Player->IsInputKeyDown(EKeys::F3))
        Player->PlayerInput->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::F3,IE_Released,0.f,1));
    Player->SetInputMode(FInputModeUIOnly().SetWidgetToFocus(Board).SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock));
    Board->Refresh();
    Board->Aim();
    return true;
}

void ACarpetEditor::RemoveBoard()
{
    if (!Board) return;
    if (auto* Viewport=GetWorld()->GetGameViewport()) Viewport->RemoveViewportWidgetContent(Board.ToSharedRef());
    GetWorld()->bIsCameraMoveableWhenPaused=Board->WasMovable;
    if (IsValid(Player))
    {
        Player->SetPause(false);
        if (Board->PreviousView.IsValid()) Player->SetViewTarget(Board->PreviousView.Get());
    }
    if (Board->Camera.IsValid()) Board->Camera->Destroy();
    if (Board->Stage.IsValid()) Board->Stage->Destroy();
    Board.Reset();
}

bool ACarpetEditor::CloseBoard(bool bDrive)
{
    if (!bDrive) return FinishBoard(EBoardExit::Cancel);
    // The primary action on a board opened before a track is ready is save only.
    return FinishBoard(!Stand && !StartReady() ? EBoardExit::Save : EBoardExit::SaveAndDrive);
}

bool ACarpetEditor::FinishBoard(EBoardExit Action)
{
    if (!Board) return false;
    if (Board->Picker && Action!=EBoardExit::Cancel) return false;
    if (Action==EBoardExit::Save && Stand) return false;
    if (Action==EBoardExit::SaveAndDrive && !StartReady())
    {
        Board->Notice=TEXT("Move the start to a clear part of the track to drive.");
        return false;
    }
    if (Action!=EBoardExit::Cancel)
    {
        if (!SaveB74Setup(Board->Draft,Board->Source))
        {
            Board->Notice=TEXT("Save failed. Draft retained.");
            return false;
        }
    }
    RemoveBoard();
    Overlay->SetDriving(Stand!=nullptr);
    if (Stand)
    {
        if (Stand->Overlay) Stand->Overlay->SetVisibility(EVisibility::SelfHitTestInvisible);
        Player->SetInputMode(FInputModeGameAndUI().SetHideCursorDuringCapture(false));
    }
    else SetEditView();
    if (Action==EBoardExit::Save) Notice=TEXT("Setup saved");
    if (Action!=EBoardExit::SaveAndDrive) return true;
    ReturnToEditor();
    return Drive();
}

bool ACarpetEditor::ChangeBoard(int32 Axle,int32 Side,int32 Field,double Value,bool bRelative)
{
    return Board && Board->Change(Axle,Side,Field,Value,bRelative);
}

TArray<double> ACarpetEditor::BoardReadings() const
{
    TArray<double> Result;
    if (Board)
    {
        for (int I=0;I<4;++I)
        {
            const auto& A=Board->Draft.suspension.corner[I];
            Result.Append({A.collar,A.length,Board->Current.height[I],Board->Current.camber[I],
                Board->Previous.height[I],Board->Previous.camber[I]});
        }
        for (const auto& M:Board->Draft.suspension.front) Result.Append({double(M.hole),double(M.washers)});
        for (int I=0;I<4;++I) Result.Add(Board->Current.Toe(I));
    }
    return Result;
}

void ACarpetEditor::BoardView(int32 View,bool bShell)
{
    if (!Board) return;
    Board->Shell=bShell;
    Board->Refresh();
    Board->Preset(View);
}

void ACarpetEditor::ShowComparison()
{
    if (OpenBoard()) Board->SelectPage(2);
}

bool ACarpetEditor::PreviewGeometry(bool bIsland)
{
    if (!Board) return false;
    if (Board->Page!=6) Board->SelectPage(6);
    auto Candidate=Board->Draft;
    if (bIsland)
    {
        Candidate.suspension.IslandGeometry();
        B74::Reading Settled;
        if (!B74::Adjust(Candidate,Settled,0,0,B74::Field::Toe,0))
        {
            Board->Notice=TEXT("Cannot set Island toe · Check ride height and camber");
            return false;
        }
    }
    else Candidate.suspension.ResetGeometry();
    if (!Board->ApplyPower(Candidate)) return false;
    Board->Notice=TEXT("Draft · Check ride height and camber");
    return true;
}

bool ACarpetEditor::MatchIslandAlignment()
{
    if (!Board) return false;
    auto Candidate=Board->Draft;
    if (!B74::MatchIslandAlignment(Candidate))
    {
        Board->Notice=TEXT("Cannot match alignment · Check mounts and travel");
        return false;
    }
    if (!Board->ApplyPower(Candidate)) return false;
    Board->Notice=TEXT("Draft · 11 mm ride · −2° camber · 0° front toe");
    return true;
}

bool ACarpetEditor::PackageSet(int32 Page,int32 Index,bool bSave)
{
    const auto* Entry=Algo::FindBy(HardwarePages,Page,&FB74Page::Index);
    if (!Board || !Entry) return false;
    auto Candidate=Board->Draft;
    const bool OK=B74Package(Entry->Group,Index,bSave,Candidate) && (bSave || Board->ApplyPower(Candidate));
    Board->Notice=OK?(bSave?TEXT("Package saved"):TEXT("Loaded into draft")):TEXT("Package unavailable or invalid");
    return OK;
}

bool ACarpetEditor::TireSet(int32 Index,bool bSave)
{
    if (!Board) return false;
    auto Candidate=Board->Draft;
    const bool Success=bSave ? UB74TireSet::Store(Index,Candidate) :
        UB74TireSet::Recall(Index,Candidate) && Board->ApplyPower(Candidate);
    Board->Notice=bSave ? (Success?TEXT("Tire pair saved"):TEXT("Cannot save tire pair")) :
        (Success?TEXT("Tire pair loaded into setup"):TEXT("Tire pair missing or invalid"));
    return Success;
}

bool ACarpetEditor::ChangePower(const FString& Name,const FString& Value)
{
    if (Board)
        for (const auto& Field:B74Fields(Board->Draft))
            if (Field.Key==Name)
            {
                const auto* Entry=Algo::FindBy(HardwarePages,Field.Group(),&FB74Page::Group);
                if (!Entry) return false;
                const int Page=Entry->Index;
                if (Page==4) Board->Axle=Field.Panel==EB74Panel::RearShock;
                if (Board->Page!=Page) Board->SelectPage(Page);
                if (Page==6)
                {
                    Board->Axle=Field.Panel==EB74Panel::RearGeometry;
                    Board->Side=Field.Corner<0?0:1+Field.Corner%2;
                }
                if (Page==3) Board->Axle=Field.Panel==EB74Panel::RearTires;
                break;
            }
    return Board && Board->ChangePower(Name,Value);
}

FString ACarpetEditor::PowerValue(const FString& Name) const
{
    if (!Board) return {};
    for (const auto& Field:B74Fields(Board->Draft))
        if (Field.Key==Name && (Field.Stud || Field.Key==B74Motor::WindKey)) return Field.Value();
    return B74Snapshot(Board->Draft).FindRef(Name);
}
