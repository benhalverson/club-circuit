#include "B74Board.h"
#include "B74Presentation.h"
#include "CarpetEditor.h"
#include "CarpetOverlay.h"
#include "StandOverlay.h"
#include "Materials/MaterialInterface.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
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
const TCHAR* CornerNames[]={TEXT("FL"),TEXT("FR"),TEXT("RL"),TEXT("RR")};
const FVector Bench(0,0,800);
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
    B74::Reading Current,Previous;
    B74::SuspensionSetup Prior;
    FString Notice;
    int Axle=0,Side=0,Tool=0;
    double Azimuth=-55,Elevation=31,Zoom=1;
    FVector Pan=FVector::ZeroVector;

    void Refresh()
    {
        if (!Stage.IsValid()) return;
        Stage->SetActorLocationAndRotation(Bench+FVector(0,0,.1*Current.heave),
            FQuat::FindBetweenNormals(FVector(Current.pitch,Current.roll,1).GetSafeNormal(),FVector::UpVector));
        Hero->ShowPose(Current.pose,Draft.suspension,Shell);
    }

    void Aim()
    {
        if (!Camera.IsValid() || !PC.IsValid()) return;
        auto Direction=FRotator(Elevation,Azimuth,0).Vector();
        int W,H;
        PC->GetViewportSize(W,H);
        double Span=Zoom*FMath::Max(74.,44.*W/FMath::Max(H,1));
        auto Rotation=(-Direction).Rotation();
        FVector Target=Bench+Pan+FVector(0,0,4.5)-Rotation.RotateVector(FVector::RightVector)*Span*.16;
        Camera->GetCameraComponent()->SetFieldOfView(FMath::RadiansToDegrees(2*FMath::Atan(Span/180)));
        Camera->SetActorLocationAndRotation(Target+Direction*90,Rotation);
        PC->UpdateCameraManager(0);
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
        if (Field<0 || Field>5) return false;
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
        return FString::Printf(TEXT("%s     %.2f → %.2f mm      %+.2f → %+.2f°\n         collar %+.2f mm    link %.2f mm"),
            CornerNames[I],Previous.height[I],Current.height[I],Previous.camber[I],Current.camber[I],A.collar,A.length);
    }

    void Construct(const FArguments&,ACarpetEditor* Owner,APlayerController* Controller)
    {
        Editor=Owner;
        PC=Controller;
        Draft=LoadB74Setup();
        Prior=Draft.suspension;
        B74::Settle(Draft,Current);
        Previous=Current;
        auto Column=SNew(SVerticalBox);
        auto Add=[&](TSharedRef<SWidget> Widget,float Gap=3) {
            Column->AddSlot().AutoHeight().Padding(0,Gap)[Widget];
        };
        auto Text=[&](TFunction<FString()> Get,FLinearColor Color,int Size=10) {
            Add(SNew(STextBlock).Text_Lambda([Get]{return BoardLabel(Get());})
                .Font(FCoreStyle::GetDefaultFontStyle("Bold",Size)).ColorAndOpacity(Color));
        };
        auto Row=[&]() { auto Box=SNew(SHorizontalBox); Add(Box); return Box; };
        auto Button=[](TSharedRef<SHorizontalBox> Box,FString Name,TFunction<void()> Act,TFunction<bool()> Selected={}) {
            Box->AddSlot().FillWidth(1).Padding(1,0)[SNew(SButton).Text(BoardLabel(Name))
                .HAlign(HAlign_Center).ContentPadding(FMargin(3,5))
                .ButtonColorAndOpacity_Lambda([Selected]{return FSlateColor(Selected && Selected()?BoardMint:FLinearColor::White);})
                .OnClicked_Lambda([Act]{Act();return FReply::Handled();})];
        };
        Text([] {return TEXT("B74.2    /    SETUP BOARD");},BoardMint,14);
        auto Views=Row();
        const TCHAR* Names[]={TEXT("Orbit"),TEXT("Front"),TEXT("Rear"),TEXT("Side"),TEXT("Top")};
        for (int I=0;I<5;++I) Button(Views,Names[I],[this,I]{Preset(I);});
        auto Cover=Row();
        Button(Cover,TEXT("Body on"),[this]{Shell=true;Refresh();},[this]{return Shell;});
        Button(Cover,TEXT("Body off"),[this]{Shell=false;Refresh();},[this]{return !Shell;});
        Text([] { return TEXT("Drag to orbit   /   right drag to pan   /   wheel to zoom\nPick a collar or link, then drag up or down."); },FLinearColor(.64f,.76f,.86f),9);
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
                return FString::Printf(TEXT("%s   H%d → H%d   %d → %d mm"),CornerNames[I],A.hole+1,B.hole+1,A.washers,B.washers);
            };
            return SideText(0)+TEXT("     ")+SideText(1);
        },FLinearColor::White,9);
        Text([] {return TEXT("ENTER A TARGET  /  TURN AN ADJUSTER");},BoardMint);
        const TCHAR* Fields[]={TEXT("Collar  mm"),TEXT("Link  mm"),TEXT("Height  mm"),TEXT("Camber  °")};
        for (int I:{2,3,0,1})
        {
            auto Box=Row();
            Box->AddSlot().VAlign(VAlign_Center).FillWidth(2.3)[SNew(STextBlock).Text(BoardLabel(Fields[I]))
                .ColorAndOpacity_Lambda([this,I]{return FSlateColor(I==Tool?Amber:FLinearColor::White);})];
            Box->AddSlot().FillWidth(1.7)[SNew(SEditableTextBox).Text_Lambda([this,I]{
                int Index=Axle*2+(Side==2);
                auto Value=[&](int J){
                    const auto& A=Draft.suspension.corner[J];
                    return I==0?A.collar:I==1?A.length:I==2?Current.height[J]:Current.camber[J];
                };
                if (!Side && FMath::Abs(Value(Index)-Value(Index+1))>.005) return BoardLabel(TEXT("Mixed"));
                return BoardLabel(FString::Printf(TEXT("%.2f"),Value(Index)));
            })
                .SelectAllTextWhenFocused(true).OnTextCommitted_Lambda([this,I](const FText& T,ETextCommit::Type How){
                    if (How!=ETextCommit::OnEnter) return;
                    double V;
                    if (LexTryParseString(V,*T.ToString()) && T.ToString().IsNumeric()) Change(Axle,Side,I,V,false);
                    else Notice=TEXT("Enter a number and press Enter");
                })];
            for (int Sign:{-1,1}) Button(Box,Sign<0?TEXT("−"):TEXT("+"),[this,I,Sign]{
                Tool=I%2;
                Change(Axle,Side,I,Sign*(I==1?.05:.1),true);
            });
        }
        Text([] {return TEXT("BEFORE → SETTLED    /    HEIGHT & CAMBER");},BoardMint);
        for (int I=0;I<4;++I) Text([this,I]{return Readout(I);},FLinearColor::White);
        Text([this]{return Notice.IsEmpty()?FString(TEXT("Body-on mass   /   1.62 kg")):Notice;},Amber);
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
        auto Exit=Row();
        Button(Exit,TEXT("Cancel"),[this]{if (Editor.IsValid()) Editor->CloseBoard(false);});
        Button(Exit,TEXT("Save & Drive"),[this]{if (Editor.IsValid()) Editor->CloseBoard(true);},[]{return true;});
        ChildSlot.HAlign(HAlign_Left)[SNew(SBox).WidthOverride(340)
            [SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(BoardInk).Padding(15)
                [SNew(SScrollBox)+SScrollBox::Slot()[Column]]]];
    }

    virtual bool SupportsKeyboardFocus() const override { return true; }
    virtual FReply OnKeyDown(const FGeometry&,const FKeyEvent& Event) override
    {
        if (Event.GetKey()==EKeys::F3 && Editor.IsValid()) Editor->CloseBoard(false);
        return FReply::Handled();
    }

    struct FMarker { FVector2f Screen; int Corner,Kind; };
    TArray<FMarker> Markers(const FGeometry& G) const
    {
        TArray<FMarker> Result;
        if (!PC.IsValid() || !Stage.IsValid()) return Result;
        int W,H;
        PC->GetViewportSize(W,H);
        if (!W || !H) return Result;
        for (int I=0;I<4;++I)
        {
            auto Geo=B74::Suspension(I);
            const auto& Wheel=Current.pose.Wheel(I);
            auto Collar=Geo.top+(Wheel.arm.Move(Geo.foot)-Geo.top).Unit()*
                ((I<2?21.4:21.3)+Draft.suspension.corner[I].collar);
            auto Rod=(Draft.suspension.Mount(I)+Wheel.Carrier(Geo.upper))*.5;
            for (int K=0;K<(I<2?3:2);++K)
            {
                auto P=K==2?Draft.suspension.Mount(I):K?Rod:Collar;
                FVector2D Pixel;
                if (!PC->ProjectWorldLocationToScreen(Stage->GetActorTransform().TransformPosition(FVector(P.x,P.y,P.z)*.1),Pixel)) continue;
                FVector2f Screen=FVector2f(Pixel/FVector2D(W,H))*G.GetLocalSize();
                if (Screen.X>351) Result.Add({Screen,I,K});
            }
        }
        return Result;
    }

    virtual int32 OnPaint(const FPaintArgs& Args,const FGeometry& G,const FSlateRect& Clip,FSlateWindowElementList& Out,
        int32 Layer,const FWidgetStyle& Style,bool Enabled) const override
    {
        for (auto M:Markers(G))
        {
            bool Active=Axle==M.Corner/2 && (!Side || Side==1+M.Corner%2) && Tool==M.Kind;
            FLinearColor C=Active?Amber:M.Kind?BoardMint:FLinearColor(.27f,.74f,1);
            float R=Active?12:9;
            auto Square=[&](int L,float Size,FLinearColor Color){
                FVector2f Half(Size,Size);
                FSlateDrawElement::MakeBox(Out,L,G.ToPaintGeometry(Half*2,FSlateLayoutTransform(M.Screen-Half)),
                    FCoreStyle::Get().GetBrush("WhiteBrush"),ESlateDrawEffect::None,Color);
            };
            Square(Layer,R,C);
            Square(Layer+1,R-2,BoardInk);
            FSlateDrawElement::MakeText(Out,Layer+2,G.ToPaintGeometry(FVector2f(16,16),
                FSlateLayoutTransform(M.Screen-FVector2f(4,7))),FString(M.Kind==2?TEXT("S"):M.Kind?TEXT("L"):TEXT("C")),
                FCoreStyle::GetDefaultFontStyle("Bold",9),ESlateDrawEffect::None,C);
        }
        return SCompoundWidget::OnPaint(Args,G,Clip,Out,Layer+3,Style,Enabled);
    }

    bool Turning=false;
    double Drag=0;
    virtual FReply OnMouseButtonDown(const FGeometry& G,const FPointerEvent& Event) override
    {
        FVector2f Point=FVector2f(G.AbsoluteToLocal(Event.GetScreenSpacePosition()));
        if (Point.X<=340) return FReply::Handled();
        Turning=false;
        Drag=0;
        float Best=15;
        if (Event.GetEffectingButton()==EKeys::LeftMouseButton)
            for (auto M:Markers(G))
            {
                float Distance=(Point-M.Screen).Size();
                if (Distance>=Best) continue;
                Best=Distance;
                Turning=true;
                Axle=M.Corner/2;
                Side=1+M.Corner%2;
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
    Player->SetViewTarget(Board->Camera.Get());
    Overlay->SetVisibility(EVisibility::Collapsed);
    if (Stand && Stand->Overlay) Stand->Overlay->SetVisibility(EVisibility::Collapsed);
    GetWorld()->GetGameViewport()->AddViewportWidgetContent(Board.ToSharedRef(),80);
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
    if (!Board) return false;
    if (bDrive)
    {
        if (!StartReady())
        {
            Board->Notice=TEXT("A clear track start is required to drive");
            return false;
        }
        if (!SaveB74Setup(Board->Draft))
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
    if (!bDrive) return true;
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
    }
    if (Board)
        for (const auto& M:Board->Draft.suspension.front) Result.Append({double(M.hole),double(M.washers)});
    return Result;
}

void ACarpetEditor::BoardView(int32 View,bool bShell)
{
    if (!Board) return;
    Board->Shell=bShell;
    Board->Refresh();
    Board->Preset(View);
}
