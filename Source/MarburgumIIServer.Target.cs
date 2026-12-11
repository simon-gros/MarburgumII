using UnrealBuildTool;

// Headless dedicated authoritative server; no client presentation module.
public class MarburgumIIServerTarget : TargetRules
{
    public MarburgumIIServerTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Server;
        DefaultBuildSettings = BuildSettingsVersion.Latest;
        // Pinned, not Latest: an engine upgrade moves this on purpose (UE 5.9 upgrade).
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
        ExtraModuleNames.AddRange(new[]
        {
            "MarburgumII", "MarburgumIIShared", "MarburgumNetCrypto", "MarburgumIIServer"
        });
    }
}
