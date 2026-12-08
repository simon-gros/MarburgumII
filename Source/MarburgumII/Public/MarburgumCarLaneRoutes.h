#pragma once

#include "CoreMinimal.h"
#include "MarburgumCarLanes.h"

class AMarburgumTrafficRoute;
class UWorld;

/** The traffic routes standing for part of the car lane network: one per lane and one per connector between them. */
struct FMarburgumLaneRoutes
{
    TMap<int32, AMarburgumTrafficRoute*> Lanes;
    TMap<int32, AMarburgumTrafficRoute*> Connectors;
};

namespace MarburgumCarLaneRoutes
{
    /**
     * Spawns a route for each of LaneIds and for each comfortable connector between two of them (ADR-102), linked lane
     * -> connector -> lane through Exits, so the traffic pilot drives the network as it drives authored routes. Points
     * are put at GroundZ (Unreal centimetres) under each; a lane's limit is its mapped one, a connector's the lower of
     * its two lanes'.
     */
    MARBURGUMII_API FMarburgumLaneRoutes Spawn(UWorld& World, const MarburgumII::CarLanes::FNetwork& Network,
        const TSet<int32>& LaneIds, TFunctionRef<double(const FVector&)> GroundZ);
}
