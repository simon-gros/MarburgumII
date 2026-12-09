#include "MarburgumPartitionLevelCommandlet.h"
#include "MarburgumEditorMaps.h"

#include "Algo/Count.h"
#include "Algo/Transform.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "MarburgumCarLaneRoutes.h"
#include "MarburgumCarLanes.h"
#include "MarburgumGroundFile.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "MarburgumPlants.h"
#include "MarburgumStreetFurniture.h"
#include "MarburgumStreetFurnitureActor.h"
#include "MarburgumStreetLamps.h"
#include "MarburgumStreetLights.h"
#include "MarburgumVegetation.h"
#include "MarburgumWorldLoading.h"
#include "MarburgumWholeLevel.h"
#include "MeshMerge/MeshMergingSettings.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "WorldPartition/HLOD/HLODBuilder.h"
#include "WorldPartition/HLOD/HLODLayer.h"
#include "WorldPartition/RuntimeHashSet/RuntimePartition.h"
#include "WorldPartition/RuntimeHashSet/WorldPartitionRuntimeHashSet.h"
#include "WorldPartition/WorldPartition.h"

DEFINE_LOG_CATEGORY_STATIC(LogMarburgumPartitionLevel, Log, All);

namespace MarburgumPartitionLevel
{
    constexpr const TCHAR* HLODLayerPackage = TEXT("/Game/World/HLOD/HLOD_Lent");
    // Unreal centimetres.
    constexpr uint32 MainCellSize = 12800;
    constexpr int32 MainLoadingRange = 51200;
    constexpr uint32 HLODCellSize = 25600;
    constexpr int32 HLODLoadingRange = 400000;

    // The runtime hash's partitions, the grid's cell size and the server streaming mode are private engine properties
    // without setters. They are reflected, so reach them by name, and fail loudly if an engine update renames one.
    template <typename TProperty>
    TProperty* Find(const UStruct* Struct, const TCHAR* Name)
    {
        TProperty* Property = Struct ? CastField<TProperty>(Struct->FindPropertyByName(Name)) : nullptr;
        if (!Property)
        {
            UE_LOG(LogMarburgumPartitionLevel, Error, TEXT("MB2PARTITION engine property %s.%s not found"),
                Struct ? *Struct->GetName() : TEXT("?"), Name);
        }
        return Property;
    }

    URuntimePartition* PartitionObject(const UStruct* Struct, void* Container, const TCHAR* Name)
    {
        const FObjectProperty* Property = Find<FObjectProperty>(Struct, Name);
        return Property ? Cast<URuntimePartition>(Property->GetObjectPropertyValue_InContainer(Container)) : nullptr;
    }

    bool SetGrid(URuntimePartition* Partition, uint32 CellSize, int32 LoadingRange, bool bBlockOnSlowStreaming)
    {
        const FUInt32Property* Cell = Partition ? Find<FUInt32Property>(Partition->GetClass(), TEXT("CellSize")) : nullptr;
        if (!Cell)
        {
            return false;
        }
        Partition->Modify();
        Cell->SetPropertyValue_InContainer(Partition, CellSize);
        Partition->LoadingRange = LoadingRange;
        Partition->bBlockOnSlowStreaming = bBlockOnSlowStreaming;
        return true;
    }

    // Each cell's meshes merged at their lowest LOD into one Nanite mesh that keeps the level's own materials, one
    // section per material (the whole level has about thirty). A baked material does not survive these: the paving's
    // texture follows the world position and came out as a checkerboard, and the lit windows read their household from
    // texture coordinates 2 and 3 (ADR-066). The engine's approximating and simplifying builders would make lighter
    // meshes, but they need GeometryProcessingAdapters and ProxyLODMeshReduction, which their plugins build for Win64
    // only; on Linux UHLODBuilderMeshApproximate dereferences the missing implementation and the HLOD build crashes.
    // Returns false if the engine's merge settings are no longer where they were.
    bool SetMergeSettings(UHLODLayer& Layer, TArray<UPackage*>& Dirty)
    {
        const FObjectProperty* SettingsProperty = Find<FObjectProperty>(UHLODLayer::StaticClass(), *UHLODLayer::GetHLODBuilderSettingsPropertyName().ToString());
        UObject* Settings = SettingsProperty ? SettingsProperty->GetObjectPropertyValue_InContainer(&Layer) : nullptr;
        const FStructProperty* Property = Settings ? Find<FStructProperty>(Settings->GetClass(), TEXT("MeshMergeSettings")) : nullptr;
        if (!Property || Property->Struct != FMeshMergingSettings::StaticStruct())
        {
            return false;
        }
        void* Current = Property->ContainerPtrToValuePtr<void>(Settings);
        FMeshMergingSettings Wanted = *static_cast<const FMeshMergingSettings*>(Current);
        Wanted.LODSelectionType = EMeshLODSelectionType::LowestDetailLOD;
        Wanted.bMergeMaterials = false;
        Wanted.bMergeEquivalentMaterials = true;
        Wanted.NaniteSettings.bEnabled = true;
        // Lumen lights the city; nothing is static-lit or collides with an HLOD.
        Wanted.bGenerateLightMapUV = false;
        Wanted.bMergePhysicsData = false;
        if (!Property->Identical(Current, &Wanted, PPF_None))
        {
            Settings->Modify();
            Property->CopyCompleteValue(Current, &Wanted);
            Dirty.AddUnique(Layer.GetPackage());
        }
        return true;
    }

    // The ground under each item of a placement file, found on the whole level by its game rule and written beside the
    // file, for the clients that hold only the cells round their player. Returns false if it could not be written.
    bool WriteGround(const UWorld& World, const TCHAR* Name, const TCHAR* PlacementFile, const FString& Text, const TArray<FVector>& Surveyed,
        MarburgumII::WorldLoading::FFindGround FindGround)
    {
        TArray<TOptional<double>> Ground;
        Ground.Reserve(Surveyed.Num());
        int32 NoGround = 0;
        for (const FVector& Point : Surveyed)
        {
            Ground.Add(FindGround(World, Point));
            NoGround += Ground.Last().IsSet() ? 0 : 1;
        }
        const FString Path = FPaths::Combine(FPaths::ProjectContentDir(), MarburgumII::GroundFile::PathFor(PlacementFile));
        if (!FFileHelper::SaveStringToFile(MarburgumII::GroundFile::Write(MarburgumII::GroundFile::Fingerprint(Text), Ground), *Path,
                FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
        {
            UE_LOG(LogMarburgumPartitionLevel, Error, TEXT("MB2PARTITION could not write %s"), *Path);
            return false;
        }
        UE_LOG(LogMarburgumPartitionLevel, Display, TEXT("MB2PARTITION ground of=%s items=%d grounded=%d no_ground=%d file=%s"), Name, Surveyed.Num(),
            Surveyed.Num() - NoGround, NoGround, *Path);
        return true;
    }

    bool ReadPlacements(const TCHAR* PlacementFile, FString& OutText)
    {
        const FString Path = FPaths::Combine(FPaths::ProjectContentDir(), PlacementFile);
        if (!FFileHelper::LoadFileToString(OutText, *Path))
        {
            UE_LOG(LogMarburgumPartitionLevel, Error, TEXT("MB2PARTITION cannot read %s"), *Path);
            return false;
        }
        return true;
    }

    // ---- The car lanes (ADR-104) ----

    /** A lane fails the screen past any of these (traffic audit A-06's in-level screen, A-15 for bridges). */
    constexpr double ScreenStepCm = 12.0;      // a kerb or a lip: the ground leaving the lane's own grade
    constexpr double ScreenGrade = 0.15;       // 15 % up or down
    constexpr double ScreenCrossSlope = 0.10;  // 10 % across the lane
    constexpr double ScreenSampleCm = 100.0;

    /** Walkable surfaces (normal at least 0.7 up) under a lane point: within 3 m of its survey, or any height on a bridge. */
    TArray<double> GroundCandidates(const UWorld& World, const FVector& Survey, bool bBridge)
    {
        constexpr double WindowCm = 300.0;
        const FVector From = bBridge ? FVector(Survey.X, Survey.Y, 30000.0) : Survey + FVector(0.0, 0.0, WindowCm);
        const FVector To = bBridge ? FVector(Survey.X, Survey.Y, -5000.0) : Survey - FVector(0.0, 0.0, WindowCm);
        FCollisionQueryParams Params(SCENE_QUERY_STAT(MarburgumCarLaneScreen), true);
        TArray<FHitResult> Hits;
        World.LineTraceMultiByObjectType(Hits, From, To, FCollisionObjectQueryParams(FCollisionObjectQueryParams::AllStaticObjects), Params);
        TArray<double> Out;
        for (const FHitResult& Hit : Hits)
        {
            if (Hit.ImpactNormal.Z >= 0.7 && !Out.ContainsByPredicate([&](double Z) { return FMath::Abs(Z - Hit.ImpactPoint.Z) < 2.0; }))
            {
                Out.Add(Hit.ImpactPoint.Z);
            }
        }
        return Out;
    }

    /**
     * The surface a lane runs on, sample by sample: of each sample's walkable surfaces, the run with the least climbing and
     * dropping between samples, drawn towards the surveyed top (on a bridge only at its two ends, where the surveyed top
     * is the road off the deck). A single stray hit (a bench, a railing, an arch) cannot then take a sample, and a deck
     * is found by its continuity with the roads either side. Unset where a sample has no surface.
     */
    TArray<TOptional<double>> GroundAlong(const TArray<TArray<double>>& Candidates, const TArray<double>& Survey, bool bBridge)
    {
        constexpr double SurveyWeight = 0.2;
        const int32 N = Candidates.Num();
        TArray<TOptional<double>> Out;
        Out.SetNum(N);
        TArray<TArray<double>> Cost;
        TArray<TArray<int32>> From;
        Cost.SetNum(N);
        From.SetNum(N);
        for (int32 K = 0; K < N; ++K)
        {
            const bool bPulled = !bBridge || K == 0 || K == N - 1;
            const bool bStart = K == 0 || Candidates[K - 1].IsEmpty();
            for (const double Z : Candidates[K])
            {
                const double Pull = bPulled ? SurveyWeight * FMath::Abs(Z - Survey[K]) : 0.0;
                double Best = 0.0;
                int32 BestFrom = INDEX_NONE;
                if (!bStart)
                {
                    Best = TNumericLimits<double>::Max();
                    for (int32 J = 0; J < Candidates[K - 1].Num(); ++J)
                    {
                        const double C = Cost[K - 1][J] + FMath::Abs(Z - Candidates[K - 1][J]);
                        if (C < Best) { Best = C; BestFrom = J; }
                    }
                }
                Cost[K].Add(Best + Pull);
                From[K].Add(BestFrom);
            }
        }
        // Back from the end of each run of samples that have a surface.
        for (int32 K = N - 1; K >= 0; --K)
        {
            if (Candidates[K].IsEmpty() || (K + 1 < N && !Candidates[K + 1].IsEmpty())) { continue; }
            int32 Pick = 0;
            for (int32 J = 1; J < Cost[K].Num(); ++J) { if (Cost[K][J] < Cost[K][Pick]) { Pick = J; } }
            for (int32 I = K; I >= 0 && Pick != INDEX_NONE && !Candidates[I].IsEmpty(); --I)
            {
                Out[I] = Candidates[I][Pick];
                Pick = From[I][Pick];
            }
        }
        return Out;
    }

    /**
     * Grounds the car lanes on the whole level and screens every lane at 1 m (ADR-104). Writes the ground file beside the
     * lanes and lent_car_lanes_screen.json. Returns false if a file could not be written.
     */
    bool WriteCarLanes(const UWorld& World)
    {
        using namespace MarburgumII::CarLanes;
        FString Text;
        FString Error;
        FNetwork Network;
        if (!ReadPlacements(LanesFile, Text) || !Parse(Text, Network, Error))
        {
            UE_LOG(LogMarburgumPartitionLevel, Error, TEXT("MB2PARTITION car lanes: %s"), *Error);
            return false;
        }
        TArray<TOptional<double>> PointGround;
        TArray<TSharedPtr<FJsonValue>> Flagged;
        int32 Passed = 0, Missing = 0, Steps = 0, Grades = 0, Crosses = 0, Obstacles = 0;
        double ScreenedKm = 0.0, PassedKm = 0.0;
        for (const FLane& Lane : Network.Lanes)
        {
            const bool bBridge = Lane.bBridge;
            const double HalfAcross = FMath::Max(50.0, Lane.WidthM * 50.0 - 30.0);
            // Dense samples along the lane, keeping which of them are the lane's own points.
            TArray<FVector> Samples;
            TArray<FVector> Rights;
            TArray<int32> VertexSample;
            VertexSample.Add(0);
            Samples.Add(Lane.Points[0]);
            for (int32 Seg = 1; Seg < Lane.Points.Num(); ++Seg)
            {
                const FVector A = Lane.Points[Seg - 1], B = Lane.Points[Seg];
                const int32 Count = FMath::Max(1, FMath::CeilToInt(FVector::Dist2D(A, B) / ScreenSampleCm));
                const FVector Right = FVector::CrossProduct(FVector::UpVector, (B - A).GetSafeNormal2D());
                if (Rights.IsEmpty()) { Rights.Add(Right); }
                for (int32 K = 1; K <= Count; ++K)
                {
                    Samples.Add(FMath::Lerp(A, B, static_cast<double>(K) / Count));
                    Rights.Add(Right);
                }
                VertexSample.Add(Samples.Num() - 1);
            }
            TArray<TArray<double>> Candidates;
            TArray<double> Survey;
            for (const FVector& S : Samples)
            {
                Candidates.Add(GroundCandidates(World, S, bBridge));
                Survey.Add(S.Z);
            }
            const TArray<TOptional<double>> Ground = GroundAlong(Candidates, Survey, bBridge);
            for (const int32 S : VertexSample) { PointGround.Add(Ground[S]); }

            int32 NoGround = 0;
            double MaxStep = 0.0, MaxGrade = 0.0, MaxCross = 0.0;
            // Something standing in the lane (ADR-107): a car's body (1.7 m and 10 cm each side) from 25 cm (over a kerb)
            // to 150 cm above the ground, centred on the lane. The lane's full width would catch the kerb beside it.
            FString Obstacle;
            const FCollisionShape Body = FCollisionShape::MakeBox(FVector(20.0, 95.0, 62.5));
            FCollisionQueryParams SweepParams(SCENE_QUERY_STAT(MarburgumCarLaneObstacle), false);
            const FCollisionObjectQueryParams Things(ECC_TO_BITFIELD(ECC_WorldStatic) | ECC_TO_BITFIELD(ECC_WorldDynamic)
                | ECC_TO_BITFIELD(ECC_PhysicsBody) | ECC_TO_BITFIELD(ECC_Vehicle));
            for (int32 K = 1; K < Samples.Num() && Obstacle.IsEmpty(); ++K)
            {
                if (!Ground[K] || !Ground[K - 1]) { continue; }
                const FVector A(Samples[K - 1].X, Samples[K - 1].Y, *Ground[K - 1] + 87.5);
                const FVector B(Samples[K].X, Samples[K].Y, *Ground[K] + 87.5);
                FHitResult Hit;
                if (World.SweepSingleByObjectType(Hit, A, B, (B - A).GetSafeNormal2D().Rotation().Quaternion(), Things, Body, SweepParams)
                    && Hit.ImpactNormal.Z < 0.7)
                {
                    const UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Hit.GetComponent());
                    Obstacle = FString::Printf(TEXT("%s (%s) at %.0f m"), *GetNameSafe(Hit.GetActor()),
                        Mesh && Mesh->GetStaticMesh() ? *Mesh->GetStaticMesh()->GetName() : *GetNameSafe(Hit.GetComponent()), K * ScreenSampleCm / 100.0);
                }
            }
            for (int32 K = 0; K < Samples.Num(); ++K)
            {
                if (!Ground[K]) { ++NoGround; continue; }
                const double Z = *Ground[K];
                if (K >= 1 && Ground[K - 1])
                {
                    MaxGrade = FMath::Max(MaxGrade, FMath::Abs(Z - *Ground[K - 1]) / FMath::Max(1.0, FVector::Dist2D(Samples[K], Samples[K - 1])));
                }
                if (K >= 2 && Ground[K - 1] && Ground[K - 2])
                {
                    // Against the straight continuation of the last two samples: a change of grade is not a step.
                    MaxStep = FMath::Max(MaxStep, FMath::Abs(Z - (2.0 * *Ground[K - 1] - *Ground[K - 2])));
                }
                // Across the lane: the surfaces at its two wheel tracks nearest the lane's own.
                const auto Nearest = [&](const FVector& At)
                {
                    TOptional<double> Best;
                    for (const double C : GroundCandidates(World, FVector(At.X, At.Y, Z), false))
                    {
                        if (!Best || FMath::Abs(C - Z) < FMath::Abs(*Best - Z)) { Best = C; }
                    }
                    return Best;
                };
                const TOptional<double> L = Nearest(Samples[K] - Rights[K] * HalfAcross);
                const TOptional<double> R = Nearest(Samples[K] + Rights[K] * HalfAcross);
                if (L && R) { MaxCross = FMath::Max(MaxCross, FMath::Abs(*L - *R) / (2.0 * HalfAcross)); }
            }
            ScreenedKm += Lane.LengthM / 1000.0;
            TArray<TSharedPtr<FJsonValue>> Reasons;
            if (NoGround > 0) { Reasons.Add(MakeShared<FJsonValueString>(TEXT("no_ground"))); ++Missing; }
            if (MaxStep > ScreenStepCm) { Reasons.Add(MakeShared<FJsonValueString>(TEXT("step"))); ++Steps; }
            if (MaxGrade > ScreenGrade) { Reasons.Add(MakeShared<FJsonValueString>(TEXT("grade"))); ++Grades; }
            if (MaxCross > ScreenCrossSlope) { Reasons.Add(MakeShared<FJsonValueString>(TEXT("cross_slope"))); ++Crosses; }
            if (!Obstacle.IsEmpty()) { Reasons.Add(MakeShared<FJsonValueString>(TEXT("obstacle"))); ++Obstacles; }
            if (Reasons.IsEmpty())
            {
                ++Passed;
                PassedKm += Lane.LengthM / 1000.0;
                continue;
            }
            auto Row = MakeShared<FJsonObject>();
            Row->SetNumberField(TEXT("lane"), Lane.Id);
            Row->SetArrayField(TEXT("reasons"), Reasons);
            Row->SetNumberField(TEXT("no_ground"), NoGround);
            Row->SetNumberField(TEXT("max_step_cm"), FMath::RoundToDouble(MaxStep * 10.0) / 10.0);
            Row->SetNumberField(TEXT("max_grade"), FMath::RoundToDouble(MaxGrade * 1000.0) / 1000.0);
            Row->SetNumberField(TEXT("max_cross_slope"), FMath::RoundToDouble(MaxCross * 1000.0) / 1000.0);
            Row->SetBoolField(TEXT("bridge"), bBridge);
            if (!Obstacle.IsEmpty()) { Row->SetStringField(TEXT("obstacle"), Obstacle); }
            Flagged.Add(MakeShared<FJsonValueObject>(Row));
        }
        // Connectors: each point on the surface nearest the straight line between the grounded ends of its two lanes.
        int32 LanePoint = 0;
        TArray<int32> LaneStart;
        for (const FLane& Lane : Network.Lanes)
        {
            LaneStart.Add(LanePoint);
            LanePoint += Lane.Points.Num();
        }
        for (const FConnector& C : Network.Connectors)
        {
            const TOptional<double> A = PointGround[LaneStart[C.From] + Network.Lanes[C.From].Points.Num() - 1];
            const TOptional<double> B = PointGround[LaneStart[C.To]];
            for (int32 K = 0; K < C.Points.Num(); ++K)
            {
                const double T = C.Points.Num() > 1 ? static_cast<double>(K) / (C.Points.Num() - 1) : 0.0;
                const double Expected = A && B ? FMath::Lerp(*A, *B, T) : A ? *A : B ? *B : C.Points[K].Z;
                TOptional<double> Best;
                for (const double Z : GroundCandidates(World, FVector(C.Points[K].X, C.Points[K].Y, Expected), false))
                {
                    if (!Best || FMath::Abs(Z - Expected) < FMath::Abs(*Best - Expected)) { Best = Z; }
                }
                PointGround.Add(Best);
            }
        }
        // Connectors (ADR-107): the same car-body sweep through each, between its grounded points. One with something in
        // it (a bollard on a corner, an island's kerb) is listed, and traffic keeps off it.
        TArray<TSharedPtr<FJsonValue>> FlaggedConnectors;
        {
            const FCollisionShape Body = FCollisionShape::MakeBox(FVector(20.0, 95.0, 62.5));
            FCollisionQueryParams SweepParams(SCENE_QUERY_STAT(MarburgumCarConnectorObstacle), false);
            const FCollisionObjectQueryParams Things(ECC_TO_BITFIELD(ECC_WorldStatic) | ECC_TO_BITFIELD(ECC_WorldDynamic)
                | ECC_TO_BITFIELD(ECC_PhysicsBody) | ECC_TO_BITFIELD(ECC_Vehicle));
            int32 Item = LanePoint;
            for (const FConnector& C : Network.Connectors)
            {
                FString Obstacle;
                for (int32 K = 1; K < C.Points.Num() && Obstacle.IsEmpty(); ++K)
                {
                    const TOptional<double> ZA = PointGround[Item + K - 1], ZB = PointGround[Item + K];
                    if (!ZA || !ZB) { continue; }
                    const FVector A(C.Points[K - 1].X, C.Points[K - 1].Y, *ZA + 87.5);
                    const FVector B(C.Points[K].X, C.Points[K].Y, *ZB + 87.5);
                    if (FVector::Dist2D(A, B) < 1.0) { continue; }
                    FHitResult Hit;
                    if (World.SweepSingleByObjectType(Hit, A, B, (B - A).GetSafeNormal2D().Rotation().Quaternion(), Things, Body, SweepParams)
                        && Hit.ImpactNormal.Z < 0.7)
                    {
                        const UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Hit.GetComponent());
                        Obstacle = FString::Printf(TEXT("%s (%s)"), *GetNameSafe(Hit.GetActor()),
                            Mesh && Mesh->GetStaticMesh() ? *Mesh->GetStaticMesh()->GetName() : *GetNameSafe(Hit.GetComponent()));
                    }
                }
                if (!Obstacle.IsEmpty())
                {
                    auto Row = MakeShared<FJsonObject>();
                    Row->SetNumberField(TEXT("connector"), C.Id);
                    Row->SetStringField(TEXT("obstacle"), Obstacle);
                    FlaggedConnectors.Add(MakeShared<FJsonValueObject>(Row));
                }
                Item += C.Points.Num();
            }
        }        const FString GroundPath = FPaths::Combine(FPaths::ProjectContentDir(), MarburgumII::GroundFile::PathFor(LanesFile));
        if (!FFileHelper::SaveStringToFile(MarburgumII::GroundFile::Write(MarburgumII::GroundFile::Fingerprint(Text), PointGround), *GroundPath,
                FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
        {
            UE_LOG(LogMarburgumPartitionLevel, Error, TEXT("MB2PARTITION could not write %s"), *GroundPath);
            return false;
        }
        const int32 Unset = static_cast<int32>(Algo::CountIf(PointGround, [](const TOptional<double>& Z) { return !Z.IsSet(); }));
        UE_LOG(LogMarburgumPartitionLevel, Display, TEXT("MB2PARTITION ground of=car_lanes items=%d grounded=%d no_ground=%d file=%s"),
            PointGround.Num(), PointGround.Num() - Unset, Unset, *GroundPath);

        auto Root = MakeShared<FJsonObject>();
        Root->SetStringField(TEXT("format"), TEXT("marburgumii.car_lanes_screen"));
        Root->SetNumberField(TEXT("version"), 1);
        Root->SetStringField(TEXT("lanes_fingerprint"), MarburgumII::GroundFile::Fingerprint(Text));
        auto Rules = MakeShared<FJsonObject>();
        Rules->SetNumberField(TEXT("step_cm"), ScreenStepCm);
        Rules->SetNumberField(TEXT("grade"), ScreenGrade);
        Rules->SetNumberField(TEXT("cross_slope"), ScreenCrossSlope);
        Rules->SetNumberField(TEXT("sample_cm"), ScreenSampleCm);
        Root->SetObjectField(TEXT("rules"), Rules);
        auto Summary = MakeShared<FJsonObject>();
        Summary->SetNumberField(TEXT("lanes"), Network.Lanes.Num());
        Summary->SetNumberField(TEXT("passed"), Passed);
        Summary->SetNumberField(TEXT("passed_km_share"), ScreenedKm > 0 ? FMath::RoundToDouble(PassedKm / ScreenedKm * 1000.0) / 1000.0 : 0.0);
        Summary->SetNumberField(TEXT("no_ground"), Missing);
        Summary->SetNumberField(TEXT("step"), Steps);
        Summary->SetNumberField(TEXT("grade"), Grades);
        Summary->SetNumberField(TEXT("cross_slope"), Crosses);
        Summary->SetNumberField(TEXT("obstacle"), Obstacles);
        Root->SetObjectField(TEXT("summary"), Summary);
        Root->SetArrayField(TEXT("flagged"), Flagged);
        Root->SetArrayField(TEXT("flagged_connectors"), FlaggedConnectors);
        Summary->SetNumberField(TEXT("connectors_flagged"), FlaggedConnectors.Num());
        FString Json;
        FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Json));
        const FString Path = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Marburgum/Traffic/lent_car_lanes_screen.json"));
        if (!FFileHelper::SaveStringToFile(Json + TEXT("\n"), *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
        {
            UE_LOG(LogMarburgumPartitionLevel, Error, TEXT("MB2PARTITION could not write %s"), *Path);
            return false;
        }
        UE_LOG(LogMarburgumPartitionLevel, Display, TEXT("MB2PARTITION car_lane_screen lanes=%d passed=%d passed_km_share=%.3f no_ground=%d step=%d grade=%d cross_slope=%d obstacle=%d connectors_flagged=%d of %d file=%s"),
            Network.Lanes.Num(), Passed, ScreenedKm > 0 ? PassedKm / ScreenedKm : 0.0, Missing, Steps, Grades, Crosses, Obstacles, FlaggedConnectors.Num(), Network.Connectors.Num(), *Path);
        return true;
    }
    // The street lamps', the plants' and the street furniture's ground. Returns the process exit code.
    int32 WriteGroundFiles(const UWorld& World, const FString& Only)
    {
        if (Only == TEXT("car_lanes")) { return WriteCarLanes(World) ? 0 : 1; }
        FString Error;
        FString Text;
        TArray<FVector> Surveyed;

        TArray<MarburgumII::StreetLights::FLamp> Lamps;
        if (!ReadPlacements(MarburgumII::StreetLights::LampsFile, Text) || !MarburgumII::StreetLights::Parse(Text, Lamps, Error))
        {
            UE_LOG(LogMarburgumPartitionLevel, Error, TEXT("MB2PARTITION street lamps: %s"), *Error);
            return 1;
        }
        Algo::Transform(Lamps, Surveyed, [](const MarburgumII::StreetLights::FLamp& Lamp) { return Lamp.Location; });
        if (!WriteGround(World, TEXT("street_lamps"), MarburgumII::StreetLights::LampsFile, Text, Surveyed, &UMarburgumStreetLampsSubsystem::FindGround))
        {
            return 1;
        }

        TArray<MarburgumII::Vegetation::FSpecies> Species;
        TArray<MarburgumII::Vegetation::FPlant> Plants;
        if (!ReadPlacements(MarburgumII::Vegetation::PlantsFile, Text) || !MarburgumII::Vegetation::Parse(Text, Species, Plants, Error))
        {
            UE_LOG(LogMarburgumPartitionLevel, Error, TEXT("MB2PARTITION plants: %s"), *Error);
            return 1;
        }
        Surveyed.Reset();
        Algo::Transform(Plants, Surveyed, [](const MarburgumII::Vegetation::FPlant& Plant) { return Plant.Location; });
        if (!WriteGround(World, TEXT("plants"), MarburgumII::Vegetation::PlantsFile, Text, Surveyed, &UMarburgumPlantsSubsystem::FindGround))
        {
            return 1;
        }

        TArray<MarburgumII::StreetFurniture::FPiece> Pieces;
        if (!ReadPlacements(MarburgumII::StreetFurniture::FurnitureFile, Text) || !MarburgumII::StreetFurniture::Parse(Text, Pieces, Error))
        {
            UE_LOG(LogMarburgumPartitionLevel, Error, TEXT("MB2PARTITION street furniture: %s"), *Error);
            return 1;
        }
        Surveyed.Reset();
        Algo::Transform(Pieces, Surveyed, [](const MarburgumII::StreetFurniture::FPiece& Piece) { return Piece.Location; });
        if (!WriteGround(World, TEXT("street_furniture"), MarburgumII::StreetFurniture::FurnitureFile, Text, Surveyed,
            &UMarburgumStreetFurnitureSubsystem::FindGround))
        {
            return 1;
        }
        return WriteCarLanes(World) ? 0 : 1;
    }

    // The one HLOD layer: merged meshes, no parent.
    UHLODLayer* MergedLayer(TArray<UPackage*>& Dirty)
    {
        const FString Name = FPackageName::GetLongPackageAssetName(HLODLayerPackage);
        UPackage* Package = FPackageName::DoesPackageExist(HLODLayerPackage) ? LoadPackage(nullptr, HLODLayerPackage, LOAD_None) : CreatePackage(HLODLayerPackage);
        if (!Package)
        {
            return nullptr;
        }
        UHLODLayer* Layer = FindObject<UHLODLayer>(Package, *Name);
        const bool bNew = !Layer;
        if (bNew)
        {
            Layer = NewObject<UHLODLayer>(Package, *Name, RF_Public | RF_Standalone | RF_Transactional);
            FAssetRegistryModule::AssetCreated(Layer);
        }
        if (bNew || Layer->GetLayerType() != EHLODLayerType::MeshMerge || Layer->GetParentLayer())
        {
            Layer->Modify();
            Layer->SetLayerType(EHLODLayerType::MeshMerge);
            Layer->SetParentLayer(nullptr);
            // The builder's settings follow the layer type: the layer makes new ones when its type is edited.
            FPropertyChangedEvent TypeChanged(FindFProperty<FProperty>(UHLODLayer::StaticClass(), UHLODLayer::GetLayerTypePropertyName()));
            static_cast<UObject*>(Layer)->PostEditChangeProperty(TypeChanged);
            Dirty.Add(Package);
        }
        if (!SetMergeSettings(*Layer, Dirty))
        {
            UE_LOG(LogMarburgumPartitionLevel, Error, TEXT("MB2PARTITION %s has no mesh merge settings"), HLODLayerPackage);
            return nullptr;
        }
        return Layer;
    }
}

UMarburgumPartitionLevelCommandlet::UMarburgumPartitionLevelCommandlet()
{
    IsClient = false;
    IsEditor = true;
    IsServer = false;
    LogToConsole = true;
}

int32 UMarburgumPartitionLevelCommandlet::Main(const FString& Params)
{
    using namespace MarburgumPartitionLevel;
    FString Map = MarburgumEditorMaps::Lent;
    FParse::Value(*Params, TEXT("Map="), Map);
    const bool bCheckOnly = FParse::Param(*Params, TEXT("CheckOnly"));
    const bool bGround = FParse::Param(*Params, TEXT("Ground"));

    FMarburgumWholeLevel WholeLevel(Map);
    UWorld* World = WholeLevel.GetWorld();
    if (!World)
    {
        UE_LOG(LogMarburgumPartitionLevel, Error, TEXT("MB2PARTITION cannot load %s"), *Map);
        return 1;
    }
    UWorldPartition* Partition = World->GetWorldPartition();
    if (!Partition)
    {
        UE_LOG(LogMarburgumPartitionLevel, Error, TEXT("MB2PARTITION %s is not a World Partition map; convert it first (scripts/partition-world.sh)"), *Map);
        return 1;
    }
    if (bGround)
    {
        FString Only;
        FParse::Value(*Params, TEXT("Only="), Only);
        return WriteGroundFiles(*World, Only);
    }

    TArray<UPackage*> Dirty;
    UHLODLayer* Layer = MergedLayer(Dirty);
    if (!Layer || !Layer->GetHLODBuilderSettings())
    {
        UE_LOG(LogMarburgumPartitionLevel, Error, TEXT("MB2PARTITION cannot make the HLOD layer %s"), HLODLayerPackage);
        return 1;
    }
    // The conversion's copies of the engine's default layers, deleted once nothing points at them.
    TArray<FString> Replaced;
    for (const UHLODLayer* Old = Partition->GetDefaultHLODLayer(); Old && Old != Layer; Old = Old->GetParentLayer())
    {
        if (Old->GetPackage()->GetName().StartsWith(TEXT("/Game/")))
        {
            Replaced.Add(Old->GetPackage()->GetName());
        }
    }
    Partition->Modify();
    Partition->SetDefaultHLODLayer(Layer);

    const FEnumProperty* ServerStreaming = Find<FEnumProperty>(UWorldPartition::StaticClass(), TEXT("ServerStreamingMode"));
    const FObjectProperty* HashProperty = Find<FObjectProperty>(UWorldPartition::StaticClass(), TEXT("RuntimeHash"));
    if (!ServerStreaming || !HashProperty)
    {
        return 1;
    }
    ServerStreaming->GetUnderlyingProperty()->SetIntPropertyValue(ServerStreaming->ContainerPtrToValuePtr<void>(Partition),
        static_cast<int64>(EWorldPartitionServerStreamingMode::Disabled));

    UWorldPartitionRuntimeHashSet* Hash = Cast<UWorldPartitionRuntimeHashSet>(HashProperty->GetObjectPropertyValue_InContainer(Partition));
    const FArrayProperty* PartitionsProperty = Find<FArrayProperty>(UWorldPartitionRuntimeHashSet::StaticClass(), TEXT("RuntimePartitions"));
    if (!Hash || !PartitionsProperty)
    {
        UE_LOG(LogMarburgumPartitionLevel, Error, TEXT("MB2PARTITION the runtime hash is not a hash set"));
        return 1;
    }
    // Start again from the engine's default partitions: the main grid and one HLOD grid for each layer of the default
    // HLOD layer's chain, here one. Then size them.
    Hash->Modify();
    FScriptArrayHelper(PartitionsProperty, PartitionsProperty->ContainerPtrToValuePtr<void>(Hash)).EmptyValues();
    Hash->SetDefaultValues();
    FScriptArrayHelper Partitions(PartitionsProperty, PartitionsProperty->ContainerPtrToValuePtr<void>(Hash));
    const UStruct* DescStruct = CastField<FStructProperty>(PartitionsProperty->Inner)->Struct;
    const FArrayProperty* SetupsProperty = Find<FArrayProperty>(DescStruct, TEXT("HLODSetups"));
    if (Partitions.Num() != 1 || !SetupsProperty)
    {
        UE_LOG(LogMarburgumPartitionLevel, Error, TEXT("MB2PARTITION expected one runtime partition, got %d"), Partitions.Num());
        return 1;
    }
    URuntimePartition* Main = PartitionObject(DescStruct, Partitions.GetRawPtr(0), TEXT("MainLayer"));
    FScriptArrayHelper Setups(SetupsProperty, SetupsProperty->ContainerPtrToValuePtr<void>(Partitions.GetRawPtr(0)));
    URuntimePartition* HLOD = Setups.Num() == 1
        ? PartitionObject(CastField<FStructProperty>(SetupsProperty->Inner)->Struct, Setups.GetRawPtr(0), TEXT("PartitionLayer"))
        : nullptr;
    if (!SetGrid(Main, MainCellSize, MainLoadingRange, true) || !SetGrid(HLOD, HLODCellSize, HLODLoadingRange, false))
    {
        UE_LOG(LogMarburgumPartitionLevel, Error, TEXT("MB2PARTITION cannot size the grids (HLOD setups: %d)"), Setups.Num());
        return 1;
    }

    MarburgumPartition::ApplyStreamingRules(*World);
    int32 Streaming = 0;
    int32 AlwaysLoaded = 0;
    for (TActorIterator<AActor> It(World); It; ++It)
    {
        if (It->IsPackageExternal())
        {
            ++(It->GetIsSpatiallyLoaded() ? Streaming : AlwaysLoaded);
        }
    }
    UE_LOG(LogMarburgumPartitionLevel, Display,
        TEXT("MB2PARTITION map=%s main_cell_cm=%u main_range_cm=%d hlod_layer=%s hlod_builder=%s hlod_cell_cm=%u hlod_range_cm=%d server_streaming=0 streaming_actors=%d always_loaded=%d"),
        *Map, MainCellSize, MainLoadingRange, *Layer->GetPathName(), *Layer->GetHLODBuilderSettings()->GetClass()->GetName(), HLODCellSize,
        HLODLoadingRange, Streaming, AlwaysLoaded);
    if (bCheckOnly)
    {
        return 0;
    }
    if (!Dirty.IsEmpty() && !UEditorLoadingAndSavingUtils::SavePackages(Dirty, false))
    {
        UE_LOG(LogMarburgumPartitionLevel, Error, TEXT("MB2PARTITION could not save %s"), HLODLayerPackage);
        return 1;
    }
    if (!WholeLevel.Save())
    {
        UE_LOG(LogMarburgumPartitionLevel, Error, TEXT("MB2PARTITION could not save %s"), *Map);
        return 1;
    }
    for (const FString& Name : Replaced)
    {
        FString File;
        if (FPackageName::TryConvertLongPackageNameToFilename(Name, File, FPackageName::GetAssetPackageExtension()) && IFileManager::Get().Delete(*File))
        {
            UE_LOG(LogMarburgumPartitionLevel, Display, TEXT("MB2PARTITION deleted %s"), *Name);
        }
    }
    UE_LOG(LogMarburgumPartitionLevel, Display, TEXT("MB2PARTITION saved %s"), *Map);
    return 0;
}
