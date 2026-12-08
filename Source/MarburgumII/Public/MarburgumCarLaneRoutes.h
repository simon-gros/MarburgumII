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
