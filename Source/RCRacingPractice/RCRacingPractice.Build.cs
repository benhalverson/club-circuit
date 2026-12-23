using System.IO;
using UnrealBuildTool;

public class RCRacingPractice : ModuleRules
{
    public RCRacingPractice(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        if (Target.Platform == UnrealTargetPlatform.Win64)
        {
            PublicSystemLibraries.AddRange(new[] { "dinput8.lib", "dxguid.lib", "ole32.lib", "advapi32.lib" });
            // Live Coding links with /NODEFAULTLIB. A running editor built before ChassisNotes
            // has no record of these imports, and only file prerequisites reach its patch manifest.
            if (Target.bWithLiveCoding && Target.WindowsPlatform.WindowsSdkDir is string SdkDir
                && Target.WindowsPlatform.WindowsSdkVersion is string SdkVersion
                && Target.WindowsPlatform.ToolChainDir is string ToolChainDir)
            {
                string SystemLibDir = Path.Combine(SdkDir, "Lib", SdkVersion, "um", Target.Architecture.WindowsSystemLibDir);
                foreach (string Library in new[] { "advapi32.lib", "ws2_32.lib", "iphlpapi.lib", "bcrypt.lib", "crypt32.lib", "user32.lib" })
                    PublicAdditionalLibraries.Add(Path.Combine(SystemLibDir, Library));
                PublicAdditionalLibraries.Add(Path.Combine(ToolChainDir, "lib", Target.Architecture.WindowsLibDir, "oldnames.lib"));
            }
        }
        AddEngineThirdPartyPrivateStaticDependencies(Target, "libcurl", "nghttp2", "OpenSSL", "zlib");
        PrivateDependencyModuleNames.AddRange(new[] { "HTTP", "SSL", "Json", "ApplicationCore", "WebBrowser" });
        if (Target.bBuildEditor) PrivateDependencyModuleNames.Add("UnrealEd");
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine" });
        PrivateDependencyModuleNames.AddRange(new[] { "InputCore", "EnhancedInput", "Slate", "SlateCore", "PhysicsCore", "Chaos", "ChaosVehicles", "ChaosVehiclesCore", "ProceduralMeshComponent" });
    }
}
