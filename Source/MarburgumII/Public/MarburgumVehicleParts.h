#pragma once

#include "CoreMinimal.h"
#include "MarburgumVehicleParts.generated.h"

/** Stable indices for the replicated missing-part mask. Append, do not reorder. */
UENUM(BlueprintType)
enum class EMarburgumVehiclePart : uint8
{
    DoorFrontLeft,
    DoorFrontRight,
    DoorRearLeft,
    DoorRearRight,
    Bonnet,
    Boot,
    FrontBumper,
    RearBumper,
    Windscreen,
    Count UMETA(Hidden)
};

namespace MarburgumII::VehicleParts
{
    inline constexpr const TCHAR* Sockets[] = {
        TEXT("Door0"), TEXT("Door1"), TEXT("Door2"), TEXT("Door3"),
        TEXT("Bonnet"), TEXT("Boot"), TEXT("FrontBumper"), TEXT("RearBumper"), TEXT("Windscreen")
    };
    inline constexpr int32 Count = static_cast<int32>(EMarburgumVehiclePart::Count);
    static_assert(UE_ARRAY_COUNT(Sockets) == Count && Count <= 16);

    inline constexpr uint16 Bit(EMarburgumVehiclePart Part)
    {
        const uint8 Index = static_cast<uint8>(Part);
        return Index < Count ? static_cast<uint16>(1u << Index) : 0;
    }

    inline bool ShouldShow(bool bHasMesh, bool bHasSocket, uint16 Missing, EMarburgumVehiclePart Part)
    {
        return bHasMesh && bHasSocket && Bit(Part) && !(Missing & Bit(Part));
    }
}
