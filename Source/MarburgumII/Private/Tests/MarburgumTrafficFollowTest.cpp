#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Components/BoxComponent.h"
#include "Components/SplineComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "MarburgumGameState.h"
#include "MarburgumTrafficDriving.h"
#include "MarburgumTrafficRoute.h"
#include "MarburgumVehicle.h"

// ADR-100: the traffic pilot follows a moving leader by its speed (audit A-14), and an empty car that cannot
// follow its lane gives the route up instead of blocking it forever (audit C-10, part of A-05).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarburgumTrafficFollowTest, "Marburgum.Vehicles.TrafficFollow",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace MarburgumTrafficFollowTests
{
    using namespace MarburgumII::TrafficDriving;

    class FDriveFollow final : public IAutomationLatentCommand
    {
    public:
        explicit FDriveFollow(FAutomationTestBase& InTest) : Test(InTest) {}
        ~FDriveFollow() override { Close(); }
        bool Update() override;

    private:
        static constexpr double LaneLength = 40000.0;
        static constexpr double ReleaseLaneY = 8000.0;
        static constexpr double WindowStart = 10.0;
        static constexpr double WindowEnd = 16.0;
        static constexpr int32 Steps = 60 * 20;

        bool Setup();
        void Close();
        AMarburgumVehicle* SpawnCar(const FVector& At, AMarburgumTrafficRoute* Route, EMarburgumTrafficProfile Profile) const;

        FAutomationTestBase& Test;
        UWorld* World = nullptr;
        AMarburgumVehicle* Leader = nullptr;
        AMarburgumVehicle* Follower = nullptr;
        AMarburgumVehicle* Stray = nullptr;
        AMarburgumTrafficRoute* StrayRoute = nullptr;
        int32 Step = 0;
        uint64 LastFrame = MAX_uint64;
        double MinGap = TNumericLimits<double>::Max();
        double GapSum = 0.0;
        double LeaderSpeedSum = 0.0;
        double FollowerSpeedSum = 0.0;
        int32 WindowSamples = 0;
        bool bStrayHeldAtFive = false;
    };

    AMarburgumVehicle* FDriveFollow::SpawnCar(const FVector& At, AMarburgumTrafficRoute* Route, EMarburgumTrafficProfile Profile) const
    {
        FActorSpawnParameters Spawn;
        Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        auto* Car = World->SpawnActor<AMarburgumVehicle>(At + FVector(0, 0, 65), FRotator::ZeroRotator, Spawn);
        Car->ImportedTuningId = TEXT("vw_golf_ii");
        Car->TrafficRoute = Route;
        Car->TrafficProfile = Profile;
        return Car;
    }

    bool FDriveFollow::Setup()
    {
        const auto Init = UWorld::InitializationValues().CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
        World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Init);
        if (!Test.TestNotNull(TEXT("Transient follow world"), World)) { return false; }
        GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
        AActor* Ground = World->SpawnActor<AActor>();
        UBoxComponent* Box = NewObject<UBoxComponent>(Ground);
        Ground->SetRootComponent(Box);
        Box->SetBoxExtent(FVector(LaneLength * 0.5 + 2000, ReleaseLaneY + 2000, 50));
        Box->SetCollisionProfileName(TEXT("BlockAll"));
        Box->SetWorldLocation(FVector(LaneLength * 0.5, ReleaseLaneY * 0.5, -50));
        Box->RegisterComponent();
        auto* State = World->SpawnActor<AMarburgumGameState>();
        const auto MakeRoute = [this](double Y)
        {
            auto* Route = World->SpawnActor<AMarburgumTrafficRoute>();
            Route->SpeedLimit = 14.0;
            Route->Lane->SetSplinePoints({ FVector(0, Y, 0), FVector(LaneLength, Y, 0) }, ESplineCoordinateSpace::World);
            Route->Lane->UpdateSpline();
            return Route;
        };
        AMarburgumTrafficRoute* Lane = MakeRoute(0.0);
        // A slow, heavy-profile leader 25 m ahead of an agile follower on the same lane.
        Leader = SpawnCar(FVector(2500, 0, 0), Lane, EMarburgumTrafficProfile::Heavy);
        Follower = SpawnCar(FVector(0, 0, 0), Lane, EMarburgumTrafficProfile::Everyday);
        // An empty traffic car 6 m off its own lane: it can never follow it.
        StrayRoute = MakeRoute(ReleaseLaneY);
        Stray = SpawnCar(FVector(1000, ReleaseLaneY + 600, 0), StrayRoute, EMarburgumTrafficProfile::Everyday);
        World->SetGameState(State);
        FMarburgumWeather Weather;
        Weather.bKnown = true;
        State->SetWeather(Weather);
        World->InitializeActorsForPlay(FURL());
        World->GetWorldSettings()->NotifyBeginPlay();
        World->GetWorldSettings()->NotifyMatchStarted();
        return Test.TestTrue(TEXT("Cars entered play"), Leader->HasActorBegunPlay() && Follower->HasActorBegunPlay() && Stray->HasActorBegunPlay());
    }

    void FDriveFollow::Close()
    {
        if (!World) { return; }
        World->EndPlay(EEndPlayReason::Quit);
        World->DestroyWorld(false);
        GEngine->DestroyWorldContext(World);
        World = nullptr;
        Leader = Follower = Stray = nullptr;
        StrayRoute = nullptr;
    }

    bool FDriveFollow::Update()
    {
        // Step once per engine frame so Chaos publishes fresh body transforms.
        if (LastFrame == GFrameCounter) { return false; }
        LastFrame = GFrameCounter;
        if (!World && !Setup()) { Close(); return true; }
        World->Tick(LEVELTICK_All, 1.f / 60.f);
        const double Time = World->GetTimeSeconds();

        const double HalfLength = Follower->GetDefinition()->BodyLength * 50.0;
        const double Gap = (Leader->GetActorLocation().X - HalfLength - (Follower->GetActorLocation().X + HalfLength)) / 100.0;
        MinGap = FMath::Min(MinGap, Gap);
        if (Time >= WindowStart && Time < WindowEnd)
        {
            GapSum += Gap;
            LeaderSpeedSum += Leader->GetForwardSpeed();
            FollowerSpeedSum += Follower->GetForwardSpeed();
            ++WindowSamples;
        }
        if (!bStrayHeldAtFive && Time >= 5.0)
        {
            bStrayHeldAtFive = true;
            Test.TestTrue(TEXT("Off-lane car still holds its route before the release time"),
                Stray->TrafficRoute == StrayRoute && Stray->IsTrafficControlling() && FMath::Abs(Stray->GetForwardSpeed()) < 0.25);
        }
        if (++Step < Steps) { return false; }

        const double MeanGap = WindowSamples ? GapSum / WindowSamples : 0.0;
        const double LeaderMean = WindowSamples ? LeaderSpeedSum / WindowSamples : 0.0;
        const double FollowerMean = WindowSamples ? FollowerSpeedSum / WindowSamples : 0.0;
        Test.AddInfo(FString::Printf(TEXT("Follow %.0f-%.0f s: leader %.2f m/s, follower %.2f m/s, mean gap %.2f m, min gap %.2f m, impacts %d/%d"),
            WindowStart, WindowEnd, LeaderMean, FollowerMean, MeanGap, MinGap, Leader->GetImpactCount(), Follower->GetImpactCount()));
        Test.TestTrue(TEXT("The leader was moving in the window"), LeaderMean > 5.0);
        Test.TestTrue(FString::Printf(TEXT("Follower keeps the leader's pace (%.2f vs %.2f m/s)"), FollowerMean, LeaderMean),
            FollowerMean >= 0.9 * LeaderMean);
        // Treating the leader as parked settles at reaction + braking distance + clearance: about 22.9 m behind a
        // 9.5 m/s leader for the everyday profile. Following by speed settles at about 15.4 m; 19 m splits them.
        Test.TestTrue(FString::Printf(TEXT("Follower closes to a speed-based headway (mean gap %.2f m)"), MeanGap), MeanGap > 3.0 && MeanGap < 19.0);
        Test.TestTrue(FString::Printf(TEXT("Never closer than the stop clearance (min gap %.2f m)"), MinGap), MinGap >= 2.0);
        Test.TestEqual(TEXT("No impacts while following"), Leader->GetImpactCount() + Follower->GetImpactCount(), 0);

        Test.AddInfo(FString::Printf(TEXT("Stray: route=%s controlling=%d speed=%.2f m/s"),
            *GetNameSafe(Stray->TrafficRoute), Stray->IsTrafficControlling(), Stray->GetForwardSpeed()));
        Test.TestTrue(TEXT("Off-lane car gave its route up and parked"),
            Stray->TrafficRoute == nullptr && !Stray->IsTrafficControlling() && FMath::Abs(Stray->GetForwardSpeed()) < 0.25);
        Test.TestEqual(TEXT("Off-lane car never moved into anything"), Stray->GetImpactCount(), 0);
        Close();
        return true;
    }
}

bool FMarburgumTrafficFollowTest::RunTest(const FString& Parameters)
{
    // Pure law: a still leader is the old obstacle stop; a moving one buys room.
    using namespace MarburgumII::TrafficDriving;
    TestEqual(TEXT("A stopped leader is an obstacle"), FollowSpeed(0.0, 20.0, 2.5, 2.8, 0.45), ApproachSpeed(0.0, 17.5, 2.8, 0.45), 1e-9);
    TestEqual(TEXT("Oncoming counts as stopped"), FollowSpeed(-10.0, 20.0, 2.5, 2.8, 0.45), ApproachSpeed(0.0, 17.5, 2.8, 0.45), 1e-9);
    TestTrue(TEXT("A moving leader allows more speed"), FollowSpeed(10.0, 20.0, 2.5, 2.8, 0.45) > FollowSpeed(0.0, 20.0, 2.5, 2.8, 0.45));
    // Worst case: the leader brakes at LeaderHardBrake from 12 m/s; the follower at its cap reacts, then brakes at
    // 1.0 g (full brake). It must stop behind where the leader stopped.
    {
        const double Leader = 12.0, Gap = 15.0, Clearance = 2.5, Comfortable = 2.8, Reaction = 0.45;
        const double Speed = FollowSpeed(Leader, Gap, Clearance, Comfortable, Reaction);
        const double FollowerTravel = Speed * Reaction + Speed * Speed / (2.0 * Comfortable);
        const double LeaderTravel = Leader * Leader / (2.0 * LeaderHardBrake);
        TestTrue(FString::Printf(TEXT("Hard-braking leader: follower at %.2f m/s stops %.2f m behind it"), Speed, Gap + LeaderTravel - FollowerTravel),
            Gap + LeaderTravel - FollowerTravel >= Clearance - 1e-6);
    }
    ADD_LATENT_AUTOMATION_COMMAND(MarburgumTrafficFollowTests::FDriveFollow(*this));
    return true;
}
#endif
