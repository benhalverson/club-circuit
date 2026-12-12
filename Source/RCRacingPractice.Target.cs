using UnrealBuildTool;

public class RCRacingPracticeTarget : TargetRules
{
    public RCRacingPracticeTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Game;
        DefaultBuildSettings = BuildSettingsVersion.V8;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
        ExtraModuleNames.Add("RCRacingPractice");
    }
}
