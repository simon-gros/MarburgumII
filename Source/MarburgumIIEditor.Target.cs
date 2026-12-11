using UnrealBuildTool;

// Editor builds both sides so local multi-process/PIE debugging can exercise them, plus the
// editor-only content tooling (map generator commandlet).
public class MarburgumIIEditorTarget : TargetRules
{
    public MarburgumIIEditorTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Editor;
        DefaultBuildSettings = BuildSettingsVersion.Latest;
        // Pinned, not Latest: an engine upgrade moves this on purpose (UE 5.9 upgrade).
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
        ExtraModuleNames.AddRange(new[]
        {
            "MarburgumII", "MarburgumIIShared", "MarburgumNetCrypto", "MarburgumIIClient", "MarburgumIIServer", "MarburgumIIEditorTools"
        });
    }
}
