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
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarburgumCarLaneJunctionTest, "Marburgum.Vehicles.CarLaneJunction",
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

    /** A real junction without a light, with cars able to come from at least three sides and cross one another. */
    struct FJunction
    {
        int64 Node = 0;
        TArray<int32> In;
        TArray<int32> Out;
    };

    FJunction FindJunction(const FNetwork& Network)
    {
        TSet<int32> Stopped;
        for (const FSignal& S : Network.Signals) { for (const FStop& Stop : S.Stops) { Stopped.Add(Stop.Lane); } }
        TMap<int64, FJunction> ByNode;
        for (const FConnector& C : Network.Connectors)
        {
            const FLane& From = Network.Lanes[C.From];
            const FLane& To = Network.Lanes[C.To];
            if (!IsComfortable(C) || Stopped.Contains(C.From) || !IsSpawnable(From) || !IsSpawnable(To) || From.LengthM < 45.0 || To.LengthM < 30.0) { continue; }
            FJunction& J = ByNode.FindOrAdd(C.Node);
            J.Node = C.Node;
            J.In.AddUnique(C.From);
            J.Out.AddUnique(C.To);
        }
        for (const auto& Pair : ByNode)
        {
            const FJunction& J = Pair.Value;
            if (J.In.Num() < 3) { continue; }
            int32 Yields = 0;
            for (const FConnector& C : Network.Connectors)
            {
                if (C.Node == J.Node && J.In.Contains(C.From) && J.Out.Contains(C.To)) { Yields += C.YieldsTo.Num(); }
            }
            if (Yields >= 2) { return J; }
        }
        return {};
    }

    /** Cars from every side of the junction at once: no two in conflicting connectors together, nobody hit, everybody through. */
    class FDriveJunction final : public IAutomationLatentCommand
    {
    public:
        FDriveJunction(FAutomationTestBase& InTest, TSharedRef<FNetwork> InNetwork) : Test(InTest), Network(InNetwork) {}
        ~FDriveJunction() override { Close(); }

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
            // Who is in which connector now.
            TMap<int32, int32> InConnector;
            for (int32 I = 0; I < Cars.Num(); ++I)
            {
                // Waiting at its line: still, on its first lane, within 10 m of the junction.
                if (const int32* OnLane = Routes.Lanes.FindKey(Cars[I]->TrafficRoute.Get()); OnLane && Junction.In.Contains(*OnLane)
                    && FMath::Abs(Cars[I]->GetForwardSpeed()) < 0.3f && Step > 60)
                {
                    const USplineComponent* L = Cars[I]->TrafficRoute->Lane;
                    if (L->GetSplineLength() - L->GetDistanceAlongSplineAtLocation(Cars[I]->GetActorLocation(), ESplineCoordinateSpace::World) < 1000.0) { HeldSeconds += 1.0 / 60.0; }
                }
                for (const auto& Pair : Routes.Connectors)
                {
                    if (Cars[I]->TrafficRoute == Pair.Value) { InConnector.Add(I, Pair.Key); Used.Add(Pair.Key); }
                }
                if (Routes.Lanes.FindKey(Cars[I]->TrafficRoute.Get()) && Junction.Out.Contains(*Routes.Lanes.FindKey(Cars[I]->TrafficRoute.Get())))
                {
                    Through.Add(I);
                }
            }
            for (const auto& A : InConnector)
            {
                for (const auto& B : InConnector)
                {
                    if (A.Key < B.Key && Network->Connectors[A.Value].Conflicts.Contains(B.Value))
                    {
                        ++Overlaps;
                        if (Overlaps == 1)
                        {
                            Test.AddInfo(FString::Printf(TEXT("cars %d and %d together in conflicting connectors %d and %d at %.1f s"),
                                A.Key, B.Key, A.Value, B.Value, Step / 60.0));
                        }
                    }
                }
            }
            if (++Step < MaxSteps && Through.Num() < Cars.Num()) { return false; }
            int32 Impacts = 0;
            for (const AMarburgumVehicle* Car : Cars) { Impacts += Car->GetImpactCount(); }
            int32 ConflictingUsed = 0;
            for (const int32 A : Used) { for (const int32 B : Used) { ConflictingUsed += (A < B && Network->Connectors[A].Conflicts.Contains(B)) ? 1 : 0; } }
            Test.AddInfo(FString::Printf(TEXT("Junction %lld: %d cars from %d lanes, %d through in %.1f s, connectors used %d (%d conflicting pairs), waited %.1f car-seconds at the line, conflicting overlaps %d frames, impacts %d"),
                Junction.Node, Cars.Num(), Junction.In.Num(), Through.Num(), Step / 60.0, Used.Num(), ConflictingUsed, HeldSeconds, Overlaps, Impacts));
            Test.TestEqual(TEXT("Every car went through the junction"), Through.Num(), Cars.Num());
            Test.TestEqual(TEXT("No two cars were in conflicting connectors at once"), Overlaps, 0);
            Test.TestEqual(TEXT("No impacts at the junction"), Impacts, 0);
            Close();
            return true;
        }

    private:
        static constexpr int32 MaxSteps = 60 * 90;
        /** Every car starts this far before its line, so they arrive together. */
        static constexpr double StartBeforeLineCm = 3000.0;

        bool Setup()
        {
            Junction = FindJunction(*Network);
            if (!Test.TestTrue(TEXT("A real unsignalled junction with right of way to settle"), Junction.Node != 0)) { return false; }
            const auto Init = UWorld::InitializationValues().CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
            World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Init);
            if (!Test.TestNotNull(TEXT("Transient junction world"), World)) { return false; }
            GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
            TSet<int32> Lanes;
            FBox Bounds(ForceInit);
            for (const int32 L : Junction.In) { Lanes.Add(L); for (const FVector& P : Network->Lanes[L].Points) { Bounds += FVector(P.X, P.Y, 0); } }
            for (const int32 L : Junction.Out) { Lanes.Add(L); for (const FVector& P : Network->Lanes[L].Points) { Bounds += FVector(P.X, P.Y, 0); } }
            AActor* Ground = World->SpawnActor<AActor>();
            UBoxComponent* Box = NewObject<UBoxComponent>(Ground);
            Ground->SetRootComponent(Box);
            Box->SetBoxExtent(FVector(Bounds.GetExtent().X + 3000, Bounds.GetExtent().Y + 3000, 50));
            Box->SetCollisionProfileName(TEXT("BlockAll"));
            Box->SetWorldLocation(FVector(Bounds.GetCenter().X, Bounds.GetCenter().Y, -50));
            Box->RegisterComponent();
            auto* State = World->SpawnActor<AMarburgumGameState>();
            Routes = MarburgumCarLaneRoutes::Spawn(*World, *Network, Lanes, [](const FVector&) { return 0.0; });
            FActorSpawnParameters Spawn;
            Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            for (const int32 L : Junction.In)
            {
                const AMarburgumTrafficRoute* Route = Routes.Lanes[L];
                const double At = FMath::Max(100.0, Route->Lane->GetSplineLength() - StartBeforeLineCm);
                const FVector Where = Route->Lane->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::World);
                const FRotator Facing(0, Route->Lane->GetRotationAtDistanceAlongSpline(At, ESplineCoordinateSpace::World).Yaw, 0);
                auto* Car = World->SpawnActor<AMarburgumVehicle>(Where + FVector(0, 0, 65), Facing, Spawn);
                Car->ImportedTuningId = TEXT("vw_golf_ii");
                Car->VehicleId = FName(*FString::Printf(TEXT("junction_car_%d"), L));
                Car->TrafficRoute = Routes.Lanes[L];
                Cars.Add(Car);
            }
            World->SetGameState(State);
            FMarburgumWeather Weather;
            Weather.bKnown = true;
            State->SetWeather(Weather);
            World->InitializeActorsForPlay(FURL());
            World->GetWorldSettings()->NotifyBeginPlay();
            World->GetWorldSettings()->NotifyMatchStarted();
            return true;
        }

        void Close()
        {
            if (!World) { return; }
            World->EndPlay(EEndPlayReason::Quit);
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World);
            World = nullptr;
            Cars.Reset();
            Routes = FMarburgumLaneRoutes();
        }

        FAutomationTestBase& Test;
        TSharedRef<FNetwork> Network;
        FJunction Junction;
        UWorld* World = nullptr;
        TArray<AMarburgumVehicle*> Cars;
        FMarburgumLaneRoutes Routes;
        TSet<int32> Used;
        TSet<int32> Through;
        int32 Overlaps = 0;
        double HeldSeconds = 0.0;
        int32 Step = 0;
        uint64 LastFrame = MAX_uint64;
    };

    /** Give-way pairs at junctions without a light: A gives way to B, their paths cross, all four lanes fit to drive. */
    TArray<TPair<int32, int32>> FindYieldPairs(const FNetwork& Network, int32 Count)
    {
        TSet<int32> Stopped;
        for (const FSignal& S : Network.Signals) { for (const FStop& Stop : S.Stops) { Stopped.Add(Stop.Lane); } }
        const auto Fit = [&](const FConnector& C)
        {
            return IsComfortable(C) && !Stopped.Contains(C.From) && IsSpawnable(Network.Lanes[C.From]) && IsSpawnable(Network.Lanes[C.To])
                && Network.Lanes[C.From].LengthM >= 45.0 && Network.Lanes[C.To].LengthM >= 30.0;
        };
        TArray<TPair<int32, int32>> Out;
        TSet<int64> Nodes;
        TSet<int32> Turns;
        for (const FConnector& A : Network.Connectors)
        {
            if (!Fit(A) || Nodes.Contains(A.Node)) { continue; }
            for (const int32 BId : A.YieldsTo)
            {
                const FConnector& B = Network.Connectors[BId];
                // One pair per junction, and a different turn for A each time where there is one.
                if (!Fit(B) || B.To == A.To || B.From == A.From || (Turns.Contains(static_cast<int32>(A.Turn)) && Turns.Num() < 3)) { continue; }
                Out.Add({ A.Id, B.Id });
                Nodes.Add(A.Node);
                Turns.Add(static_cast<int32>(A.Turn));
                break;
            }
            if (Out.Num() >= Count) { break; }
        }
        return Out;
    }

    /** A arrives with B and gives way: B goes first, they are never in the junction together, nobody is hit. */
    class FDriveYield final : public IAutomationLatentCommand
    {
    public:
        FDriveYield(FAutomationTestBase& InTest, TSharedRef<FNetwork> InNetwork, TPair<int32, int32> InPair)
            : Test(InTest), Network(InNetwork), Pair(InPair) {}
        ~FDriveYield() override { Close(); }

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
            const double Now = Step / 60.0;
            for (int32 I = 0; I < 2; ++I)
            {
                const int32 C = I == 0 ? Pair.Key : Pair.Value;
                const bool bIn = Cars[I]->TrafficRoute == Routes.Connectors.FindRef(C);
                if (bIn && Entered[I] < 0.0) { Entered[I] = Now; }
                if (!bIn && Entered[I] >= 0.0 && Left[I] < 0.0) { Left[I] = Now; }
            }
            Together |= Entered[0] >= 0.0 && Left[0] < 0.0 && Entered[1] >= 0.0 && Left[1] < 0.0;
            if (++Step < MaxSteps && (Left[0] < 0.0 || Left[1] < 0.0)) { return false; }
            const FConnector& A = Network->Connectors[Pair.Key];
            const FConnector& B = Network->Connectors[Pair.Value];
            const TCHAR* Turns[] = { TEXT("straight"), TEXT("left"), TEXT("right") };
            const int32 Impacts = Cars[0]->GetImpactCount() + Cars[1]->GetImpactCount();
            Test.AddInfo(FString::Printf(TEXT("Give way at node %lld: A %s (connector %d, %s) yields to B %s (connector %d, %s); B in %.1f-%.1f s, A in %.1f-%.1f s; together=%d; impacts %d"),
                A.Node, Turns[static_cast<int32>(A.Turn)], A.Id, *Network->Lanes[A.From].Highway, Turns[static_cast<int32>(B.Turn)], B.Id,
                *Network->Lanes[B.From].Highway, Entered[1], Left[1], Entered[0], Left[0], Together, Impacts));
            Test.TestTrue(TEXT("Both cars went through"), Left[0] >= 0.0 && Left[1] >= 0.0);
            Test.TestTrue(TEXT("The car with right of way went first"), Entered[1] >= 0.0 && (Entered[0] < 0.0 || Entered[1] < Entered[0]));
            Test.TestFalse(TEXT("They were never in the junction together"), Together);
            Test.TestEqual(TEXT("No impacts"), Impacts, 0);
            Close();
            return true;
        }

    private:
        static constexpr int32 MaxSteps = 60 * 60;
        static constexpr double StartBeforeLineCm = 3000.0;

        bool Setup()
        {
            const FConnector& A = Network->Connectors[Pair.Key];
            const FConnector& B = Network->Connectors[Pair.Value];
            const auto Init = UWorld::InitializationValues().CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
            World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Init);
            if (!Test.TestNotNull(TEXT("Transient give-way world"), World)) { return false; }
            GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
            const TSet<int32> Lanes{ A.From, A.To, B.From, B.To };
            FBox Bounds(ForceInit);
            for (const int32 L : Lanes) { for (const FVector& P : Network->Lanes[L].Points) { Bounds += FVector(P.X, P.Y, 0); } }
            AActor* Ground = World->SpawnActor<AActor>();
            UBoxComponent* Box = NewObject<UBoxComponent>(Ground);
            Ground->SetRootComponent(Box);
            Box->SetBoxExtent(FVector(Bounds.GetExtent().X + 3000, Bounds.GetExtent().Y + 3000, 50));
            Box->SetCollisionProfileName(TEXT("BlockAll"));
            Box->SetWorldLocation(FVector(Bounds.GetCenter().X, Bounds.GetCenter().Y, -50));
            Box->RegisterComponent();
            auto* State = World->SpawnActor<AMarburgumGameState>();
            Routes = MarburgumCarLaneRoutes::Spawn(*World, *Network, Lanes, [](const FVector&) { return 0.0; });
            if (!Test.TestTrue(TEXT("Both connectors became routes"), Routes.Connectors.Contains(A.Id) && Routes.Connectors.Contains(B.Id))) { return false; }
            // Each car may take only its own connector.
            Routes.Lanes[A.From]->Exits = { Routes.Connectors[A.Id] };
            Routes.Lanes[B.From]->Exits = { Routes.Connectors[B.Id] };
            FActorSpawnParameters Spawn;
            Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            for (const int32 L : { A.From, B.From })
            {
                const AMarburgumTrafficRoute* Route = Routes.Lanes[L];
                const double At = FMath::Max(100.0, Route->Lane->GetSplineLength() - StartBeforeLineCm);
                const FVector Where = Route->Lane->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::World);
                const FRotator Facing(0, Route->Lane->GetRotationAtDistanceAlongSpline(At, ESplineCoordinateSpace::World).Yaw, 0);
                auto* Car = World->SpawnActor<AMarburgumVehicle>(Where + FVector(0, 0, 65), Facing, Spawn);
                Car->ImportedTuningId = TEXT("vw_golf_ii");
                // Names that would win the tie, so a pass is the rule's doing, not the tiebreak's.
                Car->VehicleId = L == A.From ? FName(TEXT("a_gives_way")) : FName(TEXT("b_has_right_of_way"));
                Car->TrafficRoute = Routes.Lanes[L];
                Cars.Add(Car);
            }
            World->SetGameState(State);
            FMarburgumWeather Weather;
            Weather.bKnown = true;
            State->SetWeather(Weather);
            World->InitializeActorsForPlay(FURL());
            World->GetWorldSettings()->NotifyBeginPlay();
            World->GetWorldSettings()->NotifyMatchStarted();
            return true;
        }

        void Close()
        {
            if (!World) { return; }
            World->EndPlay(EEndPlayReason::Quit);
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World);
            World = nullptr;
            Cars.Reset();
            Routes = FMarburgumLaneRoutes();
        }

        FAutomationTestBase& Test;
        TSharedRef<FNetwork> Network;
        TPair<int32, int32> Pair;
        UWorld* World = nullptr;
        TArray<AMarburgumVehicle*> Cars;
        FMarburgumLaneRoutes Routes;
        double Entered[2] = { -1.0, -1.0 };
        double Left[2] = { -1.0, -1.0 };
        bool Together = false;
        int32 Step = 0;
        uint64 LastFrame = MAX_uint64;
    };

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
bool FMarburgumCarLaneJunctionTest::RunTest(const FString& Parameters)
{
    using namespace MarburgumII::CarLanes;
    TSharedRef<FNetwork> Network = MakeShared<FNetwork>();
    if (!MarburgumCarLanesTests::Load(*this, *Network)) { return false; }
    ADD_LATENT_AUTOMATION_COMMAND(MarburgumCarLanesTests::FDriveJunction(*this, Network));
    const TArray<TPair<int32, int32>> Pairs = MarburgumCarLanesTests::FindYieldPairs(*Network, 3);
    TestTrue(TEXT("Give-way pairs to drive"), Pairs.Num() >= 2);
    for (const TPair<int32, int32>& Pair : Pairs) { ADD_LATENT_AUTOMATION_COMMAND(MarburgumCarLanesTests::FDriveYield(*this, Network, Pair)); }
    return true;
}
#endif
