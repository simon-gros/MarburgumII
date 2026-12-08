#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Components/BoxComponent.h"
#include "Components/SplineComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "MarburgumGameState.h"
#include "MarburgumTrafficRoute.h"
#include "MarburgumVehicle.h"

// ADR-099, audit A-13: the traffic pilot's obstacle sweep covers the body with a margin, low and high.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarburgumTrafficSweepTest, "Marburgum.Vehicles.TrafficSweep",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace MarburgumTrafficSweepTests
{
    /** Three cars, each on its own lane, each with something in the way that the old 40-100 cm, body-width sweep missed or barely saw. */
    class FDriveSweep final : public IAutomationLatentCommand
    {
    public:
        explicit FDriveSweep(FAutomationTestBase& InTest) : Test(InTest) {}
        ~FDriveSweep() override { Close(); }
        bool Update() override;

    private:
        enum ECase { LowBox, BendOutside, StoppedOnBend, CaseCount };
        static constexpr double LaneSpacing = 6000.0;
        static constexpr double Radius = 2000.0;
        static constexpr double Straight = 3000.0;

        struct FCase
        {
            AMarburgumVehicle* Car = nullptr;
            AMarburgumTrafficRoute* Route = nullptr;
            AActor* Obstacle = nullptr;
            double MinGap = TNumericLimits<double>::Max();
            double Progress = 0.0;
        };

        bool Setup();
        void Close();
        FAutomationTestBase& Test;
        UWorld* World = nullptr;
        FCase Cases[CaseCount];
        int32 Step = 0;
        uint64 LastFrame = MAX_uint64;
    };

    void FDriveSweep::Close()
    {
        if (!World) { return; }
        World->EndPlay(EEndPlayReason::Quit);
        World->DestroyWorld(false);
        GEngine->DestroyWorldContext(World);
        World = nullptr;
        for (FCase& Case : Cases) { Case = FCase(); }
    }

    bool FDriveSweep::Setup()
    {
        const auto Init = UWorld::InitializationValues().CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
        World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Init);
        if (!Test.TestNotNull(TEXT("Transient sweep world"), World)) { return false; }
        GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
        const auto AddBox = [this](FVector Location, FVector Extent)
        {
            AActor* Actor = World->SpawnActor<AActor>();
            UBoxComponent* Box = NewObject<UBoxComponent>(Actor);
            Actor->SetRootComponent(Box);
            Box->SetBoxExtent(Extent);
            Box->SetCollisionProfileName(TEXT("BlockAll"));
            Box->SetWorldLocation(Location);
            Box->RegisterComponent();
            return Actor;
        };
        AddBox(FVector(4000, LaneSpacing, -50), FVector(9000, 2 * LaneSpacing, 50));
        auto* State = World->SpawnActor<AMarburgumGameState>();
        FActorSpawnParameters Spawn;
        Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        // A 30 m straight run-in, a 90-degree bend of 20 m radius towards +Y (right in Unreal), then straight again.
        const auto BendPoints = [](double Y)
        {
            TArray<FVector> Points = { FVector(0, Y, 0) };
            const FVector2D Center(Straight, Y + Radius);
            for (int32 Degrees = 0; Degrees <= 90; Degrees += 10)
            {
                const double A = FMath::DegreesToRadians(static_cast<double>(Degrees));
                Points.Add(FVector(Center.X + Radius * FMath::Sin(A), Center.Y - Radius * FMath::Cos(A), 0));
            }
            Points.Add(FVector(Straight + Radius, Y + Radius + 3000, 0));
            return Points;
        };
        const auto AtBend = [](double Y, double Degrees, double FromCenter)
        {
            const double A = FMath::DegreesToRadians(Degrees);
            return FVector(Straight + FromCenter * FMath::Sin(A), Y + Radius - FromCenter * FMath::Cos(A), 0);
        };
        for (int32 I = 0; I < CaseCount; ++I)
        {
            FCase& Case = Cases[I];
            const double Y = I * LaneSpacing;
            Case.Route = World->SpawnActor<AMarburgumTrafficRoute>();
            Case.Route->SpeedLimit = 10.0;
            const TArray<FVector> Points = I == LowBox ? TArray<FVector>{ FVector(0, Y, 0), FVector(9000, Y, 0) } : BendPoints(Y);
            Case.Route->Lane->SetSplinePoints(Points, ESplineCoordinateSpace::World);
            for (int32 P = 0; P < Points.Num(); ++P) { Case.Route->Lane->SetSplinePointType(P, ESplinePointType::CurveClamped, false); }
            Case.Route->Lane->UpdateSpline();
            Case.Car = World->SpawnActor<AMarburgumVehicle>(FVector(0, Y, 65), FRotator::ZeroRotator, Spawn);
            Case.Car->ImportedTuningId = TEXT("vw_golf_ii");
            Case.Car->TrafficRoute = Case.Route;
            const double HalfWidth = Case.Car->GetDefinition()->BodyWidth * 50.0;
            if (I == LowBox)
            {
                // 30 cm high: below the old 40 cm floor.
                Case.Obstacle = AddBox(FVector(4500, Y, 15), FVector(40, 60, 15));
            }
            else if (I == BendOutside)
            {
                // Halfway round the bend, its inner face 15 cm outside the body's half-width.
                constexpr double Half = 25.0;
                const FVector At = AtBend(Y, 45.0, Radius + HalfWidth + 15.0 + Half);
                Case.Obstacle = AddBox(At + FVector(0, 0, 60), FVector(Half, Half, 60));
                Case.Obstacle->SetActorRotation(FRotator(0, 45, 0));
            }
            else
            {
                // A car parked on the bend, facing along it.
                const FVector At = AtBend(Y, 50.0, Radius);
                Case.Obstacle = World->SpawnActor<AMarburgumVehicle>(At + FVector(0, 0, 65), FRotator(0, 50, 0), Spawn);
            }
        }
        World->SetGameState(State);
        FMarburgumWeather Weather;
        Weather.bKnown = true;
        State->SetWeather(Weather);
        World->InitializeActorsForPlay(FURL());
        World->GetWorldSettings()->NotifyBeginPlay();
        World->GetWorldSettings()->NotifyMatchStarted();
        for (const FCase& Case : Cases)
        {
            if (!Test.TestTrue(TEXT("Every car entered play"), Case.Car->HasActorBegunPlay())) { return false; }
        }
        return true;
    }

    bool FDriveSweep::Update()
    {
        // Step once per engine frame so Chaos publishes fresh body transforms.
        if (LastFrame == GFrameCounter) { return false; }
        LastFrame = GFrameCounter;
        if (!World && !Setup()) { return true; }
        World->Tick(LEVELTICK_All, 1.f / 60.f);
        for (FCase& Case : Cases)
        {
            const FBox Bounds = Case.Obstacle->GetComponentsBoundingBox(true);
            const FVector Front = Case.Car->GetActorLocation() + Case.Car->GetActorForwardVector() * Case.Car->GetDefinition()->BodyLength * 50.0;
            Case.MinGap = FMath::Min(Case.MinGap, FMath::Sqrt(Bounds.ComputeSquaredDistanceToPoint(Front)));
            Case.Progress = Case.Route->Lane->GetDistanceAlongSplineAtLocation(Case.Car->GetActorLocation(), ESplineCoordinateSpace::World);
        }
        if (++Step < 1500) { return false; }
        const TCHAR* Names[] = { TEXT("30 cm box in the lane"), TEXT("obstacle 15 cm outside the body on the bend's outside"), TEXT("car stopped on a 20 m bend") };
        for (int32 I = 0; I < CaseCount; ++I)
        {
            const FCase& Case = Cases[I];
            const double Speed = Case.Car->GetForwardSpeed();
            const int32 Impacts = Case.Car->GetImpactCount();
            Test.AddInfo(FString::Printf(TEXT("%s: progress %.1f m, closest front-to-obstacle %.2f m, final %.2f m/s, impacts %d"),
                Names[I], Case.Progress / 100.0, Case.MinGap / 100.0, Speed, Impacts));
            // Stopped, and before the obstacle: the end of the route also stops a car, after it has passed.
            const double ObstacleStation = Case.Route->Lane->GetDistanceAlongSplineAtLocation(Case.Obstacle->GetActorLocation(), ESplineCoordinateSpace::World);
            Test.TestTrue(FString::Printf(TEXT("Detected and held short: %s (stopped at %.1f m, obstacle at %.1f m)"), Names[I], Case.Progress / 100.0, ObstacleStation / 100.0),
                FMath::Abs(Speed) < 0.25 && Case.Progress > 1500.0 && Case.Progress < ObstacleStation - 200.0 && Case.MinGap > 150.0);
            Test.TestEqual(FString::Printf(TEXT("No impacts: %s"), Names[I]), Impacts, 0);
        }
        Close();
        return true;
    }
}

bool FMarburgumTrafficSweepTest::RunTest(const FString& Parameters)
{
    ADD_LATENT_AUTOMATION_COMMAND(MarburgumTrafficSweepTests::FDriveSweep(*this));
    return true;
}
#endif
