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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarburgumTrafficRoadTest, "Marburgum.Vehicles.TrafficRoad",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarburgumTrafficSignalRoadTest, "Marburgum.Vehicles.TrafficSignalRoad",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarburgumTrafficLinkedRoadTest, "Marburgum.Vehicles.TrafficLinkedRoad",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarburgumTrafficSignalCrossingTest, "Marburgum.Vehicles.TrafficSignalCrossing",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace
{
    struct FTrafficRun
    {
        double PeakStraightSpeed = 0;
        double PeakCornerSpeed = 0;
        double Furthest = 0;
        double MinObstacleGap = TNumericLimits<double>::Max();
        double StopSpeed = 0;
        int32 Impacts = 0;
        bool bReachedCorner = false;
        bool bClearedCorner = false;
    };

    class FDriveTrafficRoad final : public IAutomationLatentCommand
    {
    public:
        enum class EMode { Road, Signal, Linked, Crossing };
        explicit FDriveTrafficRoad(FAutomationTestBase& InTest, EMode InMode = EMode::Road)
            : Test(InTest), bSignal(InMode == EMode::Signal), bLinked(InMode == EMode::Linked), bCrossing(InMode == EMode::Crossing) {}
        ~FDriveTrafficRoad() override { Close(); }
        bool Update() override;

    private:
        bool Setup();
        void Close();
        FAutomationTestBase& Test;
        const bool bSignal;
        const bool bLinked;
        const bool bCrossing;
        bool UpdateCrossing();
        AMarburgumVehicle* CrossCar = nullptr;
        AMarburgumTrafficRoute* CrossRoute = nullptr;
        double EntryTime[2] = {-1, -1};
        double ClearTime[2] = {-1, -1};
        bool bOverlap = false;
        static constexpr double JunctionX = 1800;
        static constexpr double ConflictHalf = 175;
        AMarburgumTrafficRoute* PreferredExit = nullptr;
        double SeamSpeed = 0.0;
        double RedHold = 0.0;
        double MinRedGap = TNumericLimits<double>::Max();
        UWorld* World = nullptr;
        AMarburgumTrafficRoute* Route = nullptr;
        AMarburgumVehicle* Car = nullptr;
        FTrafficRun Dry, Wet;
        bool bWet = false;
        int32 Step = 0;
        uint64 LastFrame = MAX_uint64;
        static constexpr double ObstacleX = 10500;
        static constexpr double ObstacleY = 2700;
        static constexpr double ObstacleHalfX = 75;
    };

    void FDriveTrafficRoad::Close()
    {
        if (!World) { return; }
        World->EndPlay(EEndPlayReason::Quit);
        World->DestroyWorld(false);
        GEngine->DestroyWorldContext(World);
        World = nullptr;
        Route = nullptr;
        PreferredExit = nullptr;
        Car = nullptr;
        CrossCar = nullptr;
        CrossRoute = nullptr;
    }

    bool FDriveTrafficRoad::Setup()
    {
        const auto Init = UWorld::InitializationValues().CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
        World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Init);
        if (!Test.TestNotNull(TEXT("Transient traffic world"), World)) { return false; }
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
            return Box;
        };
        AddBox(FVector(6000, 0, -50), FVector(9000, 5000, 50));
        AddBox(FVector(ObstacleX, ObstacleY, 95), FVector(ObstacleHalfX, 165, 95));
        auto* State = World->SpawnActor<AMarburgumGameState>();
        Route = World->SpawnActor<AMarburgumTrafficRoute>();
        Route->SpeedLimit = 12.0;
        if (bSignal)
        {
            Route->Signal = World->SpawnActor<AMarburgumTrafficSignal>();
            Route->Signal->JunctionId = 70; // First north-south green is about 10.2 s after world start.
            Route->SignalAxis = EMarburgumSignalAxis::NorthSouth;
            Route->StopLineDistance = 1800.0;
            for (int32 Tick = 0; Tick < 164; ++Tick)
            {
                const double T = Tick * 0.1;
                Test.TestTrue(TEXT("Conflicting approaches cannot both admit cars"),
                    Route->Signal->AspectAt(EMarburgumSignalAxis::EastWest, T) == EMarburgumSignalAspect::Red ||
                    Route->Signal->AspectAt(EMarburgumSignalAxis::NorthSouth, T) == EMarburgumSignalAspect::Red);
            }
            Test.TestTrue(TEXT("Both axes have a common all-red phase"),
                Route->Signal->AspectAt(EMarburgumSignalAxis::EastWest, 1.0) == EMarburgumSignalAspect::Red &&
                Route->Signal->AspectAt(EMarburgumSignalAxis::NorthSouth, 1.0) == EMarburgumSignalAspect::Red);
            using S = AMarburgumTrafficSignal;
            using A = EMarburgumSignalAspect;
            Test.TestTrue(TEXT("Amber stops when there is enough room"), S::ShouldStop(A::Amber, 16, 8, 4, .5));
            Test.TestFalse(TEXT("Amber does not demand an impossible stop"), S::ShouldStop(A::Amber, 6, 8, 4, .5));
            Test.TestFalse(TEXT("Cleared front bumper does not react to red"), S::ShouldStop(A::Red, -.1, 8, 4, .5));
        }
        Route->Lane->SetSplinePoints({FVector(0,0,0), FVector(2900,0,0), FVector(4500,0,0),
            FVector(5600,400,0), FVector(6300,1600,0), FVector(7300,2500,0), FVector(8700,2700,0),
            FVector(10400,2700,0), FVector(12100,2700,0)}, ESplineCoordinateSpace::World);
        for (int32 Index = 0; Index < Route->Lane->GetNumberOfSplinePoints(); ++Index)
        {
            Route->Lane->SetSplinePointType(Index, ESplinePointType::CurveClamped, false);
        }
        Route->Lane->UpdateSpline();
        if (bLinked)
        {
            constexpr auto Space = ESplineCoordinateSpace::World;
            const auto MakeRoad = [this](const TArray<FVector>& Points)
            {
                auto* Road = World->SpawnActor<AMarburgumTrafficRoute>();
                Road->Lane->SetSplinePoints(Points, Space);
                for (int32 I = 0; I < Points.Num(); ++I)
                {
                    Road->Lane->SetSplinePointType(I, ESplinePointType::CurveClamped, false);
                }
                Road->Lane->UpdateSpline();
                return Road;
            };
            Route->Lane->SetSplinePoints({FVector(0,0,0), FVector(2900,0,0), FVector(4500,0,0)}, Space);
            PreferredExit = MakeRoad({FVector(4500,0,0), FVector(4950,35,0), FVector(5600,400,0), FVector(6300,1600,0),
                FVector(7300,2500,0), FVector(8700,2700,0), FVector(10400,2700,0), FVector(12100,2700,0)});
            auto* Fallback = MakeRoad({FVector(4500,0,0), FVector(8000,0,0)});
            auto* Reverse = MakeRoad({FVector(4500,0,0), FVector(1000,0,0)});
            auto* Gap = MakeRoad({FVector(4600,0,0), FVector(8000,0,0)});
            Fallback->bAmbientPreferred = false;
            FRandomStream Random(771);
            Route->Exits = {Reverse, Gap};
            Test.TestNull(TEXT("Invalid gap and reversed links form a dead end"), Route->ChooseExit(Random));
            Route->Exits.Add(Fallback);
            Test.TestTrue(TEXT("A connected ordinary exit is a fallback"), Route->ChooseExit(Random) == Fallback);
            Route->Exits.Add(PreferredExit);
            Test.TestTrue(TEXT("A valid ambient exit wins over an ordinary exit"), Route->ChooseExit(Random) == PreferredExit);
        }
        FActorSpawnParameters Spawn;
        Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        Car = World->SpawnActor<AMarburgumVehicle>(FVector(0, 0, 65), FRotator::ZeroRotator, Spawn);
        Car->ImportedTuningId = TEXT("vw_golf_ii");
        Car->TrafficRoute = Route;
        if (bCrossing)
        {
            constexpr auto Space = ESplineCoordinateSpace::World;
            Route->Lane->SetSplinePoints({FVector(0,0,0), FVector(6000,0,0)}, Space);
            CrossRoute = World->SpawnActor<AMarburgumTrafficRoute>();
            CrossRoute->Lane->SetSplinePoints({FVector(JunctionX,-1800,0), FVector(JunctionX,4200,0)}, Space);
            Route->Signal = World->SpawnActor<AMarburgumTrafficSignal>();
            CrossRoute->Signal = Route->Signal;
            Route->SignalAxis = EMarburgumSignalAxis::EastWest;
            CrossRoute->SignalAxis = EMarburgumSignalAxis::NorthSouth;
            Route->StopLineDistance = CrossRoute->StopLineDistance = 1500;
            Route->SpeedLimit = CrossRoute->SpeedLimit = 7.0;
            CrossCar = World->SpawnActor<AMarburgumVehicle>(FVector(JunctionX, -1800, 65), FRotator(0, 90, 0), Spawn);
            CrossCar->ImportedTuningId = TEXT("vw_golf_ii");
            CrossCar->TrafficRoute = CrossRoute;
        }
        World->SetGameState(State);
        FMarburgumWeather Weather;
        Weather.bKnown = true;
        Weather.Wetness = bWet ? 1.f : 0.f;
        Weather.Precipitation = bWet ? 0.8f : 0.f;
        State->SetWeather(Weather);
        World->InitializeActorsForPlay(FURL());
        World->GetWorldSettings()->NotifyBeginPlay();
        World->GetWorldSettings()->NotifyMatchStarted();
        return Test.TestTrue(TEXT("The real vehicle entered play"), Car->HasActorBegunPlay()) &&
            (!bCrossing || Test.TestTrue(TEXT("The crossing vehicle entered play"), CrossCar->HasActorBegunPlay()));
    }

    bool FDriveTrafficRoad::UpdateCrossing()
    {
        constexpr auto Space = ESplineCoordinateSpace::World;
        using Aspect = EMarburgumSignalAspect;
        const double Time = World->GetTimeSeconds();
        AMarburgumVehicle* Cars[] = {Car, CrossCar};
        AMarburgumTrafficRoute* Routes[] = {Route, CrossRoute};
        bool Occupied[2] = {};
        for (int32 I = 0; I < 2; ++I)
        {
            const auto* Vehicle = Cars[I];
            const auto* Approach = Routes[I];
            const double Station = Approach->Lane->GetDistanceAlongSplineAtLocation(Vehicle->GetActorLocation(), Space);
            const double HalfLength = Vehicle->GetDefinition()->BodyLength * 50;
            const double Front = Station + HalfLength;
            const double Rear = Station - HalfLength;
            const double Gap = Approach->StopLineDistance - Front;
            const auto Phase = Approach->Signal->AspectAt(Approach->SignalAxis, Time);
            // The red side is judged while its light is not green, not over a fixed clock window: a car with its
            // real power arrives later and would hold for less of the window (audit B-03).
            if (I == 1 && Phase != Aspect::Green && EntryTime[1] < 0)
            {
                MinRedGap = FMath::Min(MinRedGap, Gap);
                if (Gap < 230 && FMath::Abs(Vehicle->GetForwardSpeed()) < .25) { RedHold += 1.0 / 60.0; }
            }
            if (Gap < 0 && EntryTime[I] < 0)
            {
                EntryTime[I] = Time;
                Test.TestTrue(TEXT("Front bumper entered on green"), Phase == Aspect::Green);
            }
            Occupied[I] = Front > JunctionX - ConflictHalf && Rear < JunctionX + ConflictHalf;
            if (Rear >= JunctionX + ConflictHalf && ClearTime[I] < 0) { ClearTime[I] = Time; }
        }
        bOverlap |= Occupied[0] && Occupied[1];
        if (++Step < 1200 && ClearTime[1] < 0) { return false; }
        Test.AddInfo(FString::Printf(TEXT("Crossing %s: E/W entry/clear %.2f/%.2f s; N/S entry/clear %.2f/%.2f s; red gap %.2f m; hold %.2f s; overlap=%d; impacts=%d/%d"),
            bWet ? TEXT("wet") : TEXT("dry"), EntryTime[0], ClearTime[0], EntryTime[1], ClearTime[1], MinRedGap / 100, RedHold,
            bOverlap, Car->GetImpactCount(), CrossCar->GetImpactCount()));
        // 0.5 s proves a real stop at red. The hold length is set by the fixed cycle and the car's launch: with the
        // Golf II's real power (audit B-03, 0.32 g off the line) the wet run holds 0.93 s, against 1.25 s before.
        Test.TestTrue(TEXT("Red-side car stopped before the line"), MinRedGap > 0 && RedHold >= 0.5);
        Test.TestTrue(TEXT("Both cars fully cleared in signal order"), EntryTime[0] >= 0 && ClearTime[0] > EntryTime[0] &&
            EntryTime[1] > ClearTime[0] && ClearTime[1] > EntryTime[1]);
        Test.TestFalse(TEXT("Cars never occupied the conflict zone together"), bOverlap);
        Test.TestEqual(TEXT("No impacts on either car"), Car->GetImpactCount() + CrossCar->GetImpactCount(), 0);
        Close();
        if (bWet) { return true; }
        bWet = true;
        Step = 0;
        MinRedGap = TNumericLimits<double>::Max();
        RedHold = 0;
        EntryTime[0] = EntryTime[1] = ClearTime[0] = ClearTime[1] = -1;
        bOverlap = false;
        return false;
    }

    bool FDriveTrafficRoad::Update()
    {
        // Step once per engine frame so Chaos publishes fresh body transforms.
        if (LastFrame == GFrameCounter) { return false; }
        LastFrame = GFrameCounter;
        if (!World && !Setup()) { return true; }
        FTrafficRun& Metrics = bWet ? Wet : Dry;
        World->Tick(LEVELTICK_All, 1.f / 60.f);
        if (bCrossing) { return UpdateCrossing(); }
        const FVector Location = Car->GetActorLocation();
        const double Speed = Car->GetForwardSpeed();
        const double Distance = Route->Lane->GetDistanceAlongSplineAtLocation(Location, ESplineCoordinateSpace::World);
        if (bSignal)
        {
            const double Gap = Route->StopLineDistance - Distance - Car->GetDefinition()->BodyLength * 50;
            // Measure the initial red only; after the first green a later phase must not reset the evidence.
            if (Step < 600)
            {
                MinRedGap = FMath::Min(MinRedGap, Gap);
                if (Gap < 230 && FMath::Abs(Speed) < .25) { RedHold += 1.0 / 60.0; }
            }
            const bool bCrossed = Gap < -300.0 && Speed > 1.0;
            if (++Step < 1200 && !bCrossed) { return false; }
            Test.AddInfo(FString::Printf(TEXT("Signal %s: minimum red gap %.2f m; stopped %.2f s; crossed=%d; impacts=%d"),
                bWet ? TEXT("wet") : TEXT("dry"), MinRedGap / 100, RedHold, bCrossed, Car->GetImpactCount()));
            Test.TestTrue(TEXT("Stopped before the line while red"), MinRedGap > 0 && RedHold >= 1.0);
            Test.TestTrue(TEXT("Drove past the stop line after green"), bCrossed);
            Test.TestEqual(TEXT("No impacts on the signal fixture"), Car->GetImpactCount(), 0);
            Close();
            if (bWet) { return true; }
            bWet = true;
            Step = 0;
            RedHold = 0.0;
            MinRedGap = TNumericLimits<double>::Max();
            return false;
        }
        if (bLinked && Car->TrafficRoute == PreferredExit && SeamSpeed == 0.0) { SeamSpeed = Speed; }
        Metrics.Furthest = FMath::Max(Metrics.Furthest, Distance);
        if (Location.X < 4200) { Metrics.PeakStraightSpeed = FMath::Max(Metrics.PeakStraightSpeed, Speed); }
        if (Location.X > 5650 && Location.X < 6600)
        {
            Metrics.bReachedCorner = true;
            Metrics.PeakCornerSpeed = FMath::Max(Metrics.PeakCornerSpeed, Speed);
        }
        if (Location.X > 8500 && FMath::Abs(Location.Y - ObstacleY) < 280)
        {
            Metrics.bClearedCorner = true;
            const double FrontX = Location.X + Car->GetDefinition()->BodyLength * 50 * FMath::Abs(Car->GetActorForwardVector().X);
            Metrics.MinObstacleGap = FMath::Min(Metrics.MinObstacleGap, ObstacleX - ObstacleHalfX - FrontX);
        }
        if (++Step < 1800) { return false; }
        Metrics.StopSpeed = Speed;
        Metrics.Impacts = Car->GetImpactCount();
        Test.AddInfo(FString::Printf(TEXT("%s: peak=%.2f m/s turn=%.2f m/s final=%.2f m/s progress=%.1f m minimum_gap=%.2f m impacts=%d"),
            bWet ? TEXT("wet") : TEXT("dry"), Metrics.PeakStraightSpeed, Metrics.PeakCornerSpeed, Metrics.StopSpeed,
            Metrics.Furthest / 100, Metrics.bClearedCorner ? Metrics.MinObstacleGap / 100 : -1.0, Metrics.Impacts));
        if (bLinked)
        {
            Test.AddInfo(FString::Printf(TEXT("Linked %s: speed at handoff %.2f m/s; selected preferred=%d"),
                bWet ? TEXT("wet") : TEXT("dry"), SeamSpeed, Car->TrafficRoute == PreferredExit));
            Test.TestTrue(TEXT("Transferred to the preferred exit without stopping"), Car->TrafficRoute == PreferredExit && SeamSpeed > 2.0);
            SeamSpeed = 0.0;
        }
        Close();
        if (!bWet) { bWet = true; Step = 0; return false; }
        for (const FTrafficRun* Result : {&Dry, &Wet})
        {
            Test.TestTrue(TEXT("Car drove the straight and navigated the bend"), Result->PeakStraightSpeed > 5 && Result->bReachedCorner && Result->bClearedCorner);
            Test.TestTrue(TEXT("Car slowed for the bend"), Result->PeakCornerSpeed + 0.3 < Result->PeakStraightSpeed);
            Test.TestTrue(TEXT("Car stopped near, but clear of, the obstacle"), Result->MinObstacleGap > 100 && Result->MinObstacleGap < 550);
            Test.TestTrue(TEXT("Car yielded while the obstacle was present"), FMath::Abs(Result->StopSpeed) < 0.25);
            Test.TestEqual(TEXT("No impacts on the road fixture"), Result->Impacts, 0);
        }
        Test.TestTrue(TEXT("Wet weather lowers observed straight-line speed"), Wet.PeakStraightSpeed + 0.65 < Dry.PeakStraightSpeed);
        Test.TestTrue(TEXT("Wet weather lowers observed corner speed"), Wet.PeakCornerSpeed + 0.5 < Dry.PeakCornerSpeed);
        return true;
    }
}

bool FMarburgumTrafficRoadTest::RunTest(const FString& Parameters)
{
    ADD_LATENT_AUTOMATION_COMMAND(FDriveTrafficRoad(*this));
    return true;
}

bool FMarburgumTrafficSignalRoadTest::RunTest(const FString& Parameters)
{
    ADD_LATENT_AUTOMATION_COMMAND(FDriveTrafficRoad(*this, FDriveTrafficRoad::EMode::Signal));
    return true;
}

bool FMarburgumTrafficLinkedRoadTest::RunTest(const FString& Parameters)
{
    ADD_LATENT_AUTOMATION_COMMAND(FDriveTrafficRoad(*this, FDriveTrafficRoad::EMode::Linked));
    return true;
}

bool FMarburgumTrafficSignalCrossingTest::RunTest(const FString& Parameters)
{
    ADD_LATENT_AUTOMATION_COMMAND(FDriveTrafficRoad(*this, FDriveTrafficRoad::EMode::Crossing));
    return true;
}
#endif
