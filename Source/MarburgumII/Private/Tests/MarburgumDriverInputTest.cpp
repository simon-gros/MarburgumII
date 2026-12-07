#include "MarburgumDriverInput.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarburgumDriverInputTest, "Marburgum.Vehicles.DriverInput",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMarburgumDriverInputTest::RunTest(const FString& Parameters)
{
    using namespace MarburgumII::Vehicles::DriverInput;
    const FIntent Neutral;
    TestTrue(TEXT("Pad drift does not move or steer"), Resolve(0, 0, 0.03f, 0.03f, -0.10f, 0, false).IsNeutral());
    const FIntent Partial = Resolve(0, 0, 0.5f, 0, -0.5f, 0, false);
    TestTrue(TEXT("Partial trigger and stick preserve analog travel"), Partial.Throttle > 0 && Partial.Throttle < 0.5f && Partial.Steer < 0 && Partial.Steer > -0.5f);
    const FIntent Full = Resolve(0, 0, 1, 0, 1, 0, true);
    TestTrue(TEXT("Full throw and handbrake are available"), Full.Throttle == 1 && Full.Steer == 1 && Full.bHandbrake);
    const FIntent Brake = Resolve(0, 0, 0, 0.5f, 0, 8, false);
    const FIntent Reverse = Resolve(0, 0, 0, 0.5f, 0, 0, false);
    TestTrue(TEXT("Left trigger brakes forward motion and reverses near rest"), Brake.Brake > 0 && Brake.Throttle == 0 && Reverse.Throttle < 0 && Reverse.Brake == 0);
    const FIntent ForwardWhileReversing = Resolve(0, 0, 0.5f, 0, 0, -5, false);
    TestTrue(TEXT("Right trigger brakes before changing from reverse to forward"), ForwardWhileReversing.Throttle == 0 && ForwardWhileReversing.Brake > 0);
    const FIntent BothTriggers = Resolve(0, 0, 1, 1, 0, 0, false);
    TestTrue(TEXT("Brake wins with both triggers held"), BothTriggers.Brake == 1 && BothTriggers.Throttle == 0);
    const FIntent Keyboard = Resolve(1, -1, 0, 1, 1, 0, false);
    TestTrue(TEXT("Explicit keyboard keys win their respective axes"), Keyboard.Throttle == 1 && Keyboard.Steer == -1 && Keyboard.Brake == 0);
    TestTrue(TEXT("Seat change sends the initial state"), ShouldSend(Neutral, Neutral, 0, true, false));
    TestTrue(TEXT("Release is sent ahead of the analog rate gate"), ShouldSend(Neutral, Partial, 0, false, false));
    TestFalse(TEXT("Continuous analog changes are paced"), ShouldSend(Full, FIntent{0.5f, 0, -0.5f, true}, 0.01, false, false));
    TestTrue(TEXT("Held input sends a keepalive"), ShouldSend(Partial, Partial, 0.11, false, false));
    TestTrue(TEXT("Neutral release can be repeated after packet loss"), ShouldSend(Neutral, Neutral, 0.11, false, true));
    TestFalse(TEXT("Idle does not keep sending"), ShouldSend(Neutral, Neutral, 1, false, false));
    return true;
}
#endif
