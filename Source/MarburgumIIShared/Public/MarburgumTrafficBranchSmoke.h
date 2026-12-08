#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace MarburgumII::TrafficBranchSmoke
{
    // Original graph node 8187: approach edge 15297 lane 0; exits 15299, 15300.
    inline const FVector ApproachStart(-26116.74, -10257.81, 1962.64);
    inline const FVector Seam(-26907.64, -11936.49, 1988.78);
    inline const FVector TurnEnds[] = {{-27106.23, -12939.74, 2004.83}, {-27242.54, -12880.03, 2003.42}};
    inline const FVector Ends[] = {{-27348.00, -13836.00, 2019.24}, {-27613.00, -13468.00, 2012.47}};
    inline constexpr int32 ExitEdges[] = {15299, 15300};
    inline constexpr double TurnHandleCm = 325.0;
}
#endif
