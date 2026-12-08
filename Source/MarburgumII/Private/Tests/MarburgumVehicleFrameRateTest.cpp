#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Components/BoxComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/WorldSettings.h"
#include "MarburgumCharacter.h"
#include "MarburgumGameState.h"
#include "MarburgumVehicle.h"

// A car covers the same road in the same game time whatever the server's frame rate
// (traffic audit 2026-12-07 B-01 / C-03 / E-01: a 15 Hz server ran cars at half speed).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarburgumVehicleFrameRateTest, "Marburgum.Vehicles.FrameRate",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace
{
    struct FFrameRateResult
    {
        double DistanceM = 0.0;
        double SimSeconds = 0.0;
        double MeanFrameSeconds = 0.0;
        int64 WheelFrames = 0;
        double MeanWheelsOnGround = 0.0;
        double MaxPitchDeg = 0.0;
        double MaxRollDeg = 0.0;
        double EndSpeed = 0.0;
        int32 Impacts = 0;
        bool bValid = false;
    };

    class FDriveAtFrameRate final : public IAutomationLatentCommand
    {
    public:
        FDriveAtFrameRate(FAutomationTestBase& InTest, double InFrameSeconds, FFrameRateResult& InOut)
            : Test(InTest), FrameSeconds(InFrameSeconds), Out(InOut) {}
        ~FDriveAtFrameRate() override { Close(); }

        bool Update() override
        {
            if (!World)
            {
                if (!Setup()) { Close(); return true; }
                return false;
            }
            // One server frame of the requested length per engine frame, as the traffic tests do.
            if (LastFrame == GFrameCounter) { return false; }
            LastFrame = GFrameCounter;
            if (++Guard > 2000) { Test.AddError(TEXT("Frame-rate run did not finish")); Close(); return true; }
            Car->SetDriverInputAuthority(Driver, 1.f, 0.f, 0.f, false);
            World->Tick(LEVELTICK_All, static_cast<float>(FrameSeconds));
            const double Now = World->GetTimeSeconds();
            if (StartTime < 0.0 && Now >= SettleSeconds)
            {
                StartTime = Now;
                Start = Car->GetActorLocation();
                Frames = 0;
                FrameSum = 0.0;
            }
            else if (StartTime >= 0.0)
            {
                ++Frames;
                FrameSum += World->GetDeltaSeconds();
                Out.WheelFrames += Car->GetWheelsOnGround();
                Out.MaxPitchDeg = FMath::Max(Out.MaxPitchDeg, FMath::Abs(Car->GetActorRotation().Pitch));
                Out.MaxRollDeg = FMath::Max(Out.MaxRollDeg, FMath::Abs(Car->GetActorRotation().Roll));
                Out.Impacts = Car->GetImpactCount();
                if (Now - StartTime >= DriveSeconds)
                {
                    Out.DistanceM = FVector::Dist2D(Car->GetActorLocation(), Start) / 100.0;
                    Out.SimSeconds = Now - StartTime;
                    Out.MeanFrameSeconds = Frames > 0 ? FrameSum / Frames : 0.0;
                    Out.MeanWheelsOnGround = Frames > 0 ? static_cast<double>(Out.WheelFrames) / Frames : 0.0;
                    Out.EndSpeed = Car->GetForwardSpeed();
                    Out.bValid = true;
                    Close();
                    return true;
                }
            }
            return false;
        }

    private:
        static constexpr double SettleSeconds = 0.5;
        static constexpr double DriveSeconds = 4.0;

        bool Setup()
        {
            const auto Init = UWorld::InitializationValues().CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
            World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Init);
            if (!Test.TestNotNull(TEXT("Transient world"), World)) { return false; }
            GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
            AActor* Ground = World->SpawnActor<AActor>();
            UBoxComponent* Box = NewObject<UBoxComponent>(Ground);
            Ground->SetRootComponent(Box);
            Box->SetBoxExtent(FVector(20000, 2000, 50));
            Box->SetCollisionProfileName(TEXT("BlockAll"));
            Box->SetWorldLocation(FVector(15000, 0, -50));
            Box->RegisterComponent();
            AMarburgumGameState* State = World->SpawnActor<AMarburgumGameState>();
            FActorSpawnParameters Spawn;
            Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            Car = World->SpawnActor<AMarburgumVehicle>(FVector(0, 0, 65), FRotator::ZeroRotator, Spawn);
            Car->ImportedTuningId = TEXT("vw_golf_ii");
            World->SetGameState(State);
            World->InitializeActorsForPlay(FURL());
            World->GetWorldSettings()->NotifyBeginPlay();
            World->GetWorldSettings()->NotifyMatchStarted();
            const FVector Door = Car->GetDoorLocation(Car->GetDriverSeatId());
            AMarburgumCharacter* Who = World->SpawnActor<AMarburgumCharacter>(
                FVector(Door.X, Door.Y, 95) + (Door - Car->GetActorLocation()).GetSafeNormal2D() * 60, FRotator::ZeroRotator, Spawn);
            APlayerController* Brain = World->SpawnActor<APlayerController>();
            Brain->SetPlayerState(World->SpawnActor<APlayerState>());
            Brain->Possess(Who);
            Driver = Who->GetPlayerState();
            FName Reason;
            return Test.TestTrue(TEXT("Driver seated"), Car->TryEnterAuthority(*Who, Car->GetDriverSeatId(), Reason));
        }

        void Close()
        {
            if (!World) { return; }
            World->EndPlay(EEndPlayReason::Quit);
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World);
            World = nullptr;
            Car = nullptr;
        }

        FAutomationTestBase& Test;
        const double FrameSeconds;
        FFrameRateResult& Out;
        UWorld* World = nullptr;
        AMarburgumVehicle* Car = nullptr;
        const APlayerState* Driver = nullptr;
        FVector Start = FVector::ZeroVector;
        double StartTime = -1.0;
        int32 Frames = 0;
        double FrameSum = 0.0;
        uint64 LastFrame = MAX_uint64;
        int32 Guard = 0;
    };

    class FCompareFrameRates final : public IAutomationLatentCommand
    {
    public:
        FCompareFrameRates(FAutomationTestBase& InTest, const TArray<TSharedRef<FFrameRateResult>>& InResults, TArray<double> InFrames)
            : Test(InTest), Results(InResults), FrameSeconds(MoveTemp(InFrames)) {}
        bool Update() override
        {
            const FFrameRateResult& Reference = *Results[0];
            if (!Test.TestTrue(TEXT("Reference run finished"), Reference.bValid)) { return true; }
            for (int32 Index = 0; Index < Results.Num(); ++Index)
            {
                const FFrameRateResult& Run = *Results[Index];
                Test.AddInfo(FString::Printf(TEXT("frame=%.4f s mean=%.4f s sim=%.2f s distance=%.2f m end_speed=%.2f m/s wheels=%.2f pitch=%.1f roll=%.1f impacts=%d"),
                    FrameSeconds[Index], Run.MeanFrameSeconds, Run.SimSeconds, Run.DistanceM, Run.EndSpeed, Run.MeanWheelsOnGround,
                    Run.MaxPitchDeg, Run.MaxRollDeg, Run.Impacts));
                if (Index == 0) { continue; }
                Test.TestTrue(*FString::Printf(TEXT("Run at %.0f ms frames finished"), FrameSeconds[Index] * 1000.0), Run.bValid);
                Test.TestTrue(*FString::Printf(TEXT("World ran at the requested %.0f ms frames"), FrameSeconds[Index] * 1000.0),
                    FMath::IsNearlyEqual(Run.MeanFrameSeconds, FrameSeconds[Index], 0.002));
                // Floors are the verified state with substepping (ADR-096), not the goal. Before it a 15 Hz server ran
                // the car at 0.285 and a 10 Hz one at 0.131. Forces are still evaluated once per frame and held for
                // all of its substeps, so a front wheel that misses its ray at the start of a long frame drives nothing
                // for that frame. Target 0.90 at every rate needs per-substep forces (audit B-01 remediation step 0/1).
                const double Ratio = Reference.DistanceM > 0.0 ? Run.DistanceM / Reference.DistanceM : 0.0;
                const double Floor = FrameSeconds[Index] <= 0.034 ? 0.95 : FrameSeconds[Index] <= 0.067 ? 0.80 : 0.55;
                Test.TestTrue(*FString::Printf(TEXT("Distance at %.0f ms frames at least %.2f of 16 ms (ratio %.3f)"),
                    FrameSeconds[Index] * 1000.0, Floor, Ratio), Ratio >= Floor && Ratio <= 1.10);
            }
            Test.TestTrue(TEXT("The car actually drove"), Reference.DistanceM > 10.0);
            for (int32 Index = 0; Index < Results.Num(); ++Index)
            {
                const FFrameRateResult& Run = *Results[Index];
                const double Ms = FrameSeconds[Index] * 1000.0;
                // Straight, flat, unobstructed: any impact is the crash detector misreading its own forces (audit B-09).
                Test.TestEqual(*FString::Printf(TEXT("No false impacts at %.0f ms frames"), Ms), Run.Impacts, 0);
                // At 100 ms the explicit suspension used to stand the car on its tail (pitch 70 degrees, audit B-12).
                Test.TestTrue(*FString::Printf(TEXT("Stays level at %.0f ms frames (pitch %.1f)"), Ms, Run.MaxPitchDeg), Run.MaxPitchDeg < 10.0);
            }
            return true;
        }
    private:
        FAutomationTestBase& Test;
        TArray<TSharedRef<FFrameRateResult>> Results;
        TArray<double> FrameSeconds;
    };
}

bool FMarburgumVehicleFrameRateTest::RunTest(const FString&)
{
    // 60 Hz reference; 30, 15 and 10 Hz servers. The smoke's failing runs averaged 64-67 ms frames.
    const TArray<double> Frames = { 1.0 / 60.0, 1.0 / 30.0, 1.0 / 15.0, 0.1 };
    TArray<TSharedRef<FFrameRateResult>> Results;
    for (const double Frame : Frames)
    {
        Results.Add(MakeShared<FFrameRateResult>());
        ADD_LATENT_AUTOMATION_COMMAND(FDriveAtFrameRate(*this, Frame, *Results.Last()));
    }
    ADD_LATENT_AUTOMATION_COMMAND(FCompareFrameRates(*this, Results, Frames));
    return true;
}
#endif
