using UnrealBuildTool;

public class BoxingDev : ModuleRules
{
    public BoxingDev(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "InputCore" });
        PrivateDependencyModuleNames.AddRange(new[] { "ProceduralMeshComponent", "EnhancedInput", "ApplicationCore", "RenderCore", "RHI" });
    }
}
