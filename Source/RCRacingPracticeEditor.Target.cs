using UnrealBuildTool;

public class RCRacingPracticeEditorTarget : TargetRules
{
    public RCRacingPracticeEditorTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Editor;
        DefaultBuildSettings = BuildSettingsVersion.V8;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
        ExtraModuleNames.Add("RCRacingPractice");
    }
}
