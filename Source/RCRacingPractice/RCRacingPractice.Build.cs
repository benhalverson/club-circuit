using System.IO;
using UnrealBuildTool;

public class RCRacingPractice : ModuleRules
{
    public RCRacingPractice(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        if (Target.Platform == UnrealTargetPlatform.Win64)
        {
            PublicSystemLibraries.AddRange(new[] { "dinput8.lib", "dxguid.lib", "ole32.lib" });
            // Live Coding only includes file prerequisites in its patch manifest.
            foreach (string Library in new[] { "advapi32.lib", "winhttp.lib" })
            {
                if (Target.bWithLiveCoding && Target.WindowsPlatform.WindowsSdkDir is string SdkDir
                    && Target.WindowsPlatform.WindowsSdkVersion is string Version)
                    PublicAdditionalLibraries.Add(Path.Combine(SdkDir, "Lib", Version, "um", Target.Architecture.WindowsSystemLibDir, Library));
                else PublicSystemLibraries.Add(Library);
            }
        }
        PrivateDependencyModuleNames.AddRange(new[] { "HTTP", "Json", "ApplicationCore", "WebBrowser" });
        if (Target.bBuildEditor) PrivateDependencyModuleNames.Add("UnrealEd");
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine" });
        PrivateDependencyModuleNames.AddRange(new[] { "InputCore", "EnhancedInput", "Slate", "SlateCore", "PhysicsCore", "Chaos", "ChaosVehicles", "ChaosVehiclesCore", "ProceduralMeshComponent" });
    }
}
