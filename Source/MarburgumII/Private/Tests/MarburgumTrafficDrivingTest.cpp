#include "MarburgumTrafficDriving.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

using namespace MarburgumII::TrafficDriving;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarburgumTrafficDrivingTest, "Marburgum.Vehicles.TrafficDriving",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMarburgumTrafficDrivingTest::RunTest(const FString& Parameters)
{
    for (const FProfile& Profile : Profiles)
    {
        double Previous = Profile.CruiseSpeed;
        for (int32 Angle = 0; Angle <= 180; ++Angle)
        {
            const double Target = CornerSpeed(Profile, Angle);
            TestTrue(TEXT("Sharper corners never increase target speed"), Target <= Previous && Target > 0);
            TestEqual(TEXT("Left and right turns use the same curve"), Target, CornerSpeed(Profile, -Angle));
            Previous = Target;
        }
        const double Goal = CornerSpeed(Profile, 90.0);
        const double Far = ApproachSpeed(Goal, 25.0, Profile.ComfortableBrake, Profile.ReactionSeconds);
        const double Near = ApproachSpeed(Goal, 3.0, Profile.ComfortableBrake, Profile.ReactionSeconds);
        TestTrue(TEXT("Brake before the turn, not after it"), Far > Near && Near > Goal);
        const double Travel = Far * Profile.ReactionSeconds
            + (Far * Far - Goal * Goal) / (2.0 * Profile.ComfortableBrake);
        TestEqual(TEXT("Cap fits reaction plus braking distance"), Travel, 25.0, 1.e-6);
        TestEqual(TEXT("Stop line reaches zero target"), ApproachSpeed(0.0, 0.0, Profile.ComfortableBrake, Profile.ReactionSeconds), 0.0);
    }
    TestTrue(TEXT("Heavy traffic brakes earlier than agile traffic"),
        ApproachSpeed(0.0, 12.0, Profiles[3].ComfortableBrake, Profiles[3].ReactionSeconds)
        < ApproachSpeed(0.0, 12.0, Profiles[1].ComfortableBrake, Profiles[1].ReactionSeconds));
    const FPedals Accelerate = Pedals(3.0, 9.0, false);
    const FPedals Brake = Pedals(9.0, 3.0, false);
    const FPedals Coast = Pedals(7.0, 7.0, false);
    const FPedals Emergency = Pedals(3.0, 9.0, true);
    TestTrue(TEXT("Pedals do not fight each other"), Accelerate.Throttle > 0 && Accelerate.Brake == 0
        && Brake.Throttle == 0 && Brake.Brake > 0 && Coast.Throttle == 0 && Coast.Brake == 0);
    TestTrue(TEXT("Emergency stop overrides acceleration"), Emergency.Throttle == 0 && Emergency.Brake == 1);
    return true;
}
#endif
