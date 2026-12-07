#pragma once

#include "MarburgumVehicleDynamics.h"

namespace MarburgumII::Vehicles::DriverInput
{
    inline constexpr float TriggerDeadZone = 0.06f;
    inline constexpr float SteeringDeadZone = 0.16f;
    inline constexpr double AnalogSendInterval = 1.0 / 30.0;

    struct FIntent
    {
        float Throttle = 0.f;
        float Brake = 0.f;
        float Steer = 0.f;
        bool bHandbrake = false;

        bool IsNeutral() const { return Throttle == 0.f && Brake == 0.f && Steer == 0.f && !bHandbrake; }
    };

    inline float ShapeAxis(float Value, float DeadZone, bool bSigned)
    {
        if (!FMath::IsFinite(Value)) { return 0.f; }
        Value = FMath::Clamp(Value, bSigned ? -1.f : 0.f, 1.f);
        const float Travel = FMath::Max(0.f, (FMath::Abs(Value) - DeadZone) / (1.f - DeadZone));
        if (!bSigned) { return Travel; }
        // Fine control near centre, retaining full lock at the end of stick travel.
        const float Curved = Travel * (0.55f + 0.45f * Travel);
        return Value < 0.f ? -Curved : Curved;
    }

    inline FIntent Resolve(float KeyboardDrive, float KeyboardSteer, float RightTrigger, float LeftTrigger,
        float StickX, double ForwardSpeed, bool bHandbrake)
    {
        FIntent Result;
        Result.bHandbrake = bHandbrake;
        Result.Steer = KeyboardSteer != 0.f ? KeyboardSteer : ShapeAxis(StickX, SteeringDeadZone, true);
        if (KeyboardDrive != 0.f)
        {
            double Throttle = 0.0, Brake = 0.0;
            Dynamics::Pedals(KeyboardDrive, ForwardSpeed, Throttle, Brake);
            Result.Throttle = static_cast<float>(Throttle);
            Result.Brake = static_cast<float>(Brake);
            return Result;
        }
        const float Accelerator = ShapeAxis(RightTrigger, TriggerDeadZone, false);
        const float BrakeReverse = ShapeAxis(LeftTrigger, TriggerDeadZone, false);
        if (BrakeReverse > 0.f)
        {
            // Brake takes priority with both triggers down; never back up against the accelerator.
            if (ForwardSpeed > ReverseThreshold || Accelerator > 0.f) { Result.Brake = BrakeReverse; }
            else { Result.Throttle = -BrakeReverse; }
        }
        else if (ForwardSpeed < -ReverseThreshold) { Result.Brake = Accelerator; }
        else { Result.Throttle = Accelerator; }
        return Result;
    }

    inline bool ShouldSend(const FIntent& Current, const FIntent& Last, double Elapsed, bool bFirst, bool bConfirmNeutral)
    {
        const auto ZeroEdge = [](float A, float B) { return (A == 0.f) != (B == 0.f); };
        if (bFirst || Current.bHandbrake != Last.bHandbrake || ZeroEdge(Current.Throttle, Last.Throttle)
            || ZeroEdge(Current.Brake, Last.Brake) || ZeroEdge(Current.Steer, Last.Steer)) { return true; }
        if (Elapsed >= InputKeepaliveSeconds && (!Current.IsNeutral() || bConfirmNeutral)) { return true; }
        return Elapsed >= AnalogSendInterval && (FMath::Abs(Current.Throttle - Last.Throttle) > InputEpsilon
            || FMath::Abs(Current.Brake - Last.Brake) > InputEpsilon || FMath::Abs(Current.Steer - Last.Steer) > InputEpsilon);
    }
}
