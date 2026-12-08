#pragma once

#include "CoreMinimal.h"
#include "MarburgumCarLanes.h"

class AMarburgumTrafficRoute;
class AMarburgumTrafficSignal;
class UWorld;

/** The traffic routes standing for part of the car lane network: one per lane and one per connector between them. */
struct FMarburgumLaneRoutes
{
    TMap<int32, AMarburgumTrafficRoute*> Lanes;
    TMap<int32, AMarburgumTrafficRoute*> Connectors;
    /** One light per signalled junction (or crossing), keyed by its junction node. */
    TMap<int64, AMarburgumTrafficSignal*> Signals;
};

namespace MarburgumCarLaneRoutes
{
    /** A bridge point's survey height is set to this, so FindGround takes the highest deck rather than what is under it. */
    inline constexpr double BridgeSurveyCm = 1.0e7;

    /**
     * The points to ground, in the order of the network's ground file (ADR-104): every lane's points, then every
     * connector's. A point on a bridge lane (a connector between two) carries BridgeSurveyCm as its height.
     */
    MARBURGUMII_API TArray<FVector> SurveyPoints(const MarburgumII::CarLanes::FNetwork& Network);

    /**
     * Where a car stands at a surveyed lane point: the walkable surface (normal at least 0.7 up) nearest the surveyed
     * top within 3 m, so a canopy or an eave over the street is not driven on; on a bridge, the highest walkable surface.
     */
    MARBURGUMII_API TOptional<double> FindGround(const UWorld& World, const FVector& Survey);

    /** A height for any network point from the ground of SurveyPoints (aligned with it); the survey's where unset. */
    MARBURGUMII_API TFunction<double(const FVector&)> GroundLookup(const MarburgumII::CarLanes::FNetwork& Network,
        const TArray<TOptional<double>>& Ground);

    /**
     * Heights on the level for the network read from LanesText: from its ground file when that was made for this text,
     * otherwise by FindGround on the whole map (MarburgumWorldLoading.h GroundOf). For Spawn's GroundZ.
     */
    MARBURGUMII_API TFunction<double(const FVector&)> GroundOnLevel(UWorld& World, const MarburgumII::CarLanes::FNetwork& Network,
        const FString& LanesText);

    /**
     * Spawns a route for each of LaneIds and for each comfortable connector between two of them (ADR-102), linked lane
     * -> connector -> lane through Exits, so the traffic pilot drives the network as it drives authored routes. Points
     * are put at GroundZ (Unreal centimetres) under each; a lane's limit is its mapped one, a connector's the lower of
     * its two lanes'.
     *
     * Each signal in the file that stops a spawned lane becomes one AMarburgumTrafficSignal per junction (approach
     * signals share their junction's), and each stopped lane gets the file's stop line (at most 50 cm from its end) and the file's
     * phase as its approach group: phase 0 is EastWest, phase 1 NorthSouth. The enum's names are compass words; the
     * phases are by heading (ADR-101). A crossing's cars are phase 0, so phase 1 is the walk phase.
     */
    MARBURGUMII_API FMarburgumLaneRoutes Spawn(UWorld& World, const MarburgumII::CarLanes::FNetwork& Network,
        const TSet<int32>& LaneIds, TFunctionRef<double(const FVector&)> GroundZ);
}
