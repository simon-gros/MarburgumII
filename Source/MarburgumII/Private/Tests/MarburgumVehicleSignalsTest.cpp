#include "MarburgumVehicleSignals.h"
#include "MarburgumPilotLampFit.h"
#include "MarburgumTrafficDriving.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarburgumVehicleSignalsTest, "Marburgum.Vehicles.Signals",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMarburgumVehicleSignalsTest::RunTest(const FString& Parameters)
{
    using namespace MarburgumII::Vehicles::Signals;
    using namespace MarburgumII::TrafficDriving;
    const uint8 Parked = Pack(false, false, true, 1, 0, 0, 0);
    TestEqual(TEXT("A parked car with its holding brake does not light the street"), Parked, uint8(0));
    const uint8 Day = Pack(true, false, false, 1, 0, 3, 0);
    TestTrue(TEXT("Daytime braking lights independently of running lights"), Lamps(Day, false).bBrake && !Lamps(Day, false).bHead);
    const uint8 Night = Pack(true, false, true, 0, -0.5, 0, (1 << 0) | (1 << 3));
    const auto Left = Lamps(Night, false);
    const auto Right = Lamps(Night, true);
    TestTrue(TEXT("Damage disables only the affected corners"), !Left.bHead && Left.bTail && Left.bReverse
        && Right.bHead && !Right.bTail && !Right.bReverse);
    TestTrue(TEXT("Reverse lamp remains on while rolling backward"), Lamps(Pack(true, false, false, 0, 0, -1, 0), true).bReverse);
    TestEqual(TEXT("Wreck unpowers every lamp"), Pack(true, true, true, 1, -1, -1, 0x0F), BrokenMask);
    TestTrue(TEXT("Poor visibility activates running lamps in daylight"), WantsRunningLights(25, -2, true, false));
    TestTrue(TEXT("Twilight hysteresis avoids flapping"), !WantsRunningLights(-1.6, -2, false, false)
        && WantsRunningLights(-1.6, -2, false, true));
    TestTrue(TEXT("Loop pitch increases with road speed and load without simulating gears"),
        EnginePitch(12, QuantizeLoad(0.7)) > EnginePitch(0, 0) && EnginePitch(-12, 0) == EnginePitch(12, 0));
    const auto Dry = WeatherScale(0, 0, 0);
    const auto Wet = WeatherScale(1, 0, 0);
    const auto Snow = WeatherScale(1, 0.1, 0);
    const auto Fog = WeatherScale(0, 0, 0.8);
    TestTrue(TEXT("Rain and snow lower AI speed and usable braking"), Dry.Speed > Wet.Speed && Wet.Speed > Snow.Speed
        && Dry.Brake > Wet.Brake && Wet.Brake > Snow.Brake);
    TestTrue(TEXT("Fog lowers target speed without reducing dry grip"), Fog.Speed < Dry.Speed && Fog.Brake == Dry.Brake);
    TestTrue(TEXT("In rain the AI approaches stop lines more cautiously"),
        ApproachSpeed(0, 18, 2.8 * Wet.Brake, 0.45) < ApproachSpeed(0, 18, 2.8 * Dry.Brake, 0.45));
    using namespace MarburgumII::Vehicles::PilotLampFit;
    for (const TCHAR* Shell : {GolfShell, MercedesShell})
    {
        for (int32 Index = 0; Index < LampCount; ++Index)
        {
            FVector Position = FVector::ZeroVector;
            TestTrue(TEXT("All six pilot lamps have measured shell positions"), Find(Shell, Index, Position));
            TestTrue(TEXT("Lamps stay at the correct end and side of the shell"),
                (Index < 2 ? Position.X > 0 : Position.X < 0) && (Index % 2 == 0 ? Position.Y < 0 : Position.Y > 0));
        }
    }
    FVector Fallback(1,2,3);
    TestFalse(TEXT("An unknown shell leaves the generic fallback intact"), Find(TEXT("OtherShell"), 0, Fallback));
    TestEqual(TEXT("Untouched generic fallback"), Fallback, FVector(1,2,3));
    return true;
}
#endif
