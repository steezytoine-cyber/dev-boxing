using UnrealBuildTool;

public class BoxingDevEditorTarget : TargetRules
{
    public BoxingDevEditorTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Editor;
        DefaultBuildSettings = BuildSettingsVersion.V5;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_5;
        ExtraModuleNames.Add("BoxingDev");
    }
}
