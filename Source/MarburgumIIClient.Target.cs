using UnrealBuildTool;

// Client-only package: must never link or depend on MarburgumIIServer.
public class MarburgumIIClientTarget : TargetRules
{
    public MarburgumIIClientTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Client;
        DefaultBuildSettings = BuildSettingsVersion.Latest;
        // Pinned, not Latest: an engine upgrade moves this on purpose (UE 5.9 upgrade).
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
        ExtraModuleNames.AddRange(new[]
        {
            "MarburgumII", "MarburgumIIShared", "MarburgumNetCrypto", "MarburgumIIClient"
        });
    }
}
