#pragma once

#include "CoreMinimal.h"

namespace MarburgumII::Vehicles::Signals
{
    inline constexpr uint8 BrokenMask = 0x0F; // FL, FR, RL, RR (damage wire order)
    inline constexpr uint8 Running = 1 << 4;
    inline constexpr uint8 Braking = 1 << 5;
    inline constexpr uint8 Reversing = 1 << 6;
    inline constexpr uint8 Powered = 1 << 7;

    inline uint8 Pack(bool bActive, bool bWrecked, bool bDark, double Brake, double Throttle,
        double Speed, uint8 Damage)
    {
        uint8 State = Damage & BrokenMask;
        if (!bActive || bWrecked) { return State; }
        State |= Powered;
        if (bDark) { State |= Running; }
        if (Brake > 0.05) { State |= Braking; }
        if (Throttle < -0.05 || Speed < -0.35) { State |= Reversing; }
        return State;
    }

    struct FLamps { bool bHead = false; bool bTail = false; bool bBrake = false; bool bReverse = false; };

    inline FLamps Lamps(uint8 State, bool bRight)
    {
        const uint8 Side = bRight ? 1 : 0;
        const bool bFrontOK = !(State & (1 << Side));
        const bool bRearOK = !(State & (1 << (Side + 2)));
        return { bFrontOK && !!(State & Running), bRearOK && !!(State & Running),
            bRearOK && !!(State & Braking), bRearOK && !!(State & Reversing) };
    }

    inline bool WantsRunningLights(double SunElevation, double StreetSwitchOn, bool bFogOrHeavyRain, bool bWasOn)
    {
        return bFogOrHeavyRain || SunElevation < StreetSwitchOn + (bWasOn ? 0.75 : 0.0);
    }

    inline uint8 QuantizeLoad(double Throttle)
    {
        return static_cast<uint8>(FMath::RoundToInt(FMath::Clamp(FMath::Abs(Throttle), 0.0, 1.0) * 15.0));
    }

    inline float EnginePitch(double RoadSpeed, uint8 Load)
    {
        const double Speed = FMath::Clamp(FMath::Abs(RoadSpeed) / 28.0, 0.0, 1.0);
        const double Effort = FMath::Min(Load, uint8(15)) / 15.0;
        return static_cast<float>(0.90 + 0.72 * Speed + 0.28 * Effort);
    }
}
