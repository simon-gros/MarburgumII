#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "MarburgumVehicleDamage.h"
#include "Particles/ParticleSystem.h"
#include "Sound/SoundCue.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarburgumLegacyVehicleFireTest, "Marburgum.Vehicle.LegacyFireLifecycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMarburgumLegacyVehicleFireTest::RunTest(const FString& Parameters)
{
    using namespace MarburgumII::VehicleDamage;
    using namespace MarburgumII::VehicleCondition;
    const auto Random = [](int32 Min, int32) { return Min; };
    FState State;
    FCrash Crash;
    Crash.DeltaVelocityLocalCmPerSecond = FVector(-1000, 0, 0);
    Crash.Who = EWho::Player;
    const auto Damage = ApplyCrash(State, FBody{}, Crash, 1.0, Random);
    TestTrue(TEXT("A hard impact damages a sound car"), Damage.bCounted && State.Health < MaxHealth);
    TestFalse(TEXT("One moderate crash does not ignite"), State.IsBurning());
    State.Health = FireBelowHealth - 1.0;
    TestTrue(TEXT("Damage below the original threshold starts the fire"), Step(State, 0.01, false, Random).bCaughtFire);
    TestFalse(TEXT("Wreck does not occur early"), Step(State, FuseSeconds - 0.1, false, Random).bExploded);
    TestTrue(TEXT("Fuse emits one wreck transition"), Step(State, 0.2, false, Random).bExploded && State.bWrecked);
    TestTrue(TEXT("Wreck continues burning"), State.IsBurning());
    TestFalse(TEXT("Wreck cannot explode again"), Step(State, WreckBurnSeconds, false, Random).bExploded);
    TestFalse(TEXT("Wreck fire expires"), State.IsBurning());
    TestNotNull(TEXT("Original smoke emitter loads"), LoadObject<UParticleSystem>(nullptr,
        TEXT("/Game/StarterContent/Particles/P_Smoke.P_Smoke")));
    TestNotNull(TEXT("Original fire emitter loads"), LoadObject<UParticleSystem>(nullptr,
        TEXT("/Game/StarterContent/Particles/P_Fire.P_Fire")));
    TestNotNull(TEXT("Original explosion emitter loads"), LoadObject<UParticleSystem>(nullptr,
        TEXT("/Game/StarterContent/Particles/P_Explosion.P_Explosion")));
    TestNotNull(TEXT("Original explosion sound loads"), LoadObject<USoundCue>(nullptr,
        TEXT("/Game/StarterContent/Audio/Explosion_Cue.Explosion_Cue")));
    return true;
}
#endif
