#include "MarburgumVehicleContract.h"
#include "MarburgumVehicleDynamics.h"
#include "MarburgumImportedVehicleTuning.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include <limits>

using namespace MarburgumII::Vehicles;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarburgumVehicleDynamicsTest,
    "Marburgum.Vehicles.Dynamics",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMarburgumVehicleDynamicsTest::RunTest(const FString& Parameters)
{
    const FVehicleDefinition* Hatchback = FindDefinition(PrototypeDefinitionId);
    if (!TestNotNull(TEXT("Prototype hatchback defined"), Hatchback))
    {
        return false;
    }
    const FVehicleDefinition& Car = *Hatchback;
    constexpr double Step = 1.0 / 60.0;

    // Catalogue shape the actor relies on.
    for (const FVehicleDefinition& Definition : Definitions)
    {
        TestNotNull(*FString::Printf(TEXT("%s has a driver's seat"), Definition.Id), DriverSeat(Definition));
        TestTrue(*FString::Printf(TEXT("%s seat count in range"), Definition.Id), Definition.SeatCount >= 1 && Definition.SeatCount <= MaxSeats);
    }
    TestNull(TEXT("Unknown definition"), FindDefinition(TEXT("tram")));
    TestNull(TEXT("Unknown seat"), FindSeat(Car, TEXT("roof")));

    TestEqual(TEXT("Complete imported roster"), static_cast<int32>(UE_ARRAY_COUNT(ImportedVehicleTunings)), 20);
    TSet<FName> ProfileIds;
    for (const FImportedVehicleTuning& Profile : ImportedVehicleTunings)
    {
        const FName Id(Profile.Id);
        TestFalse(TEXT("Unique imported car ID"), ProfileIds.Contains(Id));
        ProfileIds.Add(Id);
        TestTrue(TEXT("Profile lookup resolves its own key"), FindImportedVehicleTuning(Id) == &Profile);
        const FVehicleDefinition Tuned = ApplyImportedVehicleTuning(Car, Profile);
        // Authored five-part Blueprints carry measured body and axle fits (PERIOD_CAR_BLUEPRINTS.md);
        // every other profile is a handling-only calibration on the donor geometry.
        const bool bAuthoredFit = Id == FName(TEXT("cimos_diana")) || Id == FName(TEXT("fiat_punto_176"));
        const FImportedVehicleSpec* Spec = FindImportedVehicleSpec(Profile.Id);
        TestTrue(TEXT("Imported profile keeps seats"), Tuned.SeatCount == Car.SeatCount);
        TestTrue(TEXT("Mass is the reference spec's, or the donor's without one"), Tuned.Mass == (Spec ? Spec->MassKg : Car.Mass));
        if (Spec && !bAuthoredFit)
        {
            // Same mounts, same static sag: the placed car sits where it did before the spec (audit B-03).
            TestEqual(*FString::Printf(TEXT("%s keeps its ride height"), Profile.Id),
                Tuned.Mass / (Tuned.SuspensionStrength / Profile.SpringScale), Car.Mass / Car.SuspensionStrength, 1e-9);
        }
        if (bAuthoredFit)
        {
            TestTrue(TEXT("Authored fit has plausible body and axles"),
                Tuned.BodyLength > 3.0 && Tuned.BodyLength < 5.0 && Tuned.Wheelbase > 2.0 && Tuned.Wheelbase < Tuned.BodyLength
                && Tuned.TrackWidth > 1.0 && Tuned.TrackWidth < Tuned.BodyWidth && Tuned.WheelRadius > 0.2 && Tuned.WheelRadius < 0.4
                && Tuned.SuspensionStrength > 0 && Tuned.SteeringAngle <= 34.0);
        }
        else
        {
            TestTrue(TEXT("Imported profile leaves geometry alone"),
                WheelAttachCm(Tuned, 0).Equals(WheelAttachCm(Car, 0))
                && CollisionHalfExtentCm(Tuned).Equals(CollisionHalfExtentCm(Car)));
        }
        TestTrue(TEXT("Grip and braking remain positive"), Tuned.Grip > Tuned.WetGrip && Tuned.BrakeForce > 0);
        const int32 Driven = Profile.bFrontWheelDrive ? 0 : 2;
        const int32 Coasting = Profile.bFrontWheelDrive ? 2 : 0;
        TestTrue(TEXT("Force goes to the profile's driven axle"),
            Dynamics::LongitudinalForce(Tuned, Driven, 0, 0, 1, 0, false, 1, Step) >
            Dynamics::LongitudinalForce(Tuned, Coasting, 0, 0, 1, 0, false, 1, Step));
    }
    TestTrue(TEXT("Legacy vehicles have no implicit profile"), FindImportedVehicleTuning(NAME_None) == nullptr);

    // Reference specs (audit B-03/B-04): on its own donor, each model's flat-road top speed is its real one within
    // 5 %, and the engine is constant power. 0-100 km/h is reported, not gated: the point-mass run has no gears or slip.
    for (const FImportedVehicleSpec& Spec : ImportedVehicleSpecs)
    {
        const FImportedVehicleTuning* Profile = FindImportedVehicleTuning(FName(Spec.Id));
        if (!TestNotNull(*FString::Printf(TEXT("%s spec has a roster profile"), Spec.Id), Profile)) { continue; }
        const TCHAR* DonorId = Profile->bFrontWheelDrive ? (Spec.MassKg > 1000.0 ? TEXT("city_estate_a") : TEXT("city_hatchback_a")) : TEXT("city_sedan_a");
        const FVehicleDefinition* Donor = FindDefinition(DonorId);
        if (!TestNotNull(TEXT("Donor defined"), Donor)) { continue; }
        const FVehicleDefinition Tuned = ApplyImportedVehicleTuning(*Donor, *Profile);
        const int32 Driven = Tuned.bFrontWheelDrive ? 0 : 2;
        auto Net = [&Tuned, Driven, Step](double Speed)
        {
            return 2.0 * Dynamics::LongitudinalForce(Tuned, Driven, Speed, Speed, 1.0, 0.0, false, 1.0, Step)
                - Dynamics::Resistance(Tuned, Speed, WheelCount);
        };
        double Low = 1.0, High = 120.0;
        for (int32 Iteration = 0; Iteration < 80; ++Iteration)
        {
            const double Mid = 0.5 * (Low + High);
            (Net(Mid) > 0.0 ? Low : High) = Mid;
        }
        const double TopKmh = Low * 3.6;
        double Speed = 0.0, Time = 0.0;
        while (Speed < 100.0 / 3.6 && Time < 120.0)
        {
            Speed += Net(Speed) / Tuned.Mass * Step;
            Time += Step;
        }
        AddInfo(FString::Printf(TEXT("%s (%s): %.0f kg %.1f kW at wheels, top %.1f km/h (ref %.0f), 0-100 %.1f s, drag %.3f"), Spec.Id,
            Spec.Variant, Tuned.Mass, Tuned.PowerAtWheels / 1000.0, TopKmh, Spec.TopSpeedKmh, Time, Tuned.Drag));
        TestTrue(*FString::Printf(TEXT("%s top speed %.1f km/h within 5 %% of %.0f"), Spec.Id, TopKmh, Spec.TopSpeedKmh),
            FMath::Abs(TopKmh - Spec.TopSpeedKmh) <= 0.05 * Spec.TopSpeedKmh);
        TestTrue(*FString::Printf(TEXT("%s reaches 100 km/h"), Spec.Id), Time < 120.0);
        TestTrue(*FString::Printf(TEXT("%s is constant power above launch"), Spec.Id),
            FMath::IsNearlyEqual(2.0 * Dynamics::LongitudinalForce(Tuned, Driven, 20.0, 20.0, 1.0, 0.0, false, 1.0, Step) * 20.0, Tuned.PowerAtWheels, 1.0));
    }

    // Step-bounded suspension (ADR-096): unchanged at 60 Hz, cannot launch the wheel or overshoot at 10 Hz.
    {
        using Dynamics::StepSuspensionLoad;
        using Dynamics::SuspensionLoad;
        using Dynamics::Gravity;
        const double Rest = Car.Mass * Gravity / (WheelCount * Car.SuspensionStrength);
        for (const double Compression : { Rest * 0.5, Rest, Rest * 2.0 })
        {
            for (const double Up : { -0.5, 0.0, 0.5 })
            {
                TestEqual(TEXT("60 Hz suspension unchanged"), StepSuspensionLoad(Car, Compression, Up, 1.0 / 60.0),
                    SuspensionLoad(Car, Compression, Up), 1e-6);
            }
        }
        const double Share = Car.Mass / WheelCount;
        const double Dt = 0.1;
        const double Deep = Rest * 3.0;
        const double Load = StepSuspensionLoad(Car, Deep, 0.0, Dt);
        TestTrue(TEXT("10 Hz: the wheel does not travel past full extension in one step"), (Load / Share - Gravity) * Dt * Dt <= Deep + 1e-9);
        TestTrue(TEXT("10 Hz: still holds the car up"), Load >= Share * Gravity * 0.99 || Deep * Car.SuspensionStrength < Share * Gravity);
        TestTrue(TEXT("10 Hz: damper never reverses the wheel in one step"),
            StepSuspensionLoad(Car, 0.0, -3.0, Dt) * Dt / Share <= 3.0 + 1e-9);
        TestEqual(TEXT("Non-finite step falls back"), StepSuspensionLoad(Car, Rest, 0.0, -1.0), SuspensionLoad(Car, Rest, 0.0), 1e-9);
    }

    // Axes: Godot -z forward is Unreal +X; x right stays +Y; y up is +Z.
    TestTrue(TEXT("Forward maps to +X"), DirectionToUnreal(0.0, 0.0, -1.0).Equals(FVector(1, 0, 0)));
    TestTrue(TEXT("Right maps to +Y"), DirectionToUnreal(1.0, 0.0, 0.0).Equals(FVector(0, 1, 0)));
    TestTrue(TEXT("Up maps to +Z"), DirectionToUnreal(0.0, 1.0, 0.0).Equals(FVector(0, 0, 1)));
    const FSeatDefinition& Driver = *DriverSeat(Car);
    TestTrue(TEXT("Driver sits on the left"), SeatPointCm(Driver).Y < 0.0);
    TestTrue(TEXT("Driver's door is outside the body"), FMath::Abs(DoorPointCm(Driver).Y) > CollisionHalfExtentCm(Car).Y);
    TestTrue(TEXT("Front wheels ahead of rear"), WheelAttachCm(Car, 0).X > WheelAttachCm(Car, 2).X);
    TestTrue(TEXT("Left wheels on the left"), WheelAttachCm(Car, 0).Y < 0.0 && WheelAttachCm(Car, 1).Y > 0.0);
    TestTrue(TEXT("Ride height clears the wheel"), RideHeightCm(Car) > Car.WheelRadius * 100.0);

    // Steering: toward the input at the steering rate, less lock at speed, never NaN.
    const double OneStep = Dynamics::StepSteerAngle(Car, 0.0, 1.0, 0.0, Step);
    TestTrue(TEXT("Steering turns right gradually"), OneStep > 0.0 && OneStep < FMath::DegreesToRadians(Car.SteeringAngle));
    double Settled = 0.0;
    for (int32 Index = 0; Index < 120; ++Index)
    {
        Settled = Dynamics::StepSteerAngle(Car, Settled, 1.0, 0.0, Step);
    }
    TestEqual(TEXT("Full lock at rest"), Settled, FMath::DegreesToRadians(Car.SteeringAngle), 1e-9);
    double Fast = 0.0;
    for (int32 Index = 0; Index < 120; ++Index)
    {
        Fast = Dynamics::StepSteerAngle(Car, Fast, 1.0, 30.0, Step);
    }
    TestTrue(TEXT("Less lock at speed"), Fast < Settled * 0.7);
    TestEqual(TEXT("NaN input keeps the angle"), Dynamics::StepSteerAngle(Car, 0.1, std::numeric_limits<double>::quiet_NaN(), 0.0, Step), 0.1);

    // Suspension pushes, never pulls.
    TestTrue(TEXT("Compressed spring pushes"), Dynamics::SuspensionLoad(Car, 0.1, 0.0) > 0.0);
    TestEqual(TEXT("Extended spring does not pull"), Dynamics::SuspensionLoad(Car, -0.1, 0.0), 0.0);
    TestEqual(TEXT("Rebounding fast does not pull"), Dynamics::SuspensionLoad(Car, 0.01, 10.0), 0.0);

    // Tyres: grip against the slide, capped by the load; the handbrake frees only the rear.
    const double Load = Car.Mass * Dynamics::Gravity / WheelCount;
    TestTrue(TEXT("Lateral force opposes a slide"), Dynamics::LateralForce(Car, 0, 1.0, Load, false, 1.0) < 0.0);
    TestEqual(TEXT("Slide capped by load"), FMath::Abs(Dynamics::LateralForce(Car, 0, 50.0, Load, false, 1.0)),
        Dynamics::LateralFrictionLimit * Load, 1e-6);
    TestEqual(TEXT("Handbrake leaves front grip"), Dynamics::LateralForce(Car, 0, 0.2, Load, true, 1.0),
        Dynamics::LateralForce(Car, 0, 0.2, Load, false, 1.0));
    TestTrue(TEXT("Handbrake frees the rear"), FMath::Abs(Dynamics::LateralForce(Car, 2, 0.2, Load, true, 1.0))
        < FMath::Abs(Dynamics::LateralForce(Car, 2, 0.2, Load, false, 1.0)));

    // Engine: front-wheel drive, fading toward top speed, reverse limited to reverse speed.
    TestTrue(TEXT("Front wheel driven"), Dynamics::LongitudinalForce(Car, 0, 0.0, 0.0, 1.0, 0.0, false, 1.0, Step) > 0.0);
    TestEqual(TEXT("Rear wheel not driven"), Dynamics::LongitudinalForce(Car, 2, 0.0, 0.0, 1.0, 0.0, false, 1.0, Step), 0.0);
    TestEqual(TEXT("No thrust at top speed"), Dynamics::LongitudinalForce(Car, 0, Car.MaxSpeed, Car.MaxSpeed, 1.0, 0.0, false, 1.0, Step), 0.0);
    TestTrue(TEXT("Reverse pushes back"), Dynamics::LongitudinalForce(Car, 0, 0.0, 0.0, -1.0, 0.0, false, 1.0, Step) < 0.0);
    TestEqual(TEXT("No reverse thrust past reverse speed"),
        Dynamics::LongitudinalForce(Car, 0, -Car.ReverseSpeed, -Car.ReverseSpeed, -1.0, 0.0, false, 1.0, Step), 0.0);
    // A brake never reverses the wheel: at a crawl it takes exactly what stops it this step.
    const double Crawl = 0.01;
    const double Braking = Dynamics::LongitudinalForce(Car, 2, Crawl, Crawl, 0.0, 1.0, false, 1.0, Step);
    TestEqual(TEXT("Brake stops, does not reverse"), Braking, -Crawl * (Car.Mass / WheelCount) / Step, 1e-6);
    TestTrue(TEXT("Handbrake brakes the rear"), Dynamics::LongitudinalForce(Car, 2, 5.0, 5.0, 0.0, 0.0, true, 1.0, Step) < 0.0);
    TestEqual(TEXT("Handbrake leaves the front"), Dynamics::LongitudinalForce(Car, 0, 5.0, 5.0, 0.0, 0.0, true, 1.0, Step), 0.0);

    // Pedals: back brakes while rolling forward, reverses once stopped.
    double Throttle = 0.0;
    double Brake = 0.0;
    Dynamics::Pedals(1.0, 0.0, Throttle, Brake);
    TestTrue(TEXT("Forward is throttle"), Throttle == 1.0 && Brake == 0.0);
    Dynamics::Pedals(-1.0, 10.0, Throttle, Brake);
    TestTrue(TEXT("Back brakes while rolling"), Throttle == 0.0 && Brake == 1.0);
    Dynamics::Pedals(-1.0, 0.0, Throttle, Brake);
    TestTrue(TEXT("Back reverses when stopped"), Throttle == -1.0 && Brake == 0.0);

    // Idle hold: a parked car without throttle rests on its brake; with throttle it does not.
    TestEqual(TEXT("Idle hold at rest"), Dynamics::HeldBrake(0.0, 0.0, 0.1), 1.0);
    TestEqual(TEXT("No hold while rolling"), Dynamics::HeldBrake(0.0, 0.0, 5.0), 0.0);
    TestEqual(TEXT("No hold on throttle"), Dynamics::HeldBrake(0.5, 0.0, 0.1), 0.0);
    TestTrue(TEXT("Held at rest"), Dynamics::IsHeld(0.0, 1.0, 0.1));
    TestFalse(TEXT("Not held while rolling"), Dynamics::IsHeld(0.0, 1.0, 5.0));
    TestFalse(TEXT("Not held on throttle"), Dynamics::IsHeld(-0.6, 0.0, 0.0));

    // A held wheel cancels its share of the slope's pull and its own creep within the step, up to its limit.
    const double Share = Car.Mass / WheelCount;
    const double CrossFall = Dynamics::Gravity * FMath::Sin(FMath::DegreesToRadians(1.4));
    TestEqual(TEXT("Hold cancels the slope at rest"), Dynamics::HoldForce(0.0, CrossFall, Share, Step, 1.0e6), -CrossFall * Share, 1e-9);
    TestEqual(TEXT("Hold cancels creep too"), Dynamics::HoldForce(0.035, CrossFall, Share, Step, 1.0e6),
        -(0.035 / Step + CrossFall) * Share, 1e-9);
    TestEqual(TEXT("Hold is limited"), Dynamics::HoldForce(0.0, 9.81, Share, Step, 100.0), -100.0);
    TestEqual(TEXT("No hold without grip"), Dynamics::HoldForce(0.0, CrossFall, Share, Step, 0.0), 0.0);

    // QA 2026-11-19, G7: forces sized "within this step" use the step the scene integrates, not the frame. On a
    // 100 ms hitch the scene integrates 1/30 s; a hold sized for the frame left two thirds of the creep.
    const double Limit = 1.0 / 30.0;
    TestEqual(TEXT("Short frame integrates whole"), Dynamics::IntegratedSeconds(Step, Limit), Step);
    TestEqual(TEXT("Long frame integrates the limit"), Dynamics::IntegratedSeconds(0.1, Limit), Limit);
    TestEqual(TEXT("No limit"), Dynamics::IntegratedSeconds(0.1, 0.0), 0.1);
    TestEqual(TEXT("No frame"), Dynamics::IntegratedSeconds(0.0, Limit), 0.0);
    const double Creep = 0.5;
    const double Held = Dynamics::HoldForce(Creep, 0.0, Share, Dynamics::IntegratedSeconds(0.1, Limit), 1.0e6);
    TestEqual(TEXT("A hitch's hold stops the creep in the integrated step"), Creep + Held / Share * Limit, 0.0, 1e-9);
    const double FrameSized = Dynamics::HoldForce(Creep, 0.0, Share, 0.1, 1.0e6);
    TestTrue(TEXT("A hold sized for the frame would not"), Creep + FrameSized / Share * Limit > 0.3);
    // 0.1 m/s is within what the front brake can stop in one step (5200 N over four wheels).
    const double Braked = Dynamics::LongitudinalForce(Car, 0, 0.1, 0.1, 0.0, 1.0, false, 1.0, Dynamics::IntegratedSeconds(0.1, Limit));
    TestEqual(TEXT("A hitch's brake still stops a slow wheel in the step"), 0.1 + Braked / Share * Limit, 0.0, 1e-9);
    TestEqual(TEXT("Brake limit at the front"), Dynamics::BrakeLimit(Car, 0, 1.0, true, 1.0), Car.BrakeForce / WheelCount, 1e-9);
    TestEqual(TEXT("Handbrake adds at the rear"), Dynamics::BrakeLimit(Car, 2, 1.0, true, 1.0),
        (Car.BrakeForce + Car.HandbrakeForce) / WheelCount, 1e-9);
    TestTrue(TEXT("The brake holds the hatchback on a 10% grade"),
        Dynamics::BrakeLimit(Car, 0, 1.0, false, 1.0) > Share * Dynamics::Gravity * 0.1);

    // Resistance, river and crashes.
    TestEqual(TEXT("No resistance at rest"), Dynamics::Resistance(Car, 0.0, 4), 0.0);
    TestTrue(TEXT("Rolling adds resistance"), Dynamics::Resistance(Car, 10.0, 4) > Dynamics::Resistance(Car, 10.0, 0));
    TestEqual(TEXT("No buoyancy out of water"), Dynamics::Buoyancy(Car, -0.2), 0.0);
    TestEqual(TEXT("Buoyancy capped"), Dynamics::Buoyancy(Car, 10.0), Car.Mass * Dynamics::Gravity * Dynamics::WaterMaxDepth, 1e-6);
    TestTrue(TEXT("Crash threshold"), Dynamics::IsImpact(2.0) && !Dynamics::IsImpact(1.0) && !Dynamics::IsImpact(std::numeric_limits<double>::quiet_NaN()));

    // A lapsed intent (QA 2026-11-19): held keys that stop arriving brake; a released wheel coasts; no driver brakes.
    TestEqual(TEXT("Dropped while throttling brakes"), Dynamics::BrakeAfterLapsedIntent(true, 1.f, 0.f, 0.f, false), 1.f);
    TestEqual(TEXT("Dropped while steering brakes"), Dynamics::BrakeAfterLapsedIntent(true, 0.f, 0.f, -0.5f, false), 1.f);
    TestEqual(TEXT("Dropped on the handbrake brakes"), Dynamics::BrakeAfterLapsedIntent(true, 0.f, 0.f, 0.f, true), 1.f);
    TestEqual(TEXT("Released everything coasts"), Dynamics::BrakeAfterLapsedIntent(true, 0.f, 0.f, 0.f, false), 0.f);
    TestEqual(TEXT("Nobody at the wheel brakes"), Dynamics::BrakeAfterLapsedIntent(false, 0.f, 0.f, 0.f, false), 1.f);

    // Surfaces: unknown stays neutral, wet asphalt loses grip, water barely drives.
    TestEqual(TEXT("Unknown surface neutral"), Dynamics::SurfaceGrip(TEXT("unknown"), 1.0), 1.0);
    TestTrue(TEXT("Wet asphalt slips"), Dynamics::SurfaceGrip(TEXT("asphalt"), 1.0) < Dynamics::SurfaceGrip(TEXT("asphalt"), 0.0));
    TestTrue(TEXT("Water barely drives"), Dynamics::SurfaceTraction(TEXT("water"), 0.0) < 0.1);
    TestEqual(TEXT("NaN wetness is dry"), Dynamics::SurfaceGrip(TEXT("asphalt"), std::numeric_limits<double>::quiet_NaN()), Dynamics::SurfaceGrip(TEXT("asphalt"), 0.0));
    return true;
}

#endif
