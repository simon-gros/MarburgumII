#include "MarburgumImportedVehicleTuning.h"
#include "Misc/Paths.h"
#include "AssetRegistry/AssetData.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"

using namespace MarburgumII::Vehicles;

// Every generated car resolves its own handling profile from data (traffic audit 2026-12-07 B-02: only the Golf II
// and W202 did; the four placed Lent Astras ran on generic handling).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarburgumVehicleGeneratedTuningTest, "Marburgum.Vehicles.GeneratedTuning",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMarburgumVehicleGeneratedTuningTest::RunTest(const FString&)
{
    // The folder table points at real, unique roster rows.
    TSet<FString> Folders;
    for (const FImportedVehicleFolder& Entry : ImportedVehicleFolders)
    {
        TestFalse(*FString::Printf(TEXT("%s listed once"), Entry.Folder), Folders.Contains(Entry.Folder));
        Folders.Add(Entry.Folder);
        TestNotNull(*FString::Printf(TEXT("%s maps to a roster profile"), Entry.Folder), FindImportedVehicleTuning(FName(Entry.Id)));
    }

    // Package parsing.
    TestEqual(TEXT("Astra body resolves"), ImportedTuningIdForPackage(TEXT("/Game/Vehicles/Generated/OpelAstraFCaravan/SM_astra_body")), FName(TEXT("opel_astra_f")));
    TestEqual(TEXT("Nested asset resolves"), ImportedTuningIdForPackage(TEXT("/Game/Vehicles/Generated/VWGolfII/Meshes/SM_golf_body")), FName(TEXT("vw_golf_ii")));
    TestTrue(TEXT("Stock shells have no profile"), ImportedTuningIdForPackage(TEXT("/Game/Vehicles/Stock/SM_hatchback")).IsNone());
    TestTrue(TEXT("Folder prefix is not a match"), ImportedTuningIdForPackage(TEXT("/Game/Vehicles/Generated/VWGolfIII/SM_body")).IsNone());
    TestTrue(TEXT("The root alone is not a folder"), ImportedTuningIdForPackage(TEXT("/Game/Vehicles/Generated/SM_loose")).IsNone());

    // Every folder that actually exists under the generated root is in the table.
    IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
    Registry.SearchAllAssets(true);
    FString Root(GeneratedVehicleRoot);
    Root.RemoveFromEnd(TEXT("/"));
    TArray<FString> SubPaths;
    Registry.GetSubPaths(Root, SubPaths, false);
    int32 WithAssets = 0;
    for (const FString& Path : SubPaths)
    {
        TArray<FAssetData> Assets;
        Registry.GetAssetsByPath(FName(*Path), Assets, true);
        if (Assets.IsEmpty()) { continue; }
        ++WithAssets;
        const FString Folder = FPaths::GetCleanFilename(Path);
        TestFalse(*FString::Printf(TEXT("%s has a handling profile (add it to ImportedVehicleFolders)"), *Folder),
            ImportedTuningIdForPackage(Path + TEXT("/Probe")).IsNone());
    }
    AddInfo(FString::Printf(TEXT("generated_folders=%d with_assets=%d table=%d"), SubPaths.Num(), WithAssets,
        static_cast<int32>(UE_ARRAY_COUNT(ImportedVehicleFolders))));
    TestTrue(TEXT("Generated vehicle folders found"), WithAssets >= UE_ARRAY_COUNT(ImportedVehicleFolders));
    return true;
}
#endif
