using UnrealBuildTool;

public class RCRacingPractice : ModuleRules
{
    public RCRacingPractice(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine" });
        PrivateDependencyModuleNames.AddRange(new[] { "InputCore", "EnhancedInput", "Slate", "SlateCore", "PhysicsCore", "ChaosVehicles", "ChaosVehiclesCore", "ProceduralMeshComponent" });
    }
}
