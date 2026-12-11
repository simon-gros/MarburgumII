using UnrealBuildTool;

// Local game/listen-server development target. Production players use the Client target.
public class MarburgumIITarget : TargetRules
{
    public MarburgumIITarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Game;
        DefaultBuildSettings = BuildSettingsVersion.Latest;
        // Pinned, not Latest: an engine upgrade moves this on purpose (UE 5.9 upgrade).
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
        ExtraModuleNames.AddRange(new[]
        {
            "MarburgumII", "MarburgumIIShared", "MarburgumNetCrypto", "MarburgumIIClient", "MarburgumIIServer"
        });
    }
}
