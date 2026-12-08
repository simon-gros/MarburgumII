#pragma once

#include "CoreMinimal.h"

// Marburgum II's own traffic-signal timing (ADR-098). Data/Gameplay/traffic.v0.1.json carries the same numbers
// and `mb2 validate traffic` keeps the two in step.
//
// This replaces the original port's 16.384 s clock and its 5 s green / 1 s amber cuts, which were GTA III's and
// which ADR-044 keeps out. Only the per-junction offset hash (AMarburgumTrafficSignal::AspectAt) is the original
// author's own and stays.
//
// Two approach groups (east-west, north-south) take turns: green, amber, then all-red before the other group's
// green. Amber is long enough for a physics car to either stop comfortably or reach the line before red
// (RequiredAmberSeconds); all-red gives a car that entered on the last of the amber time to clear the box.
namespace MarburgumII::TrafficSignal
{
    // ---- Cycle, in seconds ----

    // Shorter than a real city cycle on purpose: a player waiting at a light is waiting in a game.
    inline constexpr double GreenSeconds = 12.0;
    // Covers RequiredAmberSeconds for every driver profile at its cruise speed, dry, wet, in 10 cm of snow and in
    // fog (the worst is the heavy profile in snow, 3.9 s); Marburgum.Vehicles.TrafficSignalCycle checks it.
    inline constexpr double AmberSeconds = 4.0;
    // (box width + car length) / approach speed for a 20 m junction at 12 m/s.
    inline constexpr double AllRedSeconds = 2.0;
    inline constexpr double CycleSeconds = 2.0 * (GreenSeconds + AmberSeconds + AllRedSeconds);

    // ---- Stop/go decision ----

    // A car that decided to stop at amber holds for red even if its front bumper slid this far past the line;
    // past that it is inside the junction and clears it instead.
    inline constexpr double OverrunToleranceM = 1.5;

    /**
     * Shortest amber in which a driver at Speed (m/s) either stops comfortably or reaches the line: a car that
     * cannot stop is closer than Speed * Reaction + Speed^2 / (2 * Decel) and, holding speed, crosses within
     * Reaction + Speed / (2 * Decel).
     */
    inline double RequiredAmberSeconds(double Speed, double Deceleration, double ReactionSeconds)
    {
        return FMath::Max(0.0, ReactionSeconds) + FMath::Max(0.0, Speed) / (2.0 * FMath::Max(0.1, Deceleration));
    }
}
