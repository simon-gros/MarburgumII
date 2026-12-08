#pragma once

#include "CoreMinimal.h"

namespace MarburgumII::Vehicles::PilotLampFit
{
    // Shell-local Unreal cm, from orthographic lens picks raycast against the split GLBs.
    // Order: head L/R, tail L/R, reverse L/R. Authored mesh sockets override these pilot measurements.
    inline constexpr const TCHAR* GolfShell = TEXT("/Game/Vehicles/Generated/VWGolfII/golf_drivable_parts/StaticMeshes/golf_body");
    inline constexpr const TCHAR* MercedesShell = TEXT("/Game/Vehicles/Generated/MercedesW202/w202_drivable_parts/StaticMeshes/w202_body");
    inline constexpr int32 LampCount = 6;

    inline bool Find(const FString& Package, int32 Lamp, FVector& Out)
    {
        if (Lamp < 0 || Lamp >= LampCount) { return false; }
        static const FVector Golf[LampCount] = {
            {190.9,-46.4,66.8}, {190.9,46.4,66.8}, {-192.1,-57.2,86.0},
            {-192.1,56.0,86.0}, {-195.7,-36.8,81.6}, {-195.8,35.6,81.6}
        };
        static const FVector Mercedes[LampCount] = {
            {192.1,-46.8,63.2}, {192.0,48.4,63.2}, {-228.4,-63.2,70.0},
            {-228.3,64.0,70.0}, {-229.1,-58.0,70.0}, {-229.1,58.4,70.0}
        };
        if (Package == GolfShell) { Out = Golf[Lamp]; return true; }
        if (Package == MercedesShell) { Out = Mercedes[Lamp]; return true; }
        return false;
    }
}
