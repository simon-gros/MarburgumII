#pragma once

#include "CoreMinimal.h"

namespace MarburgumII::TrafficDriving
{
    // Marburgum-authored city speeds in m/s, not values or equations from another game.
    struct FProfile
    {
        double CruiseSpeed;
        double GentleCurveSpeed;
        double RightAngleSpeed;
        double HairpinSpeed;
        double ComfortableBrake;
        double ReactionSeconds;
        double StopClearance;
    };

    inline constexpr FProfile Profiles[] = {
        { 12.0, 9.0, 5.2, 2.8, 2.8, 0.45, 2.5 }, // everyday
        { 13.5, 10.5, 6.1, 3.2, 3.2, 0.40, 2.5 }, // agile
        { 10.5, 7.5, 4.3, 2.4, 2.1, 0.65, 3.0 }, // cautious
        { 9.5, 7.0, 3.8, 2.0, 1.8, 0.75, 4.0 }, // heavy
    };

    inline double CornerSpeed(const FProfile& Profile, double AngleDegrees)
    {
        if (!FMath::IsFinite(AngleDegrees)) { return 0.0; }
        const double Angle = FMath::Abs(AngleDegrees);
        if (Angle <= 25.0) { return FMath::Lerp(Profile.CruiseSpeed, Profile.GentleCurveSpeed, Angle / 25.0); }
        if (Angle <= 90.0) { return FMath::Lerp(Profile.GentleCurveSpeed, Profile.RightAngleSpeed, (Angle - 25.0) / 65.0); }
        return FMath::Lerp(Profile.RightAngleSpeed, Profile.HairpinSpeed, FMath::Min(1.0, (Angle - 90.0) / 90.0));
    }

    /** Invert reaction distance + braking distance; return a cap for the current speed. */
    inline double ApproachSpeed(double GoalSpeed, double AvailableDistance, double Deceleration, double ReactionSeconds)
    {
        const double A = FMath::Max(0.1, Deceleration);
        const double Delay = A * FMath::Max(0.0, ReactionSeconds);
        const double Goal = FMath::Max(0.0, GoalSpeed);
        return FMath::Max(Goal, FMath::Sqrt(Delay * Delay + Goal * Goal + 2.0 * A * FMath::Max(0.0, AvailableDistance)) - Delay);
    }

    /**
     * Hard braking a leader might do (m/s^2). A follower keeps to a speed it can stop from within the gap plus the
     * leader's own stopping distance at this rate (ADR-100, audit A-14); a Marburgum number, about 0.6 g.
     */
    inline constexpr double LeaderHardBrake = 6.0;

    /** An empty traffic car this long off its lane (displaced, misaligned at a seam) gives the route up and parks. */
    inline constexpr double OffRouteReleaseSeconds = 10.0;

    /**
     * Speed cap behind something moving at LeaderSpeed along our lane (m/s, negative counts as stopped). With a
     * stationary leader this is the obstacle stop it replaces.
     */
    inline double FollowRoom(double LeaderSpeed, double Gap, double Clearance)
    {
        const double Leader = FMath::IsFinite(LeaderSpeed) ? FMath::Max(0.0, LeaderSpeed) : 0.0;
        return Gap - Clearance + Leader * Leader / (2.0 * LeaderHardBrake);
    }

    inline double FollowSpeed(double LeaderSpeed, double Gap, double Clearance, double Deceleration, double ReactionSeconds)
    {
        return ApproachSpeed(0.0, FollowRoom(LeaderSpeed, Gap, Clearance), Deceleration, ReactionSeconds);
    }

    struct FWeatherScale { double Speed; double Brake; };

    inline FWeatherScale WeatherScale(double Wetness, double SnowDepth, double Fog)
    {
        const double Wet = FMath::Clamp(Wetness, 0.0, 1.0);
        const double Snow = FMath::Clamp(SnowDepth / 0.10, 0.0, 1.0);
        const double Visibility = FMath::Clamp(Fog, 0.0, 1.0);
        return { FMath::Min3(1.0 - 0.18 * Wet, 1.0 - 0.38 * Snow, 1.0 - 0.35 * Visibility),
            FMath::Min(1.0 - 0.28 * Wet, 1.0 - 0.48 * Snow) };
    }

    struct FPedals { float Throttle = 0.f; float Brake = 1.f; };

    inline FPedals Pedals(double Speed, double TargetSpeed, bool bEmergencyStop)
    {
        if (bEmergencyStop || !FMath::IsFinite(Speed) || !FMath::IsFinite(TargetSpeed) || TargetSpeed <= 0.05)
        {
            return {};
        }
        const double Error = TargetSpeed - FMath::Abs(Speed);
        // The brake tracks the planned approach closely: a lagging car reaches the stop still rolling and has to
        // finish with an emergency stop (ADR-098, Marburgum.Vehicles.TrafficSignalDilemma).
        return { static_cast<float>(FMath::Clamp((Error - 0.20) / 3.0, 0.0, 0.65)),
            static_cast<float>(FMath::Clamp((-Error - 0.10) / 1.0, 0.0, 1.0)) };
    }
}
