using UnrealBuildTool;

public class RCRacingPractice : ModuleRules
{
    public RCRacingPractice(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        if (Target.Platform == UnrealTargetPlatform.Win64)
            PublicSystemLibraries.AddRange(new[] { "dinput8.lib", "dxguid.lib", "ole32.lib", "advapi32.lib" });
        AddEngineThirdPartyPrivateStaticDependencies(Target, "libcurl", "nghttp2", "OpenSSL", "zlib");
        PrivateDependencyModuleNames.AddRange(new[] { "HTTP", "SSL", "Json", "ApplicationCore", "WebBrowser" });
        if (Target.bBuildEditor) PrivateDependencyModuleNames.Add("UnrealEd");
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine" });
        PrivateDependencyModuleNames.AddRange(new[] { "InputCore", "EnhancedInput", "Slate", "SlateCore", "PhysicsCore", "Chaos", "ChaosVehicles", "ChaosVehiclesCore", "ProceduralMeshComponent" });
    }
}
