#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Components/BoxComponent.h"
#include "Components/SplineComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "MarburgumCarLaneRoutes.h"
#include "MarburgumCarLanes.h"
#include "MarburgumGameState.h"
#include "MarburgumGroundFile.h"
#include "MarburgumTrafficRoute.h"
#include "MarburgumTrafficSignal.h"
#include "MarburgumVehicle.h"

// ADR-102: the game reads the car lane network (ADR-101), and the traffic pilot drives real junctions of it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarburgumCarLanesTest, "Marburgum.Vehicles.CarLanes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarburgumCarLaneDriveTest, "Marburgum.Vehicles.CarLaneDrive",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace MarburgumCarLanesTests
{
    using namespace MarburgumII::CarLanes;

    bool Load(FAutomationTestBase& Test, FNetwork& Network, FString* OutText = nullptr)
    {
        FString Json;
        const FString Path = FPaths::Combine(FPaths::ProjectContentDir(), LanesFile);
        if (!Test.TestTrue(*FString::Printf(TEXT("Read %s"), *Path), FFileHelper::LoadFileToString(Json, *Path))) { return false; }
        FString Error;
        if (!Parse(Json, Network, Error)) { Test.AddError(FString::Printf(TEXT("Parse car lanes: %s"), *Error)); return false; }
        // The in-level screen (ADR-104) must be for this very file.
        FString Screen;
        const FString ScreenPath = FPaths::Combine(FPaths::ProjectContentDir(), ScreenFile);
        if (!Test.TestTrue(TEXT("Read the lanes' screen"), FFileHelper::LoadFileToString(Screen, *ScreenPath))) { return false; }
        if (!ApplyScreen(Screen, MarburgumII::GroundFile::Fingerprint(Json), Network, Error)) { Test.AddError(FString::Printf(TEXT("Lanes' screen: %s"), *Error)); return false; }
        if (OutText) { *OutText = Json; }
        return true;
    }

    /** A real lane, a connector turning this way and the lane after it, all fit to drive. */
    struct FChain
    {
        int32 From = INDEX_NONE;
        int32 Connector = INDEX_NONE;
        int32 To = INDEX_NONE;
    };

    bool IsStopped(const FNetwork& Network, int32 Lane)
    {
        for (const FSignal& S : Network.Signals)
        {
            if (S.Kind != ESignalKind::Crossing && S.Stops.ContainsByPredicate([Lane](const FStop& Stop) { return Stop.Lane == Lane; })) { return true; }
        }
        return false;
    }

    FChain FindChain(const FNetwork& Network, ETurn Turn, bool bSignalled = false)
    {
        for (const FConnector& C : Network.Connectors)
        {
            if (C.Turn != Turn || !IsComfortable(C) || IsStopped(Network, C.From) != bSignalled) { continue; }
            const FLane& From = Network.Lanes[C.From];
            const FLane& To = Network.Lanes[C.To];
            if (!IsSpawnable(From) || !IsSpawnable(To) || From.bBridge || To.bBridge) { continue; }
            if (From.LengthM < 40.0 || From.LengthM > 150.0 || To.LengthM < 30.0) { continue; }
            return { C.From, C.Id, C.To };
        }
        return {};
    }

    class FDriveChain final : public IAutomationLatentCommand
    {
    public:
        FDriveChain(FAutomationTestBase& InTest, TSharedRef<FNetwork> InNetwork, ETurn InTurn, const TCHAR* InName, bool bInSignalled = false)
            : Test(InTest), Network(InNetwork), Turn(InTurn), Name(InName), bSignalled(bInSignalled) {}
        ~FDriveChain() override { Close(); }

        bool Update() override
        {
            if (LastFrame == GFrameCounter) { return false; }
            LastFrame = GFrameCounter;
            if (!World)
            {
                if (!Setup()) { Close(); return true; }
                return false;
            }
            World->Tick(LEVELTICK_All, 1.f / 60.f);
            AMarburgumTrafficRoute* Source = Routes.Lanes.FindRef(Chain.From);
            AMarburgumTrafficRoute* Through = Routes.Connectors.FindRef(Chain.Connector);
            if (bSignalled && Car->TrafficRoute == Source && FMath::Abs(Car->GetForwardSpeed()) < 0.25 && World->GetTimeSeconds() > 2.0) { HeldSeconds += 1.0 / 60.0; }
            if (bSignalled && !bEnteredJunction && Car->TrafficRoute == Through)
            {
                bEnteredJunction = true;
                EnteredOn = Source->Signal->AspectAt(Source->SignalAxis, World->GetTimeSeconds());
            }
            AMarburgumTrafficRoute* Target = Routes.Lanes.FindRef(Chain.To);
            if (Car->TrafficRoute == Target)
            {
                bReached = true;
                const double Along = Target->Lane->GetDistanceAlongSplineAtLocation(Car->GetActorLocation(), ESplineCoordinateSpace::World) / 100.0;
                Progress = FMath::Max(Progress, Along);
            }
            MaxOffset = FMath::Max(MaxOffset, OffLane());
            if (++Step < MaxSteps && !(bReached && Progress >= 15.0)) { return false; }
            const FConnector& C = Network->Connectors[Chain.Connector];
            Test.AddInfo(FString::Printf(TEXT("%s: lanes %d -> %d via connector %d (radius %.1f m, %.1f m long) at node %lld: reached=%d, %.1f m along, max off-lane %.2f m, %.1f s, impacts %d"),
                Name, Chain.From, Chain.To, Chain.Connector, C.MinRadiusM, C.LengthM, C.Node, bReached, Progress, MaxOffset,
                Step / 60.0, Car->GetImpactCount()));
            Test.TestTrue(FString::Printf(TEXT("%s: the pilot took the connector onto the next lane"), Name), bReached && Progress >= 15.0);
            Test.TestTrue(FString::Printf(TEXT("%s: stayed within 1.5 m of the lanes (%.2f m)"), Name, MaxOffset), MaxOffset <= 1.5);
            Test.TestEqual(FString::Printf(TEXT("%s: no impacts"), Name), Car->GetImpactCount(), 0);
            if (bSignalled)
            {
                Test.AddInfo(FString::Printf(TEXT("%s: %d light(s); held %.1f s before the line; entered the junction on %s"), Name, Routes.Signals.Num(), HeldSeconds,
                    EnteredOn == EMarburgumSignalAspect::Green ? TEXT("green") : EnteredOn == EMarburgumSignalAspect::Amber ? TEXT("amber") : TEXT("red")));
                Test.TestTrue(FString::Printf(TEXT("%s: a light for the junction"), Name), Routes.Signals.Num() >= 1 && Source->Signal != nullptr);
                Test.TestTrue(FString::Printf(TEXT("%s: never entered the junction on red"), Name), bEnteredJunction && EnteredOn != EMarburgumSignalAspect::Red);
            }
            Close();
            return true;
        }

    private:
        static constexpr int32 MaxSteps = 60 * 60;

        double OffLane() const
        {
            double Best = TNumericLimits<double>::Max();
            for (const auto& Pair : Routes.Lanes) { Best = FMath::Min(Best, Distance(Pair.Value)); }
            for (const auto& Pair : Routes.Connectors) { Best = FMath::Min(Best, Distance(Pair.Value)); }
            return Best / 100.0;
        }

        double Distance(const AMarburgumTrafficRoute* Route) const
        {
            const FVector At = Car->GetActorLocation();
            return FVector::Dist2D(At, Route->Lane->FindLocationClosestToWorldLocation(At, ESplineCoordinateSpace::World));
        }

        bool Setup()
        {
            Chain = FindChain(*Network, Turn, bSignalled);
            if (!Test.TestTrue(FString::Printf(TEXT("%s: a real junction to drive"), Name), Chain.Connector != INDEX_NONE)) { return false; }
            const auto Init = UWorld::InitializationValues().CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
            World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Init);
            if (!Test.TestNotNull(TEXT("Transient lane world"), World)) { return false; }
            GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
            // Flat ground under the three pieces: this drives the network's shape, not the level's surface.
            FBox Bounds(ForceInit);
            for (const int32 Lane : { Chain.From, Chain.To }) { for (const FVector& P : Network->Lanes[Lane].Points) { Bounds += P; } }
            for (const FVector& P : Network->Connectors[Chain.Connector].Points) { Bounds += P; }
            AActor* Ground = World->SpawnActor<AActor>();
            UBoxComponent* Box = NewObject<UBoxComponent>(Ground);
            Ground->SetRootComponent(Box);
            Box->SetBoxExtent(FVector(Bounds.GetExtent().X + 3000, Bounds.GetExtent().Y + 3000, 50));
            Box->SetCollisionProfileName(TEXT("BlockAll"));
            Box->SetWorldLocation(FVector(Bounds.GetCenter().X, Bounds.GetCenter().Y, -50));
            Box->RegisterComponent();
            auto* State = World->SpawnActor<AMarburgumGameState>();
            Routes = MarburgumCarLaneRoutes::Spawn(*World, *Network, TSet<int32>{ Chain.From, Chain.To }, [](const FVector&) { return 0.0; });
            if (!Test.TestEqual(FString::Printf(TEXT("%s: both lanes and the connector became routes"), Name),
                Routes.Lanes.Num() + Routes.Connectors.Num(), 3)) { return false; }
            const TArray<FVector>& Start = Network->Lanes[Chain.From].Points;
            const FVector Heading = (Start[1] - Start[0]).GetSafeNormal2D();
            FActorSpawnParameters Spawn;
            Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            // On the flat test ground, not at the surveyed height the file now carries.
            Car = World->SpawnActor<AMarburgumVehicle>(FVector(Start[0].X, Start[0].Y, 0.0) + Heading * 300.0 + FVector(0, 0, 65), Heading.Rotation(), Spawn);
            Car->ImportedTuningId = TEXT("vw_golf_ii");
            Car->TrafficRoute = Routes.Lanes[Chain.From];
            World->SetGameState(State);
            FMarburgumWeather Weather;
            Weather.bKnown = true;
            State->SetWeather(Weather);
            World->InitializeActorsForPlay(FURL());
            World->GetWorldSettings()->NotifyBeginPlay();
            World->GetWorldSettings()->NotifyMatchStarted();
            return Test.TestTrue(TEXT("Car entered play"), Car->HasActorBegunPlay());
        }

        void Close()
        {
            if (!World) { return; }
            World->EndPlay(EEndPlayReason::Quit);
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World);
            World = nullptr;
            Car = nullptr;
            Routes = FMarburgumLaneRoutes();
        }

        FAutomationTestBase& Test;
        TSharedRef<FNetwork> Network;
        const ETurn Turn;
        const TCHAR* Name;
        const bool bSignalled;
        bool bEnteredJunction = false;
        EMarburgumSignalAspect EnteredOn = EMarburgumSignalAspect::Red;
        double HeldSeconds = 0.0;
        FChain Chain;
        UWorld* World = nullptr;
        AMarburgumVehicle* Car = nullptr;
        FMarburgumLaneRoutes Routes;
        int32 Step = 0;
        uint64 LastFrame = MAX_uint64;
        bool bReached = false;
        double Progress = 0.0;
        double MaxOffset = 0.0;
    };
}

bool FMarburgumCarLanesTest::RunTest(const FString& Parameters)
{
    using namespace MarburgumII::CarLanes;
    FNetwork Network;
    FString Text;
    if (!MarburgumCarLanesTests::Load(*this, Network, &Text)) { return false; }
    // The ground file (ADR-104) is for this file and grounds nearly every point.
    {
        FString GroundJson, Error;
        TArray<TOptional<double>> Ground;
        const TArray<FVector> Survey = MarburgumCarLaneRoutes::SurveyPoints(Network);
        const FString GroundPath = FPaths::Combine(FPaths::ProjectContentDir(), MarburgumII::GroundFile::PathFor(LanesFile));
        if (TestTrue(TEXT("Read the lanes' ground file"), FFileHelper::LoadFileToString(GroundJson, *GroundPath))
            && TestTrue(*FString::Printf(TEXT("The ground file is for these lanes: %s"), *Error),
                MarburgumII::GroundFile::Parse(GroundJson, MarburgumII::GroundFile::Fingerprint(Text), Survey.Num(), Ground, Error)))
        {
            const int32 Grounded = Ground.FilterByPredicate([](const TOptional<double>& Z) { return Z.IsSet(); }).Num();
            int32 Failed = 0;
            for (const FLane& Lane : Network.Lanes) { Failed += Lane.bScreenFailed ? 1 : 0; }
            AddInfo(FString::Printf(TEXT("ground: %d of %d points; screen: %d of %d lanes failed"), Grounded, Survey.Num(), Failed, Network.Lanes.Num()));
            TestTrue(TEXT("At least 99 %% of lane points are on the level"), Grounded >= Survey.Num() * 99 / 100);
            TestTrue(TEXT("Most lanes pass the in-level screen"), Failed < Network.Lanes.Num() / 4);
        }
    }
    const TArray<FString> Problems = MarburgumII::CarLanes::Problems(Network);
    for (int32 I = 0; I < FMath::Min(Problems.Num(), 10); ++I) { AddError(Problems[I]); }
    TestEqual(TEXT("The network is consistent"), Problems.Num(), 0);
    int32 Spawnable = 0, Comfortable = 0, Stops = 0;
    double LengthM = 0.0;
    FBox Bounds(ForceInit);
    for (const FLane& Lane : Network.Lanes)
    {
        Spawnable += IsSpawnable(Lane) ? 1 : 0;
        LengthM += Lane.LengthM;
        for (const FVector& P : Lane.Points) { Bounds += P; }
    }
    for (const FConnector& C : Network.Connectors) { Comfortable += IsComfortable(C) ? 1 : 0; }
    for (const FSignal& S : Network.Signals) { Stops += S.Stops.Num(); }
    AddInfo(FString::Printf(TEXT("%d lanes (%.1f km), %d spawnable; %d connectors, %d comfortable; %d signals stopping %d lanes; bounds X %.0f..%.0f m, Y %.0f..%.0f m"),
        Network.Lanes.Num(), LengthM / 1000.0, Spawnable, Network.Connectors.Num(), Comfortable, Network.Signals.Num(), Stops,
        Bounds.Min.X / 100, Bounds.Max.X / 100, Bounds.Min.Y / 100, Bounds.Max.Y / 100));
    TestTrue(TEXT("A city's worth of lanes"), Network.Lanes.Num() > 1000 && LengthM > 50000.0);
    TestTrue(TEXT("Most lanes can carry traffic"), Spawnable > Network.Lanes.Num() / 2);
    TestTrue(TEXT("Most connectors are comfortable"), Comfortable > Network.Connectors.Num() * 3 / 4);
    // Plan (x east, y south) to Unreal (X north, Y east): inside the 1,280 m square. Roads are clipped by their centre
    // line, so a lane offset beside it may reach half a carriageway past the edge.
    constexpr double Edge = 128000.0 + 500.0;
    TestTrue(TEXT("Inside the map's square"), Bounds.Min.X >= -Edge && Bounds.Max.X <= Edge && Bounds.Min.Y >= -Edge && Bounds.Max.Y <= Edge);
    TestEqual(TEXT("Plan east is Unreal +Y"), FromPlan(10.0, 0.0), FVector(0.0, 1000.0, 0.0));
    TestEqual(TEXT("Plan south is Unreal -X"), FromPlan(0.0, 10.0), FVector(-1000.0, 0.0, 0.0));
    FNetwork Bad;
    FString Error;
    TestFalse(TEXT("Another file is refused"), Parse(TEXT("{\"format\":\"marburgumii.street_lights\",\"version\":1}"), Bad, Error));
    return true;
}

bool FMarburgumCarLaneDriveTest::RunTest(const FString& Parameters)
{
    using namespace MarburgumII::CarLanes;
    TSharedRef<FNetwork> Network = MakeShared<FNetwork>();
    if (!MarburgumCarLanesTests::Load(*this, *Network)) { return false; }
    ADD_LATENT_AUTOMATION_COMMAND(MarburgumCarLanesTests::FDriveChain(*this, Network, ETurn::Right, TEXT("Right turn")));
    ADD_LATENT_AUTOMATION_COMMAND(MarburgumCarLanesTests::FDriveChain(*this, Network, ETurn::Straight, TEXT("Straight on")));
    ADD_LATENT_AUTOMATION_COMMAND(MarburgumCarLanesTests::FDriveChain(*this, Network, ETurn::Left, TEXT("Left turn")));
    ADD_LATENT_AUTOMATION_COMMAND(MarburgumCarLanesTests::FDriveChain(*this, Network, ETurn::Straight, TEXT("Signalled junction"), true));
    return true;
}
#endif
