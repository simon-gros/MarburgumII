using UnrealBuildTool;

public class MarburgumII : ModuleRules
{
    public MarburgumII(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[]
        {
            "Core",
            "CoreUObject",
            "Engine",
            "InputCore"
        });
        // Common runtime types may consume contracts; never depend on presentation or service modules.
        PrivateDependencyModuleNames.Add("MarburgumIIShared");
        // The street walk graph (ADR-044) is a JSON file beside the content.
        PrivateDependencyModuleNames.Add("Json");
        // Marburgum.Vehicles.GeneratedTuning lists /Game/Vehicles/Generated (audit B-02).
        PrivateDependencyModuleNames.Add("AssetRegistry");
        // What a tyre or a foot stands on: the landscape's collision component (ADR-061).
        PrivateDependencyModuleNames.Add("Landscape");
        // UE 5.9 moved Cascade out of Engine into the FX/Cascade plugin; AMarburgumVehicle
        // still exposes a UParticleSystemComponent for the legacy damage emitters.
        PublicDependencyModuleNames.Add("CascadeRuntime");
    }
}
