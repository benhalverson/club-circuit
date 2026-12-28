#include "B74Board.h"
#include <charconv>

bool FB74Field::Available(const B74::Setup& S) const
{
    const auto& D=S.drivetrain;
    if (Panel==EB74Panel::Slipper) return !D.CenterDiff();
    if (Panel==EB74Panel::CenterDiff) return D.CenterDiff() && (!OilK || D.center.type=="Gear");
    if (OilK) return D.axle[Panel==EB74Panel::RearDiff].type=="Gear";
    return true;
}

static FString B74Number(double Value)
{
    // Shortest representation that round-trips to the same double.
    char Buffer[64];
    auto Result=std::to_chars(Buffer,Buffer+sizeof(Buffer)-1,Value,std::chars_format::general);
    *Result.ptr='\0';
    return UTF8_TO_TCHAR(Buffer);
}

bool B74Motor::ParseWinding(const FString& Text,double& Wind)
{
    FString Input=Text.TrimStartAndEnd();
    if (Input.RemoveFromEnd(TEXT("T"))) Input.TrimEndInline();
    return Input.IsNumeric() && LexTryParseString(Wind,*Input) && FMath::IsFinite(Wind);
}

FString B74Motor::Winding(double Wind)
{
    return B74Number(Wind)+TEXT("T");
}

void B74Motor::SplitProduct(FString& Product,const FString& Make,TArray<double>* Windings)
{
    Product=Product.TrimStartAndEnd();
    if (Product.Len()>256) return; // Defer oversized labels to the board's validation.
    // Read the same suffix on each side of a separator. Only commit a group
    // at a word boundary so TP/13.5T and TP-13.5T remain intact part IDs.
    FString Prefix=Product;
    TArray<double> Pending;
    bool InGroup=false;
    while (!Prefix.IsEmpty())
    {
        Prefix.TrimEndInline();
        if (Prefix.RemoveFromEnd(TEXT(")")))
        {
            if (InGroup) break;
            InGroup=true;
            Prefix.TrimEndInline();
        }
        if (!Prefix.RemoveFromEnd(TEXT("T")) && !Prefix.RemoveFromEnd(TEXT("turns")) && !Prefix.RemoveFromEnd(TEXT("turn"))) break;
        Prefix.TrimEndInline();
        int32 Start=Prefix.Len();
        while (Start>0 && (FChar::IsDigit(Prefix[Start-1]) || Prefix[Start-1]=='.')) --Start;
        double Value;
        if (!ParseWinding(Prefix.Mid(Start),Value)) break;
        Prefix=Prefix.Left(Start);
        const bool WordBoundary=Prefix.IsEmpty() || FChar::IsWhitespace(Prefix[Prefix.Len()-1]);
        Prefix.TrimEndInline();
        // Parentheses may enclose a whole list and need no space after the model name.
        const bool OpenParen=InGroup && Prefix.RemoveFromEnd(TEXT("("));
        if (OpenParen) InGroup=false;
        Pending.AddUnique(Value);
        if (!InGroup && (WordBoundary || OpenParen))
        {
            Prefix.TrimEndInline();
            Product=Prefix;
            if (Windings) for (double Option:Pending) Windings->AddUnique(Option);
            Pending.Reset();
        }
        else if (!WordBoundary && !Prefix.EndsWith(TEXT("/")) && !Prefix.EndsWith(TEXT(","))) break;
        if (!Prefix.RemoveFromEnd(TEXT("/")) && !Prefix.RemoveFromEnd(TEXT(","))) Prefix.RemoveFromEnd(TEXT(" or"));
    }
    if (Product==Make) Product.Reset();
    else if (!Make.IsEmpty() && Product.RemoveFromStart(Make+TEXT(" "))) Product=Product.TrimStartAndEnd();
}

void B74Motor::CleanName(B74::Motor& Motor,TArray<double>* Windings)
{
    // Live edits check embedded windings. Historical saves keep the number that was driven.
    FString Make=UTF8_TO_TCHAR(Motor.make.c_str());
    FString Model=UTF8_TO_TCHAR(Motor.model.c_str());
    SplitProduct(Make,{},Windings);
    SplitProduct(Model,Make,Windings);
    Motor.make=TCHAR_TO_UTF8(*Make);
    Motor.model=TCHAR_TO_UTF8(*Model);
}

FString B74Motor::Label(const B74::Motor& Motor,int32 MaxName)
{
    FString Make=FString(UTF8_TO_TCHAR(Motor.make.c_str())).TrimStartAndEnd();
    FString Model=FString(UTF8_TO_TCHAR(Motor.model.c_str())).TrimStartAndEnd();
    if (Make==TEXT("Unknown")) Make.Reset();
    if (Model==TEXT("Unknown")) Model.Reset();
    FString Name=(Make+TEXT(" ")+Model).TrimStartAndEnd();
    if (Name.Len()>MaxName) Name=Name.Left(MaxName-1)+TEXT("…");
    return Name.IsEmpty()?Winding(Motor.wind):Name+TEXT(" ")+Winding(Motor.wind);
}

// Project the three stored fields into one row on a copy. Never add a
// derived setting to a saved run or compare it as a second change.
TMap<FString,FString> B74DisplayFields(TMap<FString,FString> Fields)
{
    B74::Motor Motor;
    if (!B74Motor::ParseWinding(Fields.FindRef(B74Motor::WindKey),Motor.wind)) return Fields;
    Motor.make=TCHAR_TO_UTF8(*Fields.FindRef(TEXT("Manufacturer")));
    Motor.model=TCHAR_TO_UTF8(*Fields.FindRef(TEXT("Motor model")));
    B74Motor::CleanName(Motor);
    Fields.Remove(TEXT("Manufacturer"));
    Fields.Remove(TEXT("Motor model"));
    Fields.Remove(B74Motor::WindKey);
    Fields.Add(TEXT("Motor"),B74Motor::Label(Motor));
    return Fields;
}

FString FB74Field::SerializedValue() const
{
    if (!Number || (Fallback>=-1 && *Number==-1)) return Value();
    return B74Number(*Number)+(OilK?TEXT("K"):TEXT(""));
}

FString FB74Field::Value() const
{
    if (Stud) return FString::FromInt(*Stud);
    if (Flag) return Options[*Flag?1:0].Name;
    if (Part)
    {
        for (const auto& Option:Options) if (Option.Part==*Part) return Option.Name;
        return {};
    }
    if (Pattern)
    {
        for (const auto& Option:Options) if (Option.Pattern==*Pattern) return Option.Name;
        return {};
    }
    if (Mount) return *Mount==B74::Mount::Chassis?TEXT("1"):TEXT("0");
    if (Label) return UTF8_TO_TCHAR(Label->c_str());
    if (Fallback>=-1 && *Number==-1) return TEXT("?");
    if (Key==B74Motor::WindKey) return B74Motor::Winding(*Number);
    return FString::Printf(TEXT("%.15g%s"),*Number,OilK?TEXT("K"):TEXT(""));
}

bool FB74Field::Assign(const FString& Text) const
{
    if (!Options.IsEmpty())
    {
        const int Index=Options.IndexOfByPredicate([&](const FB74Option& Option){return Option.Name==Text;});
        if (Index==INDEX_NONE) return false;
        if (Label) *Label=TCHAR_TO_UTF8(*Options[Index].Name);
        else if (Pattern) *Pattern=Options[Index].Pattern;
        else if (Part) *Part=Options[Index].Part;
        else *Flag=Index!=0;
        return true;
    }
    if (Label)
    {
        if (Text.Len()>256 || Text.Contains(TEXT("\n")) || Text.Contains(TEXT("\r"))) return false;
        *Label=TCHAR_TO_UTF8(*Text);
        return true;
    }
    if (Fallback>=-1 && (Text.IsEmpty() || Text==TEXT("?"))) { *Number=-1; return true; }
    double V;
    if (Key==B74Motor::WindKey)
    {
        if (!B74Motor::ParseWinding(Text,V)) return false;
    }
    else
    {
        FString Input=Text.TrimStartAndEnd();
        if (OilK) Input.RemoveFromEnd(TEXT("K"),ESearchCase::IgnoreCase);
        std::string Bytes=TCHAR_TO_UTF8(*Input);
        char* End=nullptr;
        V=std::strtod(Bytes.c_str(),&End);
        if (End==Bytes.c_str() || *End) return false;
    }
    if (!(V>=Min && V<=Max) || (Integer && V!=std::round(V))) return false;
    if (Integer && Step>1 && std::fmod(V-Min,Step)!=0) return false;
    if (Stud) *Stud=int(V);
    else if (Mount) *Mount=V==1?B74::Mount::Chassis:B74::Mount::Pack;
    else *Number=V;
    return true;
}

// One definition for editor ranges, stable save keys and pass differences.
TArray<FB74Field> B74Fields(B74::Setup& S)
{
    TArray<FB74Field> Fields;
    auto Panel=EB74Panel::Radio;
    auto Label=[&](const TCHAR* Name,std::string& Value) {
        Fields.Add(FB74Field{Panel,Name,nullptr,&Value});
    };
    auto Number=[&](const TCHAR* Name,double& Value,double Min,double Max,double Step=1,double Fallback=-2,bool Whole=false) {
        Fields.Add(FB74Field{Panel,Name,&Value,nullptr,Min,Max,Step,Fallback,Whole});
    };
    auto& P=S.power;
    Label(TEXT("Transmitter"),P.radio.transmitter);
    Label(TEXT("Radio reference"),P.radio.reference);
    Number(TEXT("Throttle EPA %"),P.radio.throttleEPA,0,100);
    Number(TEXT("Brake EPA %"),P.radio.brakeEPA,0,100);
    Number(TEXT("Left EPA %"),S.leftEPA,0,100.*14/13);
    Number(TEXT("Right EPA %"),S.rightEPA,0,100.*13/12.2);
    Panel=EB74Panel::Servo;
    Label(TEXT("Servo model"),P.servo.model);
    Number(TEXT("BEC volts"),P.servo.volts,4.8,8.4,.1);
    Number(TEXT("Speed °/s at 7.4 V"),P.servo.speed,100,2000,50);
    Number(TEXT("Deadband"),P.servo.deadband,0,.2,.005);
    Panel=EB74Panel::ESC;
    Label(TEXT("ESC model"),P.esc.model);
    Label(TEXT("ESC reference"),P.esc.reference);
    Number(TEXT("Max brake %"),P.esc.brake,0,100,5,100);
    Number(TEXT("Drag brake %"),P.esc.drag,0,100,1,0);
    Number(TEXT("Punch %"),P.esc.punch,1,100,5,100);
    Number(TEXT("Response ms"),P.esc.response,0,1000,5,0);
    Number(TEXT("Boost °"),P.esc.boost,0,60,1,0);
    Number(TEXT("Turbo °"),P.esc.turbo,0,60,1,0);
    Panel=EB74Panel::Motor;
    Label(TEXT("Manufacturer"),P.motor.make);
    Label(TEXT("Motor model"),P.motor.model);
    Number(B74Motor::WindKey,P.motor.wind,5.5,35,.5);
    Fields.Last().DisplayName=TEXT("Winding");
    Number(TEXT("Mechanical °"),P.motor.timing,0,60);
    Fields.Last().DisplayName=TEXT("Motor timing °");
    Number(TEXT("Base RPM"),P.motor.rpm,1000,60000,100);
    Number(TEXT("Base N·m"),P.motor.torque,.01,1,.01);
    Panel=EB74Panel::Gearing;
    Number(TEXT("Pinion T"),P.gear.pinion,15,40,1,-2,true);
    Number(TEXT("Spur T"),P.gear.spur,60,100,1,-2,true);
    Number(TEXT("Internal"),P.gear.internal,1,5,.05);
    Panel=EB74Panel::Battery;
    Label(TEXT("Battery model"),P.battery.model);
    Label(TEXT("Chemistry"),P.battery.chemistry);
    Number(TEXT("Cells"),P.battery.cells,1,4,1,-2,true);
    Number(TEXT("Capacity mAh"),P.battery.capacity,100,15000,100,-1);
    Number(TEXT("Pack V"),P.battery.volts,2.5,17.6,.1);
    Number(TEXT("Discharge C"),P.battery.discharge,1,250,5,-1);
    Number(TEXT("Pack mΩ"),P.battery.resistance,0,100,.5,0);
    Number(TEXT("Pack g"),P.battery.grams,80,400,5);
    Number(TEXT("Offset mm"),P.battery.offset,B74::Battery::Rear,B74::Battery::Front,.25);
    Panel=EB74Panel::Ballast;
    for (int I=0;I<4;++I)
    {
        auto& W=P.weights[I];
        Number(*FString::Printf(TEXT("Tile %d g"),I+1),W.grams,0,10);
        Number(*FString::Printf(TEXT("Tile %d mm"),I+1),W.x,B74::Ballast::Rear,B74::Ballast::Front);
        Fields.Add(FB74Field{Panel,FString::Printf(TEXT("Tile %d chassis"),I+1),
            nullptr,nullptr,0,1,1,-2,true,&W.mount});
    }
    for (int I=0;I<2;++I)
    {
        auto& Tire=S.tires[I];
        Panel=I?EB74Panel::RearTires:EB74Panel::FrontTires;
        const FString Prefix=I?TEXT("Rear "):TEXT("Front ");
        auto& Tread=Fields.Emplace_GetRef(FB74Field{Panel,Prefix+TEXT("tread")});
        Tread.Pattern=&Tire.tread;
        for (const auto& Product:B74::TireCatalog)
            if (Product.front==(I==0))
                Tread.Options.Add(FB74Option{UTF8_TO_TCHAR(Product.name),Product.tread});
        auto Choice=[&](const TCHAR* Key,bool& Flag,const TCHAR* Stock,const TCHAR* Alternative) {
            auto& F=Fields.Emplace_GetRef(FB74Field{Panel,Prefix+Key});
            F.Flag=&Flag;
            F.Options={{Stock},{Alternative}};
        };
        Choice(TEXT("compound"),Tire.firm,TEXT("As listed"),TEXT("Firm (sim)"));
        auto Hardware=[&](const TCHAR* Key,B74::TirePart& Item,const auto& Options) {
            auto& F=Fields.Emplace_GetRef(FB74Field{Panel,Prefix+Key});
            F.Part=&Item;
            for (const auto& Option:Options)
            {
                auto& Entry=F.Options.Emplace_GetRef();
                Entry.Name=UTF8_TO_TCHAR(Option.name);
                Entry.Part=Option.part;
            }
        };
        Hardware(TEXT("insert"),Tire.insert,B74::Inserts[I]);
        Hardware(TEXT("wheel"),Tire.wheel,B74::Wheels[I]);
        Choice(TEXT("preparation"),Tire.scrubbed,TEXT("Fresh"),TEXT("Scrubbed"));
        Choice(TEXT("sidewall glue"),Tire.glued,TEXT("Off"),TEXT("On"));
    }
    for (int I=0;I<2;++I)
    {
        auto& Shock=S.suspension.shocks[I];
        Panel=I?EB74Panel::RearShock:EB74Panel::FrontShock;
        FString Prefix=I?TEXT("Rear shock "):TEXT("Front shock ");
        auto Size=[&](const TCHAR* Name,double& V,double Min,double Max,double Step,bool Whole=false){
            Number(*(Prefix+Name),V,Min,Max,Step,-2,Whole);
            Fields.Last().DisplayName=Name;
        };
        auto PartName=[&](const TCHAR* Name,std::string& V){
            Label(*(Prefix+Name),V);
            Fields.Last().DisplayName=Name;
        };
        PartName(TEXT("Piston"),Shock.piston);
        Size(TEXT("Holes"),Shock.holes,1,12,1,true);
        Size(TEXT("Bore mm"),Shock.diameter,.5,3,.05);
        Size(TEXT("Thickness mm"),Shock.thickness,.5,5,.1);
        Size(TEXT("Oil wt"),Shock.oil,5,150,2.5);
        PartName(TEXT("Spring make"),Shock.maker);
        PartName(TEXT("Spring ID"),Shock.spring);
        Size(TEXT("Rate N/mm (0 auto)"),Shock.rate,0,15,.1);
        Size(TEXT("Free length mm"),Shock.freeLength,10,60,.25);
        Size(TEXT("Internal mm"),Shock.internal,0,15,.5);
        Size(TEXT("External mm"),Shock.external,0,15,.5);
        Size(TEXT("Stroke mm"),Shock.stroke,10,45,.5);
        Size(TEXT("Eyelet +mm"),Shock.eyelet,-3,6,.5);
        PartName(TEXT("Cup"),Shock.cupName);
        Size(TEXT("Cup offset mm"),Shock.cup,-4,4,.5);
        Size(TEXT("Tower hole"),Shock.tower,1,3,1,true);
        Size(TEXT("Arm (1=A)"),Shock.arm,1,I?3:2,1,true);
    }
    auto& D=S.drivetrain;
    auto ChoiceField=[&](const FString& Name,std::string& Value,std::initializer_list<const TCHAR*> Choices){
        Label(*Name,Value);
        for (auto Option:Choices) Fields.Last().Options.Add(FB74Option{Option});
    };
    Panel=EB74Panel::CenterDrive;
    ChoiceField(TEXT("Center drive"),D.layout,{TEXT("Decoupled"),TEXT("Slipper"),TEXT("Center diff")});
    for (int I=0;I<3;++I)
    {
        auto& Diff=I==2?D.center:D.axle[I];
        Panel=I==2?EB74Panel::CenterDiff:I?EB74Panel::RearDiff:EB74Panel::FrontDiff;
        const FString Prefix=I==2?TEXT("Center diff "):I?TEXT("Rear diff "):TEXT("Front diff ");
        ChoiceField(Prefix+TEXT("type"),Diff.type,{TEXT("Gear"),TEXT("Open"),TEXT("Spool")});
        Number(*(Prefix+TEXT("oil")),Diff.oil,1,200,1,-1);
        Fields.Last().OilK=true;
        Label(*(Prefix+TEXT("gears")),Diff.gears);
        Label(*(Prefix+TEXT("build")),Diff.description);
    }
    Panel=EB74Panel::Slipper;
    Label(TEXT("Pad material"),D.material);
    Label(TEXT("Pad stack"),D.padStack);
    Number(TEXT("Pad count"),D.pads,1,6,1,-2,true);
    Number(TEXT("Turns from locked"),D.turns,0,5,.125,-1);
    auto& Geometry=S.suspension.geometry;
    Panel=EB74Panel::Geometry;
    Label(TEXT("Steering rack"),Geometry.rack);
    Label(TEXT("Plate ID"),Geometry.plate);
    Number(TEXT("Plate offset mm"),Geometry.plateOffset,-3,3,.5);
    for (int A=0;A<2;++A)
    {
        Panel=A?EB74Panel::RearGeometry:EB74Panel::FrontGeometry;
        auto& H=Geometry.hardware[A];
        const FString Prefix=A?TEXT("Rear "):TEXT("Front ");
        Label(*(Prefix+TEXT("arm ID")),H.arm);
        Number(*(Prefix+TEXT("arm drop mm")),H.armDrop,-4,4,.5);
        Fields.Last().AddedIn=8;
        Label(*(Prefix+TEXT("tower ID")),H.tower);
        Number(*(Prefix+TEXT("tower lift mm")),H.towerLift,-4,4,.5);
        Fields.Last().AddedIn=8;
        Label(*(Prefix+TEXT("axle type")),H.shaft);
        Label(A?TEXT("C block"):TEXT("A block"),H.forwardBlock);
        Label(A?TEXT("D block"):TEXT("B block"),H.aftBlock);
        Number(*(Prefix+TEXT("bar mm")),H.bar,0,2.5,.1,-1);
        Number(*(Prefix+TEXT("diff height")),H.diff,0,A?3:2,A?1:2,-1,true);
        for (int J=0;J<2;++J)
        {
            const int I=2*A+J;
            auto& W=Geometry.wheel[I];
            const FString End=A?(J?TEXT("RR "):TEXT("RL ")):(J?TEXT("FR "):TEXT("FL "));
            auto Add=[&](const TCHAR* Name,double& V,double Min,double Max,double Step=1){
                Number(*(End+Name),V,Min,Max,Step,-2,Step==1);
                Fields.Last().Corner=I;
                Fields.Last().DisplayName=Name;
            };
            auto Face=[&](const TCHAR* Name,bool& Reversed){
                auto& F=Fields.Emplace_GetRef(FB74Field{Panel,End+Name});
                F.Flag=&Reversed;
                F.Corner=I;
                F.DisplayName=Name;
                F.Options={{TEXT("Stock")},{TEXT("Reverse")}};
            };
            Add(TEXT("Toe trim °"),W.toe,-B74::Alignment::TrimLimit(I),B74::Alignment::TrimLimit(I),.1);
            Add(TEXT("Shim forward mm"),W.shim,-2,2,.5);
            Add(TEXT("Hex mm"),W.hex,4,9,.5);
            Add(TEXT("Axle height"),W.axle,0,3);
            if (A)
            {
                Add(TEXT("Hub forward mm"),W.hub,-2,2,.5);
                Add(TEXT("Link mount mm"),W.linkSpace,0,4,.5);
                Fields.Last().AddedIn=8;
            }
            else Add(TEXT("Caster block °"),W.caster,8,10);
            Add(A?TEXT("C out"):TEXT("A out"),W.forward.out,-2,2);
            Add(A?TEXT("C up"):TEXT("A up"),W.forward.up,-2,2);
            Add(A?TEXT("D out"):TEXT("B out"),W.aft.out,-2,2);
            Add(A?TEXT("D up"):TEXT("B up"),W.aft.up,-2,2);
            Add(A?TEXT("Inner hole"):TEXT("Inner column"),W.inner,1,A?3:2);
            if (A) Add(TEXT("Inner stack mm"),W.innerSpace,0,4,.5);
            else
            {
                auto Stud=[&](const TCHAR* Name,int& V,int Max){
                    auto& F=Fields.Emplace_GetRef(FB74Field{Panel,End+Name});
                    F.Stud=&V;
                    F.Max=Max;
                    F.Corner=I;
                    F.DisplayName=Name;
                    F.Integer=true;
                    F.Step=1;
                };
                Stud(TEXT("Row 0 = top"),S.suspension.front[I].hole,2);
                Stud(TEXT("Inner stack mm"),S.suspension.front[I].washers,3);
            }
            Face(TEXT("Inner face"),W.reverseInner);
            Add(TEXT("Outer hole"),W.outer,1,3);
            Add(TEXT("Outer stack mm"),W.outerSpace,0,4,.5);
            Face(TEXT("Outer face"),W.reverseOuter);
            if (!A)
            {
                Add(TEXT("Rack hole"),W.rackHole,1,2);
                Add(TEXT("Rack stack mm"),W.rackSpace,0,B74::Alignment::RackStack+4,.5);
                Face(TEXT("Rack face"),W.reverseRack);
                Face(TEXT("Plate face"),W.reversePlate);
                Add(TEXT("Plate stack mm"),W.plateSpace,0,4,.5);
            }
        }
    }
    return Fields;
}

TMap<FString,FString> B74Snapshot(const B74::Setup& Setup)
{
    auto S=Setup;
    TMap<FString,FString> Values;
    for (const auto& F:B74Fields(S)) if (!F.Stud) Values.Add(F.Key,F.Available(S)?F.SerializedValue():FString(TEXT("N/A")));
    Values.Add(TEXT("Horn"),S.innerHole?TEXT("Inner"):TEXT("Outer"));
    const TCHAR* Corners[]={TEXT("FL"),TEXT("FR"),TEXT("RL"),TEXT("RR")};
    for (int I=0;I<4;++I)
    {
        FString Name=Corners[I];
        const auto& A=S.suspension.corner[I];
        Values.Add(Name+TEXT(" collar"),FString::Printf(TEXT("%.15g"),A.collar));
        Values.Add(Name+TEXT(" link"),FString::Printf(TEXT("%.15g"),A.length));
        if (I>=2) continue;
        const auto& M=S.suspension.front[I];
        Values.Add(Name+TEXT(" hole"),FString::FromInt(M.hole+1));
        Values.Add(Name+TEXT(" spacers"),FString::FromInt(M.washers));
    }
    return Values;
}
