#pragma once

#include "MarburgumVehicleCondition.h"
#include "MarburgumVehicleParts.h"

namespace MarburgumII::VehicleParts
{
    inline uint16 MissingMask(const VehicleCondition::FParts& Parts)
    {
        using namespace VehicleCondition;
        constexpr EOpening Openings[] = { EOpening::DoorFrontLeft, EOpening::DoorFrontRight,
            EOpening::DoorRearLeft, EOpening::DoorRearRight, EOpening::Bonnet, EOpening::Boot };
        constexpr EPanel Panels[] = { EPanel::FrontBumper, EPanel::RearBumper, EPanel::Windscreen };
        static_assert(UE_ARRAY_COUNT(Openings) == OpeningCount && UE_ARRAY_COUNT(Panels) == PanelCount);
        static_assert(OpeningCount + PanelCount == Count);
        uint16 Mask = 0;
        for (int32 Index = 0; Index < OpeningCount; ++Index)
        {
            if (Parts.Opening(Openings[Index]) == EOpeningState::Gone)
                Mask |= Bit(static_cast<EMarburgumVehiclePart>(Index));
        }
        for (int32 Index = 0; Index < PanelCount; ++Index)
        {
            if (Parts.Panel(Panels[Index]) == EPanelState::Gone)
                Mask |= Bit(static_cast<EMarburgumVehiclePart>(OpeningCount + Index));
        }
        return Mask;
    }
}
