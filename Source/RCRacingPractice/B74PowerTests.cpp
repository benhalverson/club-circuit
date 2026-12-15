#include "B74Board.h"
#include "B74Comparison.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FB74SaveTest,"ClubCircuit.Carpet.Powertrain",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FB74SaveTest::RunTest(const FString& Parameters)
{
    for (int Version:{1,2,3})
    {
        auto* Save=NewObject<UB74BoardSave>();
        Save->Version=Version;
        Save->Revision=FGuid::NewGuid();
        Save->Left=91;
        Save->Right=87;
        Save->Inner=true;
        B74::Setup Stock;
        for (auto A:Stock.suspension.corner)
        {
            Save->Collars.Add(.25);
            Save->Links.Add(A.length+.1);
        }
        if (Version>1)
        {
            Save->Spacers={1,2};
            Save->Holes={2,1};
        }
        if (Version==3)
        {
            Save->Power.Add(TEXT("Pinion T"),TEXT("26"));
            Save->Power.Add(TEXT("Radio reference"),TEXT("NB4 / carpet"));
        }
        TArray<uint8> Bytes;
        TestTrue(TEXT("Serialize board"),UGameplayStatics::SaveGameToMemory(Save,Bytes));
        auto* Loaded=Cast<UB74BoardSave>(UGameplayStatics::LoadGameFromMemory(Bytes));
        B74::Setup S;
        if (!TestTrue(TEXT("Migrate board"),Loaded && Loaded->Restore(S))) return false;
        TestTrue(TEXT("Retain steering"),S.leftEPA==91 && S.rightEPA==87 && S.innerHole);
        TestTrue(TEXT("Retain links and collars"),S.suspension.corner[0].length==Save->Links[0] &&
            S.suspension.corner[3].collar==.25);
        TestTrue(TEXT("Retain ball studs"),S.suspension.front[0].hole==(Version==1?0:2) &&
            S.suspension.front[1].washers==(Version==1?0:2));
        TestTrue(TEXT("Nor-Cal defaults"),S.power.gear.pinion==(Version==3?26:25) &&
            S.power.motor.timing==30 && S.power.battery.offset==0 && S.power.esc.brake==-1);
        if (Version==3) TestTrue(TEXT("External reference"),S.power.radio.reference=="NB4 / carpet");
        auto Snapshot=B74Snapshot(S);
        S.power.gear.pinion=24;
        TestEqual(TEXT("Run values independent of later edits"),Snapshot.FindRef(TEXT("Pinion T")),
            FString(Version==3?TEXT("26"):TEXT("25")));
    }
    auto* Comparison=NewObject<UB74Comparison>();
    auto& First=Comparison->Previous;
    auto& Second=Comparison->Current;
    First.State=B74::Complete;
    First.Settings=B74Snapshot({});
    First.Metrics.Init(1,B74::MetricCount);
    Second=First;
    Second.Settings.Add(TEXT("Pinion T"),TEXT("26"));
    Second.Settings.Add(TEXT("Max brake %"),TEXT("60"));
    Second.Metrics[B74::Grip]=.7;
    Second.Metrics[B74::Entry]=2;
    Second.State=B74::Interrupted;
    auto Warnings=Comparison->Notes();
    for (auto Word:{TEXT("Pinion"),TEXT("Max brake"),TEXT("Grip"),TEXT("Entry speed"),TEXT("Multiple"),TEXT("Interrupted")})
        TestTrue(Word,Warnings.Contains(Word));
    return true;
}
#endif
