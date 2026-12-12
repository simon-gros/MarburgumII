#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "MarburgumCarLaneRoutes.h"
#include "MarburgumStreetContract.h"
#include "MarburgumTrafficPopulation.generated.h"

class AMarburgumVehicle;

/**
 * Live traffic (ADR-107, audit A-08): the server keeps cars driving the car lane network round its players. Off unless
 * the server is started with -MB2LiveTraffic; live traffic stays off by default until it has been played.
 *
 * - **Where.** Every spawnable lane (drivable, in the main network, on the paving, passed the in-level screen) becomes a
 *   route, with the comfortable connectors and the lights between them, once, at begin play. Cars never leave them.
 * - **How many.** MarburgumTrafficDensity's budget: 16 cars per player times the density of the zone they stand in at
 *   this hour of this day, summed and capped at 80.
 * - **Spawning.** Up to its attempt limit each second, on a lane SpawnMinCm-SpawnMaxCm from some player and no nearer
 *   than SpawnMinCm to any, out of every player's sight (a trace from their eyes to the car's roof hits a building),
 *   with no car within ClearanceCm. A random catalogue car and driver profile.
 * - **Going home.** A car nobody can see goes when it is beyond DespawnCm from every player, has stood still for
 *   StuckSeconds, has given up its route (ADR-100), or is one too many for the budget (the furthest first).
 * - **Sent to players.** A traffic car is sent to every player within TrafficNetCullCm, not the 150 m of the other cars:
 *   cars spawn as far as SpawnMaxCm away and drive on to DespawnCm, and one spawned past the default cull distance was
 *   never sent at all (the two-client run, ADR-108). Parked and mission cars keep the default.
 *
 * -MB2LiveTrafficViewer=X,Y[;X,Y...] (Unreal centimetres) adds stand-in players for a server-only soak, and
 * -MB2LiveTrafficSoakSeconds=N ends the run after N seconds with a summary (scripts\traffic-soak-windows.ps1).
 */
UCLASS()
class MARBURGUMII_API UMarburgumTrafficPopulation : public UTickableWorldSubsystem
{
    GENERATED_BODY()

public:
    static constexpr double SpawnMinCm = 12000.0;
    static constexpr double SpawnMaxCm = 25000.0;
    static constexpr double DespawnCm = 30000.0;
    static constexpr double TrafficNetCullCm = 30000.0;
    static_assert(TrafficNetCullCm >= SpawnMaxCm && TrafficNetCullCm >= DespawnCm, "every traffic car must be sent to the players it lives round");
    static constexpr double ClearanceCm = 1500.0;
    static constexpr double StuckSeconds = 30.0;
    static constexpr double EyeHeightCm = 165.0;

    virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
    virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
    virtual void OnWorldBeginPlay(UWorld& InWorld) override;
    virtual void Tick(float DeltaTime) override;
    virtual TStatId GetStatId() const override;

    int32 GetCarCount() const { return Cars.Num(); }

private:
    struct FViewer
    {
        FVector Eye = FVector::ZeroVector;
        MarburgumII::Street::EZone Zone{};
        bool bZoneKnown = false;
    };

    struct FCar
    {
        TWeakObjectPtr<AMarburgumVehicle> Vehicle;
        double StillSince = -1.0;
    };

    void Step(double Now);
    TArray<FViewer> GatherViewers() const;
    bool SeenBy(const TArray<FViewer>& Viewers, const FVector& At) const;
    bool TrySpawn(const TArray<FViewer>& Viewers, const FViewer& Around, double Now);
    void Despawn(int32 Index, const TCHAR* Why);
    void LogSummary(const TCHAR* Event, double Now) const;

    MarburgumII::CarLanes::FNetwork Network;
    FMarburgumLaneRoutes Routes;
    TArray<int32> Usable;
    TArray<FVector> StandIns;
    TArray<FCar> Cars;
    FRandomStream Random{ 1990 };
    double NextStepAt = 0.0;
    double NextSummaryAt = 0.0;
    double StartedAt = -1.0;
    double SoakSeconds = 0.0;
    int32 Target = 0;
    int32 Spawned = 0;
    int32 SpawnAttempts = 0;
    double NearestSpawnCm = TNumericLimits<double>::Max();
    TMap<FString, int32> WentHome;
    /** Why spawn tries failed, for the summary. */
    TMap<FString, int32> Rejected;
    int32 ImpactsGone = 0;
    int32 LongestStillSeconds = 0;
    /** After the first minute, per step: cars out, the budget and cars moving (for the soak's averages). */
    double SumCars = 0.0;
    double SumTarget = 0.0;
    double SumMoving = 0.0;
    bool bReady = false;
    mutable bool bLoggedStandIns = false;
    /** The net driver's running byte total at the last summary: out_kbps is measured from it, as the engine's own
     *  per-second figure stays 0 unless net stats are on. */
    mutable uint32 LastOutTotalBytes = 0;
    mutable double LastOutTotalAt = -1.0;
};
