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
#include "MarburgumTrafficSignal.h"
#include "MarburgumTrafficSignalContract.h"
#include "MarburgumVehicle.h"

// ADR-098: Marburgum II's own signal cycle and the stop/go latch (traffic audit A-01, A-03).

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarburgumTrafficSignalCycleTest, "Marburgum.Vehicles.TrafficSignalCycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarburgumTrafficSignalDilemmaTest, "Marburgum.Vehicles.TrafficSignalDilemma",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarburgumTrafficSignalBindingsTest, "Marburgum.Vehicles.TrafficSignalBindings",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace MarburgumTrafficSignalTests
{
    namespace Signal = MarburgumII::TrafficSignal;
    using A = EMarburgumSignalAspect;
    using Axis = EMarburgumSignalAxis;
    using C = EMarburgumSignalCommit;
    using S = AMarburgumTrafficSignal;
}

bool FMarburgumTrafficSignalCycleTest::RunTest(const FString& Parameters)
{
    using namespace MarburgumTrafficSignalTests;
    TestEqual(TEXT("Cycle is two groups of green, amber and all-red"), S::CycleSeconds,
        2.0 * (Signal::GreenSeconds + Signal::AmberSeconds + Signal::AllRedSeconds));
    TestTrue(TEXT("Not GTA III's 16.384 s clock"), !FMath::IsNearlyEqual(S::CycleSeconds, 16.384, 1e-3));

    // Every junction: conflicting groups never both admit cars, each gets its green and amber, and a group's
    // green never starts sooner than the all-red time after the other group's amber ends.
    constexpr double Dt = 0.01;
    const int32 Samples = FMath::RoundToInt32(S::CycleSeconds / Dt);
    int32 Conflicts = 0, BadShares = 0, ShortAllRed = 0;
    for (int32 Junction = 0; Junction <= 1000; Junction += (Junction < 200 ? 1 : 37))
    {
        int32 Green[2] = {}, Amber[2] = {};
        double LastNonRed[2] = { -1e9, -1e9 };
        double MinAllRed = TNumericLimits<double>::Max();
        A Previous[2] = { S::AspectFor(Junction, Axis::EastWest, -Dt), S::AspectFor(Junction, Axis::NorthSouth, -Dt) };
        // Two cycles, so the all-red gap is measured across the wrap as well.
        for (int32 I = 0; I < 2 * Samples; ++I)
        {
            const double T = I * Dt + Dt * 0.5;
            const A Aspects[2] = { S::AspectFor(Junction, Axis::EastWest, T), S::AspectFor(Junction, Axis::NorthSouth, T) };
            Conflicts += Aspects[0] != A::Red && Aspects[1] != A::Red;
            for (int32 G = 0; G < 2; ++G)
            {
                if (I < Samples)
                {
                    Green[G] += Aspects[G] == A::Green;
                    Amber[G] += Aspects[G] == A::Amber;
                }
                if (Aspects[G] == A::Green && Previous[G] == A::Red && LastNonRed[1 - G] > -1e8)
                {
                    MinAllRed = FMath::Min(MinAllRed, T - LastNonRed[1 - G]);
                }
                Previous[G] = Aspects[G];
            }
            for (int32 G = 0; G < 2; ++G) { if (Aspects[G] != A::Red) { LastNonRed[G] = T; } }
        }
        for (int32 G = 0; G < 2; ++G)
        {
            BadShares += FMath::Abs(Green[G] * Dt - Signal::GreenSeconds) > 2 * Dt || FMath::Abs(Amber[G] * Dt - Signal::AmberSeconds) > 2 * Dt;
        }
        ShortAllRed += MinAllRed < Signal::AllRedSeconds - 2 * Dt;
    }
    TestEqual(TEXT("Conflicting groups never both show green or amber"), Conflicts, 0);
    TestEqual(TEXT("Each group gets its full green and amber every cycle"), BadShares, 0);
    TestEqual(TEXT("All-red separates the groups"), ShortAllRed, 0);

    // Amber is long enough for every driver profile at its cruise speed in every modelled weather.
    using namespace MarburgumII::TrafficDriving;
    struct FCase { const TCHAR* Name; double Wet, Snow, Fog; };
    const FCase Weathers[] = { {TEXT("dry"), 0, 0, 0}, {TEXT("wet"), 1, 0, 0}, {TEXT("snow"), 0, 0.10, 0},
        {TEXT("fog"), 0, 0, 1}, {TEXT("everything"), 1, 0.10, 1} };
    double Worst = 0.0;
    for (const FProfile& Profile : Profiles)
    {
        for (const FCase& Weather : Weathers)
        {
            const FWeatherScale Scale = WeatherScale(Weather.Wet, Weather.Snow, Weather.Fog);
            const double Need = Signal::RequiredAmberSeconds(Profile.CruiseSpeed * Scale.Speed,
                Profile.ComfortableBrake * Scale.Brake, Profile.ReactionSeconds);
            Worst = FMath::Max(Worst, Need);
            TestTrue(*FString::Printf(TEXT("Amber %.1f s covers a %.1f m/s profile in %s (needs %.2f s)"), Signal::AmberSeconds,
                Profile.CruiseSpeed, Weather.Name, Need), Signal::AmberSeconds >= Need);
        }
    }
    AddInfo(FString::Printf(TEXT("Longest amber any profile needs: %.2f s of %.1f s"), Worst, Signal::AmberSeconds));

    // The latch.
    const auto Decide = [](A Aspect, C Commit, double Gap) { return S::Decide(Aspect, Commit, Gap, 12.0, 2.8, 0.45); };
    TestTrue(TEXT("Green holds no decision"), Decide(A::Green, C::Stop, 5).Commit == C::None && !Decide(A::Green, C::Stop, 5).bStop);
    TestTrue(TEXT("Amber with room to stop decides Stop"), Decide(A::Amber, C::None, 40).Commit == C::Stop && Decide(A::Amber, C::None, 40).bStop);
    TestTrue(TEXT("Amber without room to stop decides Go"), Decide(A::Amber, C::None, 15).Commit == C::Go && !Decide(A::Amber, C::None, 15).bStop);
    TestTrue(TEXT("Go is not undone by red"), Decide(A::Red, C::Go, 3).Commit == C::Go && !Decide(A::Red, C::Go, 3).bStop);
    TestTrue(TEXT("Stop holds a bumper slightly over the line"), Decide(A::Red, C::Stop, -1.0).bStop);
    TestTrue(TEXT("Stop deep in the box clears it instead"), !Decide(A::Red, C::Stop, -2.0).bStop && Decide(A::Red, C::Stop, -2.0).Commit == C::Go);
    TestTrue(TEXT("Arriving at red stops"), Decide(A::Red, C::None, 30).bStop);
    TestTrue(TEXT("Already past the line at amber goes"), !Decide(A::Amber, C::None, -0.1).bStop);
    TestTrue(TEXT("Amber stop matches the comfortable-stop rule"), S::ShouldStop(A::Amber, 16, 8, 4, .5) && !S::ShouldStop(A::Amber, 6, 8, 4, .5));
    return true;
}

namespace MarburgumTrafficSignalTests
{
    /** Twelve Golfs on parallel lanes under one light; amber catches each at a different distance and speed. */
    class FDriveSignalDilemma final : public IAutomationLatentCommand
    {
    public:
        explicit FDriveSignalDilemma(FAutomationTestBase& InTest) : Test(InTest) {}
        ~FDriveSignalDilemma() override { Close(); }
        bool Update() override;

    private:
        static constexpr int32 SpeedCount = 3;
        static constexpr int32 Offsets = 4;
        static constexpr int32 Count = SpeedCount * Offsets;
        static constexpr double SpeedLimits[SpeedCount] = { 5.0, 8.0, 12.0 };
        static constexpr double GapsAtAmber[Offsets] = { 5.0, 12.0, 20.0, 35.0 };
        static constexpr int32 JunctionId = 8; // East-west amber 7.9 s after world start.
        static constexpr double BoxLength = 1000.0; // A crossing's width past the line, cm.
        static constexpr int32 Window = 15; // Frames over which deceleration is measured (0.25 s).

        struct FCar
        {
            AMarburgumVehicle* Vehicle = nullptr;
            AMarburgumTrafficRoute* Route = nullptr;
            double GapAtAmber = TNumericLimits<double>::Max();
            double SpeedAtAmber = 0.0;
            double Entry = -1.0;
            double PeakDecel = 0.0;
            double PeakDecelSpeed = 0.0;
            double PeakDecelGap = 0.0;
            double FinalGap = 0.0;
            double FinalSpeed = 0.0;
            TArray<double> History;
        };

        bool Setup();
        void Close();
        void Report();
        FAutomationTestBase& Test;
        UWorld* World = nullptr;
        AMarburgumTrafficSignal* Light = nullptr;
        FCar Cars[Count];
        bool bWet = false;
        int32 Step = 0;
        double AmberAt = -1.0;
        double RedAt = -1.0;
        uint64 LastFrame = MAX_uint64;
    };

    void FDriveSignalDilemma::Close()
    {
        if (!World) { return; }
        World->EndPlay(EEndPlayReason::Quit);
        World->DestroyWorld(false);
        GEngine->DestroyWorldContext(World);
        World = nullptr;
        Light = nullptr;
        for (FCar& Car : Cars) { Car = FCar(); }
    }

    bool FDriveSignalDilemma::Setup()
    {
        const auto Init = UWorld::InitializationValues().CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
        World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Init);
        if (!Test.TestNotNull(TEXT("Transient dilemma world"), World)) { return false; }
        GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
        constexpr double LaneSpacing = 800.0;
        constexpr double RouteLength = 30000.0;
        {
            AActor* Ground = World->SpawnActor<AActor>();
            UBoxComponent* Box = NewObject<UBoxComponent>(Ground);
            Ground->SetRootComponent(Box);
            Box->SetBoxExtent(FVector(RouteLength * 0.5 + 2000.0, Count * LaneSpacing * 0.5 + 2000.0, 50.0));
            Box->SetCollisionProfileName(TEXT("BlockAll"));
            Box->SetWorldLocation(FVector(RouteLength * 0.5, (Count - 1) * LaneSpacing * 0.5, -50.0));
            Box->RegisterComponent();
        }
        auto* State = World->SpawnActor<AMarburgumGameState>();
        Light = World->SpawnActor<AMarburgumTrafficSignal>();
        Light->JunctionId = JunctionId;
        const double Amber = S::OffsetFor(JunctionId) <= Signal::GreenSeconds ? Signal::GreenSeconds - S::OffsetFor(JunctionId) : -1.0;
        if (!Test.TestTrue(TEXT("The light turns amber after the cars are at speed"), Amber > 6.0)) { return false; }
        FActorSpawnParameters Spawn;
        Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        for (int32 I = 0; I < Count; ++I)
        {
            FCar& Car = Cars[I];
            const double Limit = SpeedLimits[I / Offsets];
            const double Y = I * LaneSpacing;
            Car.Route = World->SpawnActor<AMarburgumTrafficRoute>();
            Car.Route->Lane->SetSplinePoints({ FVector(0, Y, 0), FVector(RouteLength, Y, 0) }, ESplineCoordinateSpace::World);
            Car.Route->SpeedLimit = Limit;
            Car.Route->Signal = Light;
            Car.Route->SignalAxis = Axis::EastWest;
            // Roughly where the car is at amber (0.3 g launch to the limit, then cruise), plus the wanted gap.
            const double Cruise = Limit * (bWet ? 0.82 : 1.0);
            const double Reached = Cruise * (Amber - Cruise / (2.0 * 3.0));
            Car.Route->StopLineDistance = (Reached + 2.2 + GapsAtAmber[I % Offsets]) * 100.0;
            Car.Vehicle = World->SpawnActor<AMarburgumVehicle>(FVector(0, Y, 65), FRotator::ZeroRotator, Spawn);
            Car.Vehicle->ImportedTuningId = TEXT("vw_golf_ii");
            Car.Vehicle->TrafficRoute = Car.Route;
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
        for (const FCar& Car : Cars)
        {
            if (!Test.TestTrue(TEXT("Every car entered play"), Car.Vehicle->HasActorBegunPlay())) { return false; }
        }
        return true;
    }

    void FDriveSignalDilemma::Report()
    {
        const TCHAR* Weather = bWet ? TEXT("wet") : TEXT("dry");
        using namespace MarburgumII::TrafficDriving;
        int32 Goes = 0, Stops = 0;
        for (int32 I = 0; I < Count; ++I)
        {
            const FCar& Car = Cars[I];
            const auto* Definition = Car.Vehicle->GetDefinition();
            const double Comfortable = FMath::Min(Profiles[0].ComfortableBrake, Definition->BrakeForce / FMath::Max(1.0, Definition->Mass) * 0.65)
                * WeatherScale(bWet ? 1.0 : 0.0, 0.0, 0.0).Brake;
            const bool bWent = Car.Entry >= 0.0 && Car.FinalGap < -BoxLength;
            const bool bStopped = Car.FinalGap >= -Signal::OverrunToleranceM * 100.0 && FMath::Abs(Car.FinalSpeed) < 0.25;
            Goes += bWent && Car.GapAtAmber > 0.0;
            Stops += bStopped;
            Test.AddInfo(FString::Printf(TEXT("%s car %d: limit %.0f m/s; at amber %.2f m from the line at %.2f m/s; entry %.2f s (red %.2f s); final gap %.2f m at %.2f m/s; peak braking %.2f m/s2 at %.2f m/s, %.2f m from the line (comfortable %.2f); impacts %d"),
                Weather, I, SpeedLimits[I / Offsets], Car.GapAtAmber / 100.0, Car.SpeedAtAmber, Car.Entry, RedAt,
                Car.FinalGap / 100.0, Car.FinalSpeed, Car.PeakDecel, Car.PeakDecelSpeed, Car.PeakDecelGap / 100.0, Comfortable, Car.Vehicle->GetImpactCount()));
            const FString Which = FString::Printf(TEXT(" (%s car %d)"), Weather, I);
            Test.TestTrue(TEXT("No front bumper enters more than 0.5 s after red") + Which, Car.Entry < 0.0 || Car.Entry <= RedAt + 0.5);
            Test.TestTrue(TEXT("Each car either stops at the line or clears the crossing") + Which, bWent || bStopped);
            Test.TestTrue(TEXT("A car that stops brakes no harder than 1.5x comfortable") + Which, !bStopped || Car.PeakDecel <= 1.5 * Comfortable);
            Test.TestEqual(TEXT("No impacts") + Which, Car.Vehicle->GetImpactCount(), 0);
        }
        Test.TestTrue(FString::Printf(TEXT("Both decisions were exercised %s (go %d, stop %d)"), Weather, Goes, Stops), Goes > 0 && Stops > 0);
    }

    bool FDriveSignalDilemma::Update()
    {
        // Step once per engine frame so Chaos publishes fresh body transforms.
        if (LastFrame == GFrameCounter) { return false; }
        LastFrame = GFrameCounter;
        if (!World && !Setup()) { return true; }
        World->Tick(LEVELTICK_All, 1.f / 60.f);
        const double Time = World->GetTimeSeconds();
        const A Aspect = Light->AspectAt(Axis::EastWest, Time);
        if (Aspect == A::Amber && AmberAt < 0.0) { AmberAt = Time; }
        if (Aspect == A::Red && AmberAt >= 0.0 && RedAt < 0.0) { RedAt = Time; }
        for (FCar& Car : Cars)
        {
            const double Station = Car.Route->Lane->GetDistanceAlongSplineAtLocation(Car.Vehicle->GetActorLocation(), ESplineCoordinateSpace::World);
            const double Gap = Car.Route->StopLineDistance - Station - Car.Vehicle->GetDefinition()->BodyLength * 50.0;
            const double Speed = Car.Vehicle->GetForwardSpeed();
            if (AmberAt == Time) { Car.GapAtAmber = Gap; Car.SpeedAtAmber = Speed; }
            if (Gap < 0.0 && Car.Entry < 0.0) { Car.Entry = Time; }
            Car.History.Add(Speed);
            if (AmberAt >= 0.0 && Car.History.Num() > Window)
            {
                const double Decel = (Car.History[Car.History.Num() - 1 - Window] - Speed) * 60.0 / Window;
                if (Decel > Car.PeakDecel) { Car.PeakDecel = Decel; Car.PeakDecelSpeed = Speed; Car.PeakDecelGap = Gap; }
            }
            Car.FinalGap = Gap;
            Car.FinalSpeed = Speed;
        }
        if (++Step < 2400 && (RedAt < 0.0 || Time < RedAt + 8.0)) { return false; }
        Test.TestTrue(TEXT("The light went amber and red during the run"), AmberAt >= 0.0 && RedAt > AmberAt);
        Report();
        Close();
        if (bWet) { return true; }
        bWet = true;
        Step = 0;
        AmberAt = RedAt = -1.0;
        return false;
    }
}

// ADR-099: signal authoring checks (audit A-16, and the A-04 rule that crossing routes on one light need different axes).
bool FMarburgumTrafficSignalBindingsTest::RunTest(const FString& Parameters)
{
    using namespace MarburgumTrafficSignalTests;
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Transient bindings world"), World)) { return false; }
    FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
    Context.SetCurrentWorld(World);
    const auto MakeRoute = [World](FVector2D From, FVector2D To, AMarburgumTrafficSignal* Light, Axis Group, double StopLine)
    {
        auto* Route = World->SpawnActor<AMarburgumTrafficRoute>();
        Route->Lane->SetSplinePoints({ FVector(From, 0), FVector(To, 0) }, ESplineCoordinateSpace::World);
        Route->Signal = Light;
        Route->SignalAxis = Group;
        Route->StopLineDistance = StopLine;
        return Route;
    };
    const auto Has = [](const TArray<FString>& Problems, const TCHAR* Needle)
    {
        return Problems.ContainsByPredicate([Needle](const FString& Problem) { return Problem.Contains(Needle); });
    };

    // A sound four-way junction at the origin: both east-west approaches on one axis, north-south on the other.
    auto* Junction = World->SpawnActor<AMarburgumTrafficSignal>();
    Junction->JunctionId = 101;
    MakeRoute({ -5000, -175 }, { 5000, -175 }, Junction, Axis::EastWest, 4000);
    MakeRoute({ 5000, 175 }, { -5000, 175 }, Junction, Axis::EastWest, 4000);
    auto* North = MakeRoute({ 175, -5000 }, { 175, 5000 }, Junction, Axis::NorthSouth, 4000);
    MakeRoute({ -175, 5000 }, { -175, -5000 }, Junction, Axis::NorthSouth, 4000);
    const TArray<FString> Sound = Junction->BindingProblems();
    for (const FString& Problem : Sound) { AddInfo(Problem); }
    TestEqual(TEXT("A sound junction has no problems"), Sound.Num(), 0);

    // A crossing route put on the same axis would share the east-west green.
    North->SignalAxis = Axis::EastWest;
    const TArray<FString> SameAxis = Junction->BindingProblems();
    TestTrue(TEXT("Crossing routes on one axis are rejected"), Has(SameAxis, TEXT("both would get green together")));
    TestTrue(TEXT("The crossing route itself reports it"), Has(North->SignalProblems(), TEXT("both would get green together")));
    North->SignalAxis = Axis::NorthSouth;

    // A stop line outside the lane is silently ignored by cars.
    North->StopLineDistance = 20000;
    TestTrue(TEXT("A stop line outside the lane is rejected"), Has(North->SignalProblems(), TEXT("outside the lane")));
    North->StopLineDistance = 4000;

    // Two lights with one JunctionId change together.
    auto* Twin = World->SpawnActor<AMarburgumTrafficSignal>();
    Twin->JunctionId = 101;
    MakeRoute({ 20000, -5000 }, { 20000, 5000 }, Twin, Axis::NorthSouth, 4000);
    TestTrue(TEXT("A shared JunctionId is rejected"), Has(Twin->BindingProblems(), TEXT("shares JunctionId 101")));
    Twin->JunctionId = 102;
    TestEqual(TEXT("A unique JunctionId clears it"), Twin->BindingProblems().Num(), 0);

    // A stop line with no signal, and a signal nobody uses.
    auto* Unsignalled = MakeRoute({ 40000, -5000 }, { 40000, 5000 }, nullptr, Axis::EastWest, 4000);
    TestTrue(TEXT("A stop line without a signal is reported"), Has(Unsignalled->SignalProblems(), TEXT("no signal")));
    auto* Unused = World->SpawnActor<AMarburgumTrafficSignal>();
    Unused->JunctionId = 103;
    TestTrue(TEXT("An unused signal is reported"), Has(Unused->BindingProblems(), TEXT("not used by any traffic route")));

    // Lanes that only meet end to end at a seam do not cross.
    auto* Before = MakeRoute({ 60000, 0 }, { 65000, 0 }, Unused, Axis::EastWest, 4000);
    auto* After = MakeRoute({ 65000, 0 }, { 65000, 5000 }, Unused, Axis::EastWest, 100);
    TestFalse(TEXT("A lane joined end to end is not a crossing"), AMarburgumTrafficRoute::CrossesInJunction(*Before, *After));
    TestEqual(TEXT("A signal used by sound routes is clean"), Unused->BindingProblems().Num(), 0);

    World->DestroyWorld(false);
    GEngine->DestroyWorldContext(World);
    return true;
}

bool FMarburgumTrafficSignalDilemmaTest::RunTest(const FString& Parameters)
{
    ADD_LATENT_AUTOMATION_COMMAND(MarburgumTrafficSignalTests::FDriveSignalDilemma(*this));
    return true;
}
#endif
