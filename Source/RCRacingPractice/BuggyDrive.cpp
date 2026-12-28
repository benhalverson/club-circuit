#include "BuggyDrive.h"
#include "B74Board.h"
#include "FlyskyRadio.h"
#include "DrivingHelp.h"
#include "B74SetupIdentity.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "Components/PrimitiveComponent.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "PhysicsProxy/SingleParticlePhysicsProxy.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"

struct FSteeringBridge
{
    FCriticalSection Lock;
    FFlyskySample Radio;
#if WITH_EDITOR
    bool bTrial = false;
#endif
    // Only the driver's trigger can request reverse. Chaos also applies
    // brake torque while idle, and a measured stop can command it separately.
    bool bBrakeHeld=false;
    float ReverseThrottle=0;
    B74::ControllerSource LocalSource=B74::ControllerSource::Keyboard;
    bool bTiming = false;
    TArray<FPracticeSample> Samples;
    B74::Setup Settings;
    B74::Landing Landing;
    B74::DriveStats Stats;
    TOptional<B74::Pass> Pass;
    FVector StockInertia=FVector::ZeroVector;
    // Published Chaos output can trail the physics thread by several substeps.
    TStaticArray<FB74Frame,32> Frames{};
    uint32 Head=0;
};

TArray<double> UBuggyDrive::DriveMetrics() const
{
    FScopeLock Guard(&Bridge->Lock);
    return TArray<double>(Bridge->Stats.data.data(),B74::DriveStats::Count);
}

B74::Landing UBuggyDrive::LandingResult() const
{
    FScopeLock Guard(&Bridge->Lock);
    return Bridge->Landing;
}

B74::Setup UBuggyDrive::AppliedSetup() const
{
    FScopeLock Guard(&Bridge->Lock);
    return Bridge->Settings;
}

TMap<FString,FString> UBuggyDrive::AppliedSetupSnapshot() const
{
    if (!Bridge) return {};
    auto Values=B74Snapshot(AppliedSetup());
    SetupSource.Record(Values);
    return Values;
}

void UBuggyDrive::StartPass(B74::TestMode Mode)
{
    FScopeLock Guard(&Bridge->Lock);
    Bridge->Pass.Emplace().mode=Mode;
}

B74::Pass UBuggyDrive::PassStatus() const
{
    FScopeLock Guard(&Bridge->Lock);
    return Bridge->Pass.IsSet()?Bridge->Pass.GetValue():B74::Pass{};
}

namespace
{
bool StoppedOnGround(const UChaosVehicleMovementComponent& Movement)
{
    // Same 5 cm/s stop threshold as the measured braking pass. A slide or
    // an airborne pitch correction must still count as braking.
    constexpr double StopSpeed = 5.;
    if (Movement.GetOwner()->GetVelocity().SizeSquared() > StopSpeed*StopSpeed) return false;
    const auto* Wheels=Cast<UChaosWheeledVehicleMovementComponent>(&Movement);
    if (!Wheels) return false;
    for (int32 I=0; I<Wheels->GetNumWheels(); ++I)
        if (Wheels->GetWheelState(I).bInContact) return true;
    return false;
}

void ApplyMass(UChaosVehicleMovementComponent& Component,FSteeringBridge& Bridge)
{
    auto* Root=Cast<UPrimitiveComponent>(Component.GetOwner()->GetRootComponent());
    auto* Body=Root?Root->GetBodyInstance():nullptr;
    if (!Body) return;
    auto Mass=B74::Weigh(Bridge.Settings.power);
    auto Vector=[](B74::Point P){return FVector(P.x,P.y,P.z);};
    Component.Mass=Mass.grams*.001;
    Component.CenterOfMassOverride=Vector(Mass.center)*.1;
    FPhysicsCommand::ExecuteWrite(Body->GetPhysicsActor(),[&](const FPhysicsActorHandle& Actor){
        if (Bridge.StockInertia.IsZero()) Bridge.StockInertia=Body->GetBodyInertiaTensor();
        auto COM=FPhysicsInterface::GetComTransformLocal_AssumesLocked(Actor);
        COM.SetTranslation(Component.CenterOfMassOverride+Body->COMNudge);
        FPhysicsInterface::SetComLocalPose_AssumesLocked(Actor,COM);
        FPhysicsInterface::SetMass_AssumesLocked(Actor,Component.Mass);
        FPhysicsInterface::SetMassSpaceInertiaTensor_AssumesLocked(Actor,Bridge.StockInertia+Vector(Mass.inertiaDelta));
    });
}
}

#if WITH_EDITOR
bool UBuggyDrive::PrepareTrial(const B74::Setup& Setup)
{
    if (!Recorder || !Bridge || !Movement || TimedRun() || TrialInput) return false;
    {
        FScopeLock Guard(&Bridge->Lock);
        Bridge->Settings = Setup;
        Bridge->bTrial = true;
    }
    ApplyMass(*Movement, *Bridge);
    TrialInput.Emplace();
    bRadioDriveObserved = true; // Synthetic input cannot confirm a physical drive.
    return true;
}
#endif

void UBuggyDrive::AdoptControls(UBuggyDrive& Old)
{
    Radio = MoveTemp(Old.Radio);
    bStandEditing = Old.bStandEditing;
    if (Old.Bridge && Bridge)
    {
        B74::Setup Settings;
        {
            FScopeLock Guard(&Old.Bridge->Lock);
            Settings = Old.Bridge->Settings;
        }
        SetupRevision=Old.SetupRevision;
        SetupSource=Old.SetupSource;
        {
            FScopeLock Guard(&Bridge->Lock);
            Bridge->Settings=Settings;
        }
        ApplyMass(*Movement,*Bridge);
    }
}

Flysky::Recovery UBuggyDrive::TakeRecovery()
{
    const auto Action = Requested;
    Requested = Flysky::Recovery::None;
    return Action;
}

bool UBuggyDrive::TimedRun() const
{
    if (!Bridge) return false;
    FScopeLock Guard(&Bridge->Lock);
    return Bridge->bTiming || Bridge->Pass.IsSet();
}

FString UBuggyDrive::StartTiming()
{
    if (!Bridge) return {};
    FScopeLock Guard(&Bridge->Lock);
    Bridge->bTiming = true;
    const auto& S = Bridge->Settings;
    const FString Identity = DescribeB74Setup(S,SetupRevision);
    return FString::Printf(TEXT("%s / EPA %.6f %.6f / %s horn hole"), *Identity, S.leftEPA, S.rightEPA,
        S.innerHole ? TEXT("inner") : TEXT("outer"));
}

TArray<FPracticeSample> UBuggyDrive::TakeTimingSamples()
{
    if (!Bridge) return {};
    FScopeLock Guard(&Bridge->Lock);
    return MoveTemp(Bridge->Samples);
}

struct FJumpRecorder
{
    FCriticalSection Lock;
    TArray<FJumpStep> Pending;
};

TArray<FJumpStep> UBuggyDrive::ConsumeJumpSteps()
{
    if (!Recorder) return {};
    FScopeLock Guard(&Recorder->Lock);
    return MoveTemp(Recorder->Pending);
}

namespace
{
    class FBuggySimulation final : public UChaosWheeledVehicleSimulation
    {
    public:
        TSharedPtr<FJumpRecorder, ESPMode::ThreadSafe> Recorder;
        TSharedPtr<FSteeringBridge, ESPMode::ThreadSafe> Bridge;
        B74::Steering SteeringModel;
        B74::Powertrain Controller;
        Chaos::FSimpleEngineConfig EngineConfig;
        Chaos::FSimpleTransmissionConfig TransmissionConfig;
        FFlyskySample RadioStep;
        bool bRadioEndpoints=false;
        double Lateral[4]{};
        B74::Reading Rest;
        bool HaveRest=false;
        FJumpStep InProgress;
        FVector PreviousVelocity=FVector::ZeroVector;
        float PreviousStepSeconds=0;
        float StepSeconds=0;
        bool bBaseline = false;
        double Clock = 0;

        virtual void UpdateState(float Dt, const FChaosVehicleAsyncInput& Data, Chaos::FRigidBodyHandle_Internal* Handle) override
        {
            UChaosWheeledVehicleSimulation::UpdateState(Dt, Data, Handle);
            if (!Bridge || !Data.Proxy || !Data.Proxy->GetSolverBase()) return;
            FScopeLock Guard(&Bridge->Lock);
            if (Bridge->bTiming)
                Bridge->Samples.Add({Data.Proxy->GetSolverBase()->GetSolverTime(),
                    FVector2D(VehicleState.VehicleWorldTransform.GetLocation()), VehicleState.VehicleWorldVelocity.Size2D()});
        }

        virtual void ProcessSteering(const FControlInputs& Input) override
        {
            if (PVehicle->Wheels.Num()!=4 || !Bridge)
            {
                UChaosWheeledVehicleSimulation::ProcessSteering(Input);
                return;
            }
            B74::Setup Settings;
            {
                FScopeLock Guard(&Bridge->Lock);
                Settings=Bridge->Settings;
            }
            // Apply to per-vehicle wheel state, never to the shared Blueprint
            // config or surface material. Rebase on the configured values each
            // step so recovery and setup reloads cannot compound the ratios.
            for (int I=0;I<4;++I)
            {
                auto& Wheel=PVehicle->Wheels[I];
                const auto Response=Settings.tires[I/2].Response();
                const auto& Stock=Wheel.Setup();
                Wheel.FrictionMultiplier=Stock.FrictionMultiplier*Response.grip;
                Wheel.CorneringStiffness=Stock.CorneringStiffness*Response.cornering;
                Wheel.LateralSlipGraphMultiplier=Stock.LateralSlipGraphMultiplier*Response.cornering;
            }
            auto& Model=SteeringModel;
            const auto& Servo=Settings.power.servo;
            Model.cal.speed=Servo.speed*Servo.volts/7.4;
            Model.cal.deadband=Servo.deadband;
            double Trace[4],Travel[4]{};
            for (int I=0;I<4;++I)
                Trace[I]=FMath::Clamp(10.*PVehicle->GetSuspension(I).GetSuspensionOffset(),-B74::Droop,B74::Bump);
            B74::ShockStop Stops[4]{};
            Model.StepWithSolver(StepSeconds,RadioStep.bOverride ? RadioStep.Controls.Steering : Input.SteeringInput,
                Settings,bRadioEndpoints ? B74::Source::Radio : B74::Source::Local,
                [&](double Shaft,B74::Pose& Candidate)
                {
                    return B74::Fit(Candidate,Settings,Shaft,Model.cal,Trace,Travel,B74::Z,Stops);
                });
            const bool FitOK=StepSeconds>0 && !Model.failed;
            const auto& Fitted=Model.pose;
            if (!HaveRest) HaveRest=B74::Settle(Settings,Rest);
            float StockLoad[4]{};
            int Contacts=0;
            bool Bottom=false;
            double Grip=0;
            for (int I=0;I<4;++I)
            {
                auto& Wheel=PVehicle->Wheels[I];
                // InContact now describes stock load, not geometric contact.
                if (!WheelState.TraceResult[I].bBlockingHit) continue;
                StockLoad[I]=Wheel.GetWheelLoadForce();
                const auto& Spring=PVehicle->GetSuspension(I);
                double Correction=0.;
                if (FitOK)
                {
                    const auto Path=B74::Reaction(I,Settings.suspension,Fitted.Wheel(I));
                    const auto& Shock=Settings.suspension.shocks[I/2];
                    // The Chaos force already includes the stock damper.
                    // Isolate its signed contribution and add only the difference.
                    const double Damper=Spring.GetSuspensionForce()-Spring.GetLastDisplacement()*Spring.Setup().SpringRate;
                    const double Stop=Stops[I].overrun;
                    Bottom |= Stops[I].bottom;
                    Correction=100.*(B74::Spring(I,Travel[I],Settings.suspension.corner[I].collar,Shock,&Settings.suspension)
                        - B74::WheelRate*(Trace[I]+B74::Droop)+Stop*4.)+Lateral[I]*Path.slope
                        +Damper*(Shock.Damping(I>=2)-1.);
                }
                const double Normal=B74::SupportedLoad(Spring.GetSuspensionForce(),Correction,FitOK,Stops[I].extended);
                AddForceAtPosition(VehicleState.VehicleUpAxis*(Normal-Spring.GetSuspensionForce()),
                    WheelState.WheelWorldLocation[I]+Spring.Setup().SuspensionForceOffset);
                Wheel.SetWheelLoadForce(Normal);
                if (Normal>0) { ++Contacts; Grip+=Wheel.GetSurfaceFriction(); }
            }
            BalanceRollBars(StockLoad,Settings.suspension.geometry);
            if (HaveRest)
            {
                FScopeLock Guard(&Bridge->Lock);
                Bridge->Landing.Sample(StepSeconds,Contacts,VehicleState.VehicleWorldVelocity.Size2D()*.01,
                    VehicleState.VehicleWorldVelocity.Z*.01,VehicleState.VehicleWorldTransform.Rotator().Pitch,
                    Contacts?Grip/Contacts:0,Travel,Rest.travel,Bottom);
            }
            for (int32 I=0; I<4; ++I)
                PVehicle->Wheels[I].SetSteeringAngle(Model.pose.Wheel(I).yaw);
            UpdateContactPatches();
            const double SampleTime=Recorder?InProgress.Time:-1.;
            if (Recorder)
            {
                // Publish a complete substep atomically. The game thread
                // may drain Pending between ApplyInput and ProcessSteering.
                auto& Sample=InProgress;
#if WITH_EDITOR
                Sample.Yaw=VehicleState.VehicleWorldTransform.Rotator().Yaw;
                Sample.LeftDegrees=Model.pose.Wheel(0).yaw;
                Sample.RightDegrees=Model.pose.Wheel(1).yaw;
                // Project the fitted tire cylinders onto the two horizontal axes
                // of the heading frame, including body roll, pitch and wheel yaw.
                const auto Heading=FRotator(0.,Sample.Yaw,0.).Vector();
                const auto& Body=VehicleState.VehicleWorldTransform;
                const auto Along=Body.InverseTransformVectorNoScale(Heading);
                const auto Across=Body.InverseTransformVectorNoScale(FVector::CrossProduct(FVector::UpVector,Heading));
#endif
                Sample.Roll=VehicleState.VehicleWorldTransform.Rotator().Roll;
                Sample.bSuspensionFitted=FitOK;
                const auto Up=VehicleState.VehicleWorldTransform.InverseTransformVectorNoScale(FVector::UpVector);
                for (int I=0;I<4;++I)
                {
                    const auto& W=Model.pose.Wheel(I);
#if WITH_EDITOR
                    auto Extent=[&](FVector Axis) {
                        return -.1*B74::WheelBottomMM(I,W,{-Axis.X,-Axis.Y,-Axis.Z},0.);
                    };
                    Sample.FrontExtent=FMath::Max(Sample.FrontExtent,Extent(Along));
                    Sample.BackExtent=FMath::Max(Sample.BackExtent,Extent(-Along));
                    Sample.LeftExtent=FMath::Max(Sample.LeftExtent,Extent(-Across));
                    Sample.RightExtent=FMath::Max(Sample.RightExtent,Extent(Across));
#endif
                    Sample.WheelBottomMM.Add(B74::WheelBottomMM(I,W,{Up.X,Up.Y,Up.Z},Sample.Position.Z*10.));
                    Sample.TravelMM.Add(W.travel.z);
                    Sample.LoadN.Add(.01*PVehicle->Wheels[I].GetWheelLoadForce());
                    Sample.CamberDegrees.Add((I%2?-1:1)*FMath::Asin(B74::Axle(W).z)/B74::Rad);
                    Sample.RollCenterMM.Add(B74::Reaction(I,Settings.suspension,W).centerHeight);
                    const auto& Wheel=PVehicle->Wheels[I];
                    // Chaos refreshes the surface coefficient from this trace
                    // when applying friction, after this sample is recorded.
                    const auto* Material=WheelState.TraceResult[I].PhysMaterial.Get();
                    const float Surface=Material?Material->Friction:Wheel.GetSurfaceFriction();
                    Sample.EffectiveGrip.Add(Wheel.InContact()?Surface*Wheel.FrictionMultiplier:0.f);
                    float Slip=0;
                    if (WheelState.TraceResult[I].bBlockingHit)
                    {
                        // Use the same patch velocity as Chaos, retaining the side of the slip.
                        const auto Velocity=FRotator(0,Wheel.SteeringAngle,0).UnrotateVector(WheelState.LocalWheelVelocity[I]);
                        if (FMath::Abs(Velocity.Y)>.05)
                            Slip=FMath::RadiansToDegrees(FMath::Atan2(Velocity.Y,FMath::Abs(Velocity.X)));
                        const FVector Normal=WheelState.TraceResult[I].ImpactNormal;
                        Sample.MaxSurfaceSlopeDegrees=FMath::Max(Sample.MaxSurfaceSlopeDegrees,
                            FMath::RadiansToDegrees(FMath::Atan2(Normal.Size2D(),Normal.Z)));
                    }
                    Sample.SlipDegrees.Add(Slip);
                }
                FScopeLock SampleLock(&Recorder->Lock);
                if (Recorder->Pending.Num()>=256) Recorder->Pending.Reset();
                Recorder->Pending.Add(MoveTemp(InProgress));
            }
            FScopeLock Guard(&Bridge->Lock);
            Bridge->Frames[Bridge->Head++ % Bridge->Frames.Num()]={Model.pose,Settings,Model.command,Model.target,Model.angle,
                Model.stopped,Model.failed,true,SampleTime};
        }

        virtual void ApplyInput(const FControlInputs& LocalInput, float Dt) override
        {
            // Latch a single radio sample for both drivetrain and steering.
            FControlInputs Input=LocalInput;
            B74::Power Power;
            auto Source=B74::ControllerSource::Keyboard;
            float ReverseThrottle=0;
            if (Bridge)
            {
                FScopeLock Guard(&Bridge->Lock);
                RadioStep=Bridge->Radio;
                bRadioEndpoints=RadioStep.bOverride;
#if WITH_EDITOR
                // The driver requests fractions of the saved endpoints. A real
                // transmitter has already applied its own endpoint settings.
                if (Bridge->bTrial) bRadioEndpoints=false;
#endif
                ReverseThrottle=Bridge->ReverseThrottle;
                Source=RadioStep.bOverride?B74::ControllerSource::Flysky:Bridge->LocalSource;
                Power=Bridge->Settings.power;
            }
            if (RadioStep.bOverride)
            {
                Input.SteeringInput=RadioStep.Controls.Steering;
                Input.ThrottleInput=RadioStep.Controls.Throttle;
                Input.BrakeInput=RadioStep.Controls.Brake;
                Input.HandbrakeInput=0;
            }
            if (ReverseThrottle>0)
            {
                Input.ThrottleInput=ReverseThrottle;
                Input.BrakeInput=0;
            }
            if (Bridge && PVehicle->HasEngine() && PVehicle->HasTransmission() && PVehicle->Wheels.Num()==4)
            {
                auto& Engine=PVehicle->GetEngine();
                auto& Wheel=PVehicle->Wheels.Last();
                double RPM=FMath::Abs(Wheel.GetWheelRPM())*Power.gear.Ratio();
                {
                    FScopeLock Guard(&Bridge->Lock);
                    if (Bridge->Pass)
                    {
                        auto& Test=Bridge->Pass.GetValue();
                        FVector Location=VehicleState.VehicleWorldTransform.GetLocation();
                        Test.Sample(Dt,Location.X*.01,Location.Y*.01,VehicleState.VehicleWorldVelocity.Size2D()*.01,
                            Engine.GetEngineRPM(),Wheel.GetSurfaceFriction(),Input.ThrottleInput,Source);
                        bRadioEndpoints=Test.UseRadioEndpoints(RadioStep.bOverride);
                        if (Test.data[B74::Seven]>=0 && Test.mode!=B74::Acceleration)
                        {
                            Input.ThrottleInput=0;
                            Input.BrakeInput=Test.mode==B74::Braking?1:0;
                        }
                    }
                }
                auto Out=Controller.Step(Power,Dt,Input.ThrottleInput,Input.BrakeInput,bRadioEndpoints,RPM);
                Input.ThrottleInput=Out.throttle;
                Input.BrakeInput=Out.brake;
                EngineConfig.MaxRPM=uint16(FMath::RoundToInt(Out.rpmLimit));
                Engine.SetMaxTorque(Out.peakTorque);
                TransmissionConfig.FinalDriveRatio=Power.gear.internal;
                TransmissionConfig.ForwardRatios[0]=TransmissionConfig.ReverseRatios[0]=Power.gear.spur/Power.gear.pinion;
            }
            StepSeconds=Dt;
            UChaosWheeledVehicleSimulation::ApplyInput(Input, Dt);
            // UpdateState has already traced every wheel, but no forces or
            // wheel rotation for this step have been integrated yet.
            if (Recorder)
            {
                InProgress=FJumpStep{};
                auto& Step=InProgress;
                Step.Time = Clock;
                Clock += Dt;
                Step.Position = VehicleState.VehicleWorldTransform.GetLocation();
                Step.Speed = VehicleState.VehicleWorldVelocity.Size();
                if (PreviousStepSeconds>0)
                    Step.LateralG=((VehicleState.VehicleWorldVelocity-PreviousVelocity) | VehicleState.VehicleRightAxis)
                        /(980.*PreviousStepSeconds);
                PreviousVelocity=VehicleState.VehicleWorldVelocity;
                PreviousStepSeconds=Dt;
                Step.Pitch = VehicleState.VehicleWorldTransform.Rotator().Pitch;
                Step.PitchRate = -FMath::RadiansToDegrees(VehicleState.VehicleWorldAngularVelocity | VehicleState.VehicleRightAxis);
                Step.Throttle = Input.ThrottleInput;
                Step.Brake = Input.BrakeInput;
                Step.Steering = Input.SteeringInput;
#if WITH_EDITOR
                Step.TriggerThrottle = RadioStep.Controls.Throttle;
                Step.TriggerBrake = RadioStep.Controls.Brake;
#endif
                for (int32 I = 0; I < PVehicle->Wheels.Num(); ++I)
                {
                    const auto& Wheel = PVehicle->Wheels[I];
                    Step.Omega.Add(Wheel.GetAngularVelocity());
                    if (!Wheel.InContact()) continue;
#if WITH_EDITOR
                    // Preserve the suspension trace before UpdateContactPatches
                    // shifts the friction application point for the fitted hub.
                    if (I<4) Step.WheelImpacts[I] = FVector2D(WheelState.TraceResult[I].ImpactPoint);
#endif
                    if (!Step.Contacts) Step.Impact = WheelState.TraceResult[I].ImpactPoint;
                    Step.Contacts |= 1 << I;
                }
            }
            // Stock Chaos squares throttle before applying the torque curve.
            // Preserve the transmitter curve on the ground as well as in flight.
            if ((RadioStep.bOverride || (!bBaseline && VehicleState.bVehicleInAir)) &&
                PVehicle->Wheels.Num() == 4 && PVehicle->HasEngine())
                PVehicle->GetEngine().SetThrottle(Input.ThrottleInput);
        }

        void BalanceRollBars(const float (&StockLoad)[4],const B74::GeometryPackage& Geometry)
        {
            // Chaos 5.9 already applied the bar couple to the chassis, but
            // its wheel loads omit the bar. Replace the applied couple by
            // the fitted, load-limited one, including when the bar is removed.
            static const auto* Disabled=IConsoleManager::Get().FindConsoleVariable(TEXT("p.Vehicle.DisableRollbarForces"));
            if (Disabled && Disabled->GetBool()) return;
            for (const auto& Axle:PVehicle->GetAxles())
            {
                const auto& Pair=Axle.Setup.WheelIndex;
                if (Pair.Num()!=2) continue;
                const int A=Pair[0], B=Pair[1];
                auto& Left=PVehicle->Wheels[A];
                auto& Right=PVehicle->Wheels[B];
                const float Requested=(StockLoad[A]-StockLoad[B])*Axle.Setup.RollbarScaling;
                const double Demand=Requested*Geometry.hardware[A/2].BarScale(A>=2);
                const auto BeforeLeft=Left.GetWheelLoadForce();
                const auto BeforeRight=Right.GetWheelLoadForce();
                const float Transfer=B74::BarTransfer(Demand,BeforeLeft,BeforeRight);
                Left.SetWheelLoadForce(BeforeLeft+Transfer);
                Right.SetWheelLoadForce(BeforeRight-Transfer);
                if (Recorder)
                {
                    // Measure the wheel write itself, independently of the requested transfer.
                    auto& Bar=A<2?InProgress.FrontBar:InProgress.RearBar;
                    Bar.LeftBeforeN=.01f*BeforeLeft;
                    Bar.RightBeforeN=.01f*BeforeRight;
                    Bar.RequestedN=.01f*Requested;
                    Bar.AppliedN=.01f*(Left.GetWheelLoadForce()-BeforeLeft);
                    Bar.bLimited=Transfer!=float(Demand);
                }
                if (Transfer==Requested) continue;
                for (int I:{A,B})
                {
                    const FVector Anchor=WheelState.WheelWorldLocation[I]+PVehicle->Suspension[I].Setup().SuspensionForceOffset;
                    AddForceAtPosition(VehicleState.VehicleUpAxis*((I==A?1:-1)*(Transfer-Requested)),Anchor);
                }
            }
        }

        void UpdateContactPatches()
        {
            // Shift the friction application point and its tangential velocity
            // together. Keep Chaos suspension traces at the spring anchors.
            if (Bridge && PVehicle->Wheels.Num()==4)
            {
                const auto& BodyPose=VehicleState.VehicleWorldTransform;
                for (int32 I=0;I<4;++I)
                {
                    if (!PVehicle->Wheels[I].InContact()) continue;
                    auto& Hit=WheelState.TraceResult[I];
                    auto Offset=B74::Contact(SteeringModel.pose.Wheel(I))-B74::Suspension(I).center;
                    FVector Shift=BodyPose.TransformVectorNoScale(FVector(Offset.x,Offset.y,0)*.1);
                    Shift=FVector::VectorPlaneProject(Shift,Hit.Normal);
                    Hit.ImpactPoint+=Shift;
                    WheelState.WheelWorldLocation[I]+=Shift;
                    WheelState.LocalWheelVelocity[I]+=BodyPose.InverseTransformVectorNoScale(
                        FVector::CrossProduct(VehicleState.VehicleWorldAngularVelocity,Shift));
                }
            }
        }

        // Mechanical simulation has supplied wheel torques in kg cm²/s².
        // Apply this vehicle's hardware before either contact or free spin.
        void ApplyDrivetrain(float Dt)
        {
            auto& Wheels=PVehicle->Wheels;
            B74::DriveForces Forces;
            double Omega[4];
            double Inertia=.5*.050*3.25*3.25+.055;
            for (int I=0;I<4;++I)
            {
                Omega[I]=Wheels[I].GetAngularVelocity();
                Forces.drive[I]=Wheels[I].GetDriveTorque();
                Forces.brake[I]=Wheels[I].GetBrakeTorque();
                if (Wheels[I].InContact()) Inertia=FMath::Min(Inertia,double(Wheels[I].Inertia));
            }
            using Stats=B74::DriveStats;
            FScopeLock Guard(&Bridge->Lock);
            Forces.Resolve(Bridge->Settings.drivetrain,Omega,Dt,Inertia);
            auto& Metrics=Bridge->Stats.data;
            Bridge->Stats.Corner(VehicleState.VehicleWorldVelocity.Size2D()*.01,
                FMath::Abs(FMath::RadiansToDegrees(VehicleState.VehicleWorldAngularVelocity.Z)));
            for (int I=0;I<4;++I)
            {
                auto& Wheel=Wheels[I];
                if (Wheel.InContact() && Wheel.GetWheelLoadForce()>UE_SMALL_NUMBER &&
                    (Forces.transfer[I/2]!=0 || Forces.transfer[2]!=0))
                {
                    const double Road=FRotator(0,Wheel.SteeringAngle,0).UnrotateVector(WheelState.LocalWheelVelocity[I]).X;
                    Forces.BlendBrake(I,Road);
                }
                Wheel.SetDriveTorque(Forces.drive[I]);
                if (Wheel.GetBrakeTorque()!=Forces.brake[I]) Wheel.SetBrakeTorque(Forces.brake[I],Wheel.bEngineBraking);
            }
            for (int A=0;A<2;++A)
            {
                const double Spread=FMath::Abs(Omega[2*A]-Omega[2*A+1])*60/(2*B74::Rad*180);
                auto& RPM=Metrics[Stats::FrontRPM+A];
                RPM=FMath::Max(RPM,Spread);
                auto& Torque=Metrics[Stats::FrontTorque+A];
                Torque=FMath::Max(Torque,FMath::Abs(Forces.transfer[A])*.0001);
            }
            if (Forces.slipping) Metrics[Stats::SlipMS]+=Dt*1000.;
        }

        virtual void ApplyWheelFrictionForces(float Dt) override
        {
            auto& Wheels = PVehicle->Wheels;
            const bool CanIntegrate=Dt>0 && Wheels.Num()==4 && PVehicle->HasEngine() && PVehicle->HasTransmission();
            if (Bridge && CanIntegrate) ApplyDrivetrain(Dt);
            float Before[4]{};
            if (CanIntegrate)
                for (int I=0;I<4;++I) Before[I]=Wheels[I].Omega;

            UChaosWheeledVehicleSimulation::ApplyWheelFrictionForces(Dt);
            if (Wheels.Num()!=4) return;
            for (int I=0;I<4;++I)
            {
                auto& W=Wheels[I];
                Lateral[I]=W.InContact()?FRotator(0,W.SteeringAngle,0).RotateVector(W.GetForceFromFriction()).Y:0;
            }
            if (!CanIntegrate || bBaseline) return;
            if (Bridge)
            {
                // Chaos updates patch velocity during the friction pass.
                FScopeLock Guard(&Bridge->Lock);
                auto& Metrics=Bridge->Stats.data;
                for (int I=0;I<4;++I)
                {
                    auto& W=Wheels[I];
                    if (!W.InContact() || W.GetWheelLoadForce()<=UE_SMALL_NUMBER) continue;
                    const double Slip=100.*FMath::Abs(W.GetSlipMagnitude())/FMath::Max(50.,double(FMath::Abs(W.GetRoadSpeed())));
                    Metrics[I]=FMath::Max(Metrics[I],Slip);
                }
            }
            // Replace Chaos's capped spin increment on each unloaded wheel,
            // including an inside wheel lifted in a turn.
            auto& Gearbox = PVehicle->GetTransmission();
            const float Ratio = FMath::Abs(Gearbox.GetGearRatio(Gearbox.GetCurrentGear()));
            const float Limit = Ratio > UE_SMALL_NUMBER ?
                PVehicle->GetEngine().Setup().MaxRPM * (UE_TWO_PI / 60.f) / Ratio : MAX_flt;
            // Provisional kg cm² per corner, at wheel speed. A 50 g wheel
            // at 3.25 cm (solid disk) plus 0.055 for the coupled drivetrain.
            constexpr float Inertia = .5f * .050f * 3.25f * 3.25f + .055f;
            float DeltaMomentum = 0;
            for (int32 I = 0; I < 4; ++I)
            {
                auto& Wheel = Wheels[I];
                if (Wheel.InContact() && Wheel.GetWheelLoadForce()>UE_SMALL_NUMBER) continue;
                const float After = B74::FreeSpin(Before[I],Wheel.GetDriveTorque(),Wheel.GetBrakeTorque(),Dt,Inertia,Limit);
                Wheel.SetAngularPosition(Wheel.AngularPosition + (After - Wheel.Omega)*Dt);
                Wheel.SetAngularVelocity(After);
                DeltaMomentum += (After - Before[I]) * Inertia;
            }
            // The stock B74 has no input-dependent pitch torque. Positive
            // wheel spin is about local +Y, so the chassis reacts about -Y.
            if (DeltaMomentum!=0) AddTorqueInRadians(VehicleState.VehicleRightAxis * (-DeltaMomentum / Dt));
        }
    };

    // The inherited Blueprint pawn owns a stock native movement subobject.
    // Use its protected member pointer without downcasting the component.
    struct FSimulationAccess : UChaosWheeledVehicleMovementComponent
    {
        static void Install(UChaosVehicleMovementComponent& Component, const TSharedPtr<FJumpRecorder, ESPMode::ThreadSafe>& Recorder,
            const TSharedPtr<FSteeringBridge, ESPMode::ThreadSafe>& Bridge)
        {
            if (Component.GetClass() != UChaosWheeledVehicleMovementComponent::StaticClass()) return;
            auto* Body = Cast<UPrimitiveComponent>(Component.GetOwner()->GetRootComponent());
            if (!Body || !Body->GetBodyInstance()) return;
            ApplyMass(Component,*Bridge);
            FPhysicsCommand::ExecuteWrite(Body->GetBodyInstance()->GetPhysicsActor(), [&](const FPhysicsActorHandle&) {
                auto& Slot = Component.*(&FSimulationAccess::VehicleSimulationPT);
                if (!Slot || !Slot->PVehicle) return;
                // Before the pawn's first simulation, retain the configured
                // engine, transmission, tires, springs and constraint handles.
                auto Replacement = MakeUnique<FBuggySimulation>();
                Replacement->Bridge = Bridge;
                Replacement->Recorder = Recorder;
                // Chaos configs may be shared with the Blueprint. Own the
                // mutable curves and ratios for this simulation only.
                if (Slot->PVehicle->HasEngine() && Slot->PVehicle->HasTransmission())
                {
                    auto& Engine=Slot->PVehicle->GetEngine();
                    auto& Box=Slot->PVehicle->GetTransmission();
                    Replacement->EngineConfig=Engine.Setup();
                    Replacement->TransmissionConfig=Box.Setup();
                    Engine.SetupPtr=&Replacement->EngineConfig;
                    Box.SetupPtr=&Replacement->TransmissionConfig;
                }
                Replacement->bBaseline = Recorder.IsValid() && FParse::Param(FCommandLine::Get(), TEXT("JumpBaseline"));
                // The inherited vehicle may request legacy forces at hub
                // height. Apply tire force at the moving ground patch.
                if (Recorder) UE_LOG(LogTemp,Display,TEXT("B74 contact patch, inherited legacy position %d"),
                    int32(Slot->PVehicle->bLegacyWheelFrictionPosition));
                Slot->PVehicle->bLegacyWheelFrictionPosition=false;
                Replacement->Init(Slot->PVehicle);
                Replacement->UpdateConstraintHandles(static_cast<UChaosWheeledVehicleSimulation&>(*Slot).ConstraintHandles);
                Slot = MoveTemp(Replacement);
            });
        }
    };
}

UBuggyDrive::UBuggyDrive()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

void UBuggyDrive::BeginPlay()
{
    Super::BeginPlay();
    Movement = GetOwner()->FindComponentByClass<UChaosVehicleMovementComponent>();
    if (!ensure(Movement)) return;
#if WITH_EDITOR
    if (FParse::Param(FCommandLine::Get(), TEXT("CarpetTest")) ||
        FParse::Param(FCommandLine::Get(), TEXT("B74Race")))
        Recorder = MakeShared<FJumpRecorder, ESPMode::ThreadSafe>();
#endif
    Bridge=MakeShared<FSteeringBridge, ESPMode::ThreadSafe>();
    LoadSteeringSetup();
    Radio=FFlyskyRadio::Create(GetWorld()->GetGameViewport());
    FSimulationAccess::Install(*Movement, Recorder, Bridge);
    PhysicsCreated = GlobalCreatePhysicsDelegate.AddWeakLambda(this, [this](UActorComponent* Created) {
        if (Created == Movement) FSimulationAccess::Install(*Movement, Recorder, Bridge);
    });
    AddTickPrerequisiteActor(GetOwner());
    DefaultSteering = Movement->SteeringInputRate;
    Movement->SteeringInputRate.InputCurveFunction = EInputFunctionType::LinearFunction;
    Movement->SteeringInputRate.FallRate = 10000.f;

    // A brake press keeps its role through the stop.
    Movement->bReverseAsBrake = false;
    Movement->SetUseAutomaticGears(false);
    Movement->SetTargetGear(1, true);
}

void UBuggyDrive::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(DeltaTime, TickType, TickFunction);
    if (!Movement) return;

    const auto* Pawn = Cast<APawn>(GetOwner());
    auto* Player = Pawn ? Pawn->GetController<APlayerController>() : nullptr;
    if (Player)
    {
        if (DrivingHelp::Pressed(HeldKeys,Player,EKeys::F1) ||
            (DrivingHelp::Pressed(HeldKeys,Player,EKeys::Slash) &&
            (Player->IsInputKeyDown(EKeys::LeftShift) || Player->IsInputKeyDown(EKeys::RightShift))))
            bHelp=!bHelp;
        if (DrivingHelp::Pressed(HeldKeys,Player,EKeys::Escape)) bHelp=false;
    }
    const float LocalThrottle=Movement->GetThrottleInput(), LocalBrake=Movement->GetBrakeInput();
    const bool LocalIdle=FMath::IsNearlyZero(LocalThrottle) &&
        FMath::IsNearlyZero(LocalBrake) && !Movement->GetHandbrakeInput() &&
        FMath::Abs(Movement->GetSteeringInput())<.03f;
    auto Sample=Radio?Radio->Tick(Player,DeltaTime,LocalIdle,bHelp || bStandEditing || bMarshalHold):FFlyskySample{};
#if WITH_EDITOR
    // A trial sends normalized transmitter commands through the same steering,
    // motor, ESC and airborne physics as the physical radio.
    if (TrialInput) Sample={true, *TrialInput};
#endif
    bControlsReleased=LocalIdle && Sample.Controls.Neutral();
    if (Sample.Action!=Flysky::Recovery::None) Requested=Sample.Action;
    if (bMarshalHold) Sample={true,{}};
    const float Brake=Sample.bOverride ? Sample.Controls.Brake : LocalBrake;
    const float Throttle=Sample.bOverride ? Sample.Controls.Throttle : LocalThrottle;
    bool bBackUp=false;
    if (Bridge)
    {
        // Keep the last longitudinal input source through neutral and auto braking.
        const bool Keyboard=Player && (Player->IsInputKeyDown(EKeys::W) || Player->IsInputKeyDown(EKeys::S) ||
            Player->IsInputKeyDown(EKeys::Up) || Player->IsInputKeyDown(EKeys::Down));
        const bool Gamepad=Player && (Player->GetInputAnalogKeyState(EKeys::Gamepad_RightTriggerAxis)>.02f ||
            Player->GetInputAnalogKeyState(EKeys::Gamepad_LeftTriggerAxis)>.02f);
        const bool bPressed=Brake>UE_KINDA_SMALL_NUMBER;
        const bool bStartReverse=bPressed && !Bridge->bBrakeHeld && StoppedOnGround(*Movement);
        FScopeLock Guard(&Bridge->Lock);
        if (Keyboard) Bridge->LocalSource=B74::ControllerSource::Keyboard;
        else if (Gamepad) Bridge->LocalSource=B74::ControllerSource::Xbox;
        // Decide once per press, before smoothing or the automatic idle
        // brake. Never turn a held local brake into drive on radio loss.
        bBackUp=bPressed && Throttle<=UE_KINDA_SMALL_NUMBER && !Bridge->Pass &&
            Sample.bOverride==Bridge->Radio.bOverride && (bStartReverse || Bridge->ReverseThrottle>0);
        Bridge->bBrakeHeld=bPressed;
        Bridge->ReverseThrottle=bBackUp ? Brake : 0.f;
        Bridge->Radio=Sample;
    }
    Movement->SetTargetGear(bBackUp ? -1 : 1,true);
    if (Sample.bOverride && !Sample.Controls.Neutral()) Movement->SetSleeping(false);
    if (Sample.bOverride && !bRadioDriveObserved && Sample.Controls.Throttle>.05f && Pawn->GetVelocity().Size2D()>10.f)
    {
        bRadioDriveObserved=true;
        UE_LOG(LogTemp,Display,TEXT("Flysky drive confirmed. Throttle %.2f, speed %.1f cm/s"),
            Sample.Controls.Throttle,Pawn->GetVelocity().Size2D());
    }
    const bool bKeyboard = Player && (Player->IsInputKeyDown(EKeys::A) || Player->IsInputKeyDown(EKeys::D)
        || Player->IsInputKeyDown(EKeys::Left) || Player->IsInputKeyDown(EKeys::Right));
    // Enhanced Input may still have one digital sample queued on key-up.
    // Keep the keyboard return ramp until neutral or the first analog sample.
    if (bKeyboard) DigitalRelease=.2f;
    else if (FMath::Abs(GetRawSteering().Y)>.001) DigitalRelease=0;
    else DigitalRelease=FMath::Max(0.f,DigitalRelease-DeltaTime);
    // Keep short digital corrections effective as ground-level tire forces
    // unload the front axle under acceleration. Analog inputs stay direct.
    Movement->SteeringInputRate.RiseRate = DigitalRelease>0 ?
        FMath::GetMappedRangeValueClamped(FVector2f(300, 500), FVector2f(4.f, 3.25f), Pawn->GetVelocity().Size2D()) : 10000.f;
    Movement->SteeringInputRate.FallRate = DigitalRelease>0 ? 6.f : 10000.f;

    // At rest the solver can put the chassis back to sleep between substeps,
    // before Chaos publishes the last wheel angles. Keep this body's servo
    // awake through steering changes, including the full return to center.
    const float Request = Sample.bOverride ? Sample.Controls.Steering : Movement->GetSteeringInput();
    if (Request != PreviousSteering)
    {
        PreviousSteering = Request;
        SteeringAwakeTime = 0.45f;
    }
    else SteeringAwakeTime = FMath::Max(0.f, SteeringAwakeTime - DeltaTime);
    SetSteeringAwake(SteeringAwakeTime > 0.f);
}

FString UBuggyDrive::SourceLabel() const
{
    return Radio?Radio->Status():TEXT("Keyboard / Xbox");
}

bool UBuggyDrive::RadioPanelOpen() const
{
    return Radio && Radio->PanelOpen();
}

FFlyskyPanelText UBuggyDrive::RadioDisplay() const
{
    return Radio ? Radio->PanelText() : FFlyskyPanelText{};
}

FString UBuggyDrive::RadioPanel() const
{
    if (!RadioPanelOpen()) return {};
    auto Display = RadioDisplay();
    if (!Display.Prompt.IsEmpty()) Display.Readings += TEXT("\n") + Display.Prompt + TEXT("\n");
    return Display.Readings + TEXT("\n") + DrivingHelp::RadioKeys() + TEXT("\n\n") + Display.Status;
}

FB74Frame UBuggyDrive::SteeringFrame() const
{
    if (!Bridge) return {};
    FScopeLock Guard(&Bridge->Lock);
    auto* Vehicle=Cast<UChaosWheeledVehicleMovementComponent>(Movement);
    const auto* Output=Vehicle?Vehicle->PhysicsVehicleOutput().Get():nullptr;
    FB74Frame Result;
    double Best=MAX_dbl;
    for (int32 N=1; N<=Bridge->Frames.Num(); ++N)
    {
        const auto& Frame=Bridge->Frames[(Bridge->Head-N)%Bridge->Frames.Num()];
        if (!Frame.bValid) break;
        if (!Output || Output->Wheels.Num()<2) return Frame;
        double Error=0;
        for (int I=0; I<2; ++I)
            Error+=FMath::Abs(Frame.Pose.front[I].yaw-Output->Wheels[I].SteeringAngle);
        if (Error<Best) { Best=Error; Result=Frame; }
        if (Best<1.e-5) break;
    }
    return Result;
}

TArray<double> UBuggyDrive::SteeringTelemetry() const
{
    const auto F=SteeringFrame();
    return {F.Request,F.Target,F.Angle,F.Pose.front[0].yaw,F.Pose.front[1].yaw,F.Pose.error,
        double(F.bFailed),double(F.bStopped),F.Setup.leftEPA,F.Setup.rightEPA,double(F.Setup.innerHole)};
}

void UBuggyDrive::LoadSteeringSetup()
{
    Bridge->Settings=LoadB74Setup(&SetupRevision,&SetupSource);
    auto S=Bridge->Settings;
    ApplySettings(S.leftEPA,S.rightEPA,S.innerHole,false);
}

void UBuggyDrive::SetSteeringSetup(double L,double R,bool bInner)
{
    if (!TimedRun()) ApplySettings(L,R,bInner,true);
}

void UBuggyDrive::ApplySettings(double L,double R,bool bInner,bool bSave)
{
    if (!Bridge || !FMath::IsFinite(L) || !FMath::IsFinite(R)) return;
    const B74::Calibration C;
    L=FMath::Clamp(L,0.,100*(C.leftStop+C.center)/C.leftTravel);
    R=FMath::Clamp(R,0.,100*(C.rightStop-C.center)/C.rightTravel);
    {
        FScopeLock Guard(&Bridge->Lock);
        Bridge->Settings.leftEPA=L;
        Bridge->Settings.rightEPA=R;
        Bridge->Settings.innerHole=bInner;
    }
    SteeringAwakeTime=.45f;
    SetSteeringAwake(true);
    if (!bSave || FParse::Param(FCommandLine::Get(),TEXT("CarpetTest"))) return;
    if (!SaveB74Setup(Bridge->Settings,SetupSource))
        UE_LOG(LogTemp,Warning,TEXT("Unable to save B74 steering settings."));
}

void UBuggyDrive::SetSteeringAwake(bool bAwake)
{
    if (bAwake == bHoldingAwake) return;
    auto* Mesh = Cast<UPrimitiveComponent>(GetOwner()->GetRootComponent());
    if (!Mesh || !Mesh->GetBodyInstance()) return;
    FPhysicsCommand::ExecuteWrite(Mesh->GetBodyInstance()->GetPhysicsActor(), [&](const FPhysicsActorHandle& Handle) {
        auto& Body = Handle->GetGameThreadAPI();
        if (bAwake && Body.SleepType() == Chaos::ESleepType::NeverSleep) return;
        Body.SetSleepType(bAwake ? Chaos::ESleepType::NeverSleep : Chaos::ESleepType::MaterialSleep);
        bHoldingAwake = bAwake;
    });
}

FVector2D UBuggyDrive::GetRawSteering() const
{
    const auto* Pawn = Cast<APawn>(GetOwner());
    const auto* Player = Pawn ? Pawn->GetController<APlayerController>() : nullptr;
    const UPlayerInput* Input = Player ? Player->PlayerInput.Get() : nullptr;
    if (!Input) return FVector2D::ZeroVector;
    return FVector2D(Input->GetRawKeyValue(EKeys::D) - Input->GetRawKeyValue(EKeys::A),
        Input->GetRawKeyValue(EKeys::Gamepad_LeftX));
}

void UBuggyDrive::EndPlay(const EEndPlayReason::Type Reason)
{
    Radio.Reset();
    GlobalCreatePhysicsDelegate.Remove(PhysicsCreated);
    SetSteeringAwake(false);
    if (IsValid(Movement)) Movement->SteeringInputRate = DefaultSteering;
    Super::EndPlay(Reason);
}
