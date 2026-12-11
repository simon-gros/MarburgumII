#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "GameFramework/PlayerController.h"
#include "Components/BoxComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "MarburgumCharacter.h"
#include "MarburgumGameState.h"
#include "MarburgumVehicle.h"
#include "GameFramework/WorldSettings.h"

// Server rules for getting in and out of a car (traffic audit 2026-12-07: C-01, C-02, C-04, C-14).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarburgumVehicleBoardingTest, "Marburgum.Vehicles.Boarding",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace
{
    struct FBoardingWorld
    {
        UWorld* World = nullptr;
        FActorSpawnParameters Spawn;

        FBoardingWorld()
        {
            Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            const auto Init = UWorld::InitializationValues().CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
            World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Init);
            GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
            World->SetGameState(World->SpawnActor<AMarburgumGameState>());
            Box(FVector(0, 0, -50), FVector(5000, 5000, 50));
        }

        ~FBoardingWorld()
        {
            World->EndPlay(EEndPlayReason::Quit);
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World);
        }

        void Box(FVector Location, FVector Extent) const
        {
            AActor* Actor = World->SpawnActor<AActor>();
            UBoxComponent* Shape = NewObject<UBoxComponent>(Actor);
            Actor->SetRootComponent(Shape);
            Shape->SetBoxExtent(Extent);
            Shape->SetCollisionProfileName(TEXT("BlockAll"));
            Shape->SetWorldLocation(Location);
            Shape->RegisterComponent();
        }

        AMarburgumVehicle* Car(FVector Location) const
        {
            AMarburgumVehicle* Vehicle = World->SpawnActor<AMarburgumVehicle>(Location, FRotator::ZeroRotator, Spawn);
            Vehicle->ImportedTuningId = TEXT("vw_golf_ii");
            return Vehicle;
        }

        AMarburgumCharacter* Walker(FVector Location) const
        {
            AMarburgumCharacter* Pawn = World->SpawnActor<AMarburgumCharacter>(Location, FRotator::ZeroRotator, Spawn);
            APlayerController* Brain = World->SpawnActor<APlayerController>();
            Brain->SetPlayerState(World->SpawnActor<APlayerState>());
            Brain->Possess(Pawn);
            return Pawn;
        }

        void Start() const
        {
            World->InitializeActorsForPlay(FURL());
            World->GetWorldSettings()->NotifyBeginPlay();
            World->GetWorldSettings()->NotifyMatchStarted();
            Tick(2);
        }

        void Tick(int32 Frames) const
        {
            for (int32 Frame = 0; Frame < Frames; ++Frame)
            {
                World->Tick(LEVELTICK_All, 1.f / 60.f);
            }
        }
    };

    FVector DoorOutward(const AMarburgumVehicle& Car, FName Seat, double Cm)
    {
        const FVector Door = Car.GetDoorLocation(Seat);
        const FVector Out = (Door - Car.GetActorLocation()).GetSafeNormal2D();
        return FVector(Door.X, Door.Y, 95.0) + Out * Cm;
    }
}

bool FMarburgumVehicleBoardingTest::RunTest(const FString&)
{
    FName Reason;

    // Open road: board at the door, step out beside it.
    {
        FBoardingWorld W;
        AMarburgumVehicle* Car = W.Car(FVector(0, 0, 65));
        W.Start();
        const FName Driver = Car->GetDriverSeatId();
        AMarburgumCharacter* Who = W.Walker(DoorOutward(*Car, Driver, 60));
        TestTrue(TEXT("Boards a parked car at its door"), Car->TryEnterAuthority(*Who, Driver, Reason));
        TestTrue(TEXT("Steps out of a parked car in the open"), Car->TryExitAuthority(*Who, Reason));
        TestTrue(TEXT("Exit lands on the road, not above the car"), Who->GetActorLocation().Z < 200.0);
    }

    // A wall between the walker and the door (C-01).
    {
        FBoardingWorld W;
        AMarburgumVehicle* Car = W.Car(FVector(0, 0, 65));
        const FVector Door = Car->GetDoorLocation(Car->GetDriverSeatId());
        const FVector Out = (Door - Car->GetActorLocation()).GetSafeNormal2D();
        W.Box(FVector(Door.X, Door.Y, 150) + Out * 100, FVector(Out.X != 0 ? 10 : 400, Out.Y != 0 ? 10 : 400, 150));
        W.Start();
        AMarburgumCharacter* Who = W.Walker(DoorOutward(*Car, Car->GetDriverSeatId(), 200));
        TestFalse(TEXT("Cannot board through a wall"), Car->TryEnterAuthority(*Who, Car->GetDriverSeatId(), Reason));
        TestEqual(TEXT("Refused as blocked"), Reason, FName(TEXT("blocked")));
    }

    // A rolling car (C-02).
    {
        FBoardingWorld W;
        AMarburgumVehicle* Car = W.Car(FVector(0, 0, 65));
        W.Start();
        TestTrue(TEXT("The car entered play"), Car->HasActorBegunPlay());
        Car->GetBody()->SetPhysicsLinearVelocity(Car->GetActorRightVector() * 400.0 + Car->GetActorForwardVector() * 900.0);
        // Sideways counts too: a car shunted across the lane is no safer to climb into.
        TestTrue(TEXT("The car is simulating"), Car->GetBody()->IsSimulatingPhysics());
        AMarburgumCharacter* Who = W.Walker(DoorOutward(*Car, Car->GetDriverSeatId(), 60));
        TestFalse(TEXT("Cannot board a car rolling at about 10 m/s"), Car->TryEnterAuthority(*Who, Car->GetDriverSeatId(), Reason));
        TestEqual(TEXT("Refused as moving"), Reason, FName(TEXT("moving")));
        TestTrue(TEXT("No seat is offered while it rolls"), Car->FindReachableSeat(Who->GetActorLocation()).IsNone());
    }

    // Parked between two cars with walls fore and aft: out past a neighbour, not trapped (C-04, C-14).
    {
        FBoardingWorld W;
        AMarburgumVehicle* Car = W.Car(FVector(0, 0, 65));
        const FVector Side = Car->GetActorRightVector();
        W.Car(FVector(0, 0, 65) + Side * 190);
        W.Car(FVector(0, 0, 65) - Side * 190);
        const FVector Ahead = Car->GetActorForwardVector();
        const FVector WallExtent = FVector(Ahead.X != 0 ? 10 : 400, Ahead.Y != 0 ? 10 : 400, 150);
        W.Box(Ahead * 215 + FVector(0, 0, 150), WallExtent);
        W.Box(-Ahead * 215 + FVector(0, 0, 150), WallExtent);
        W.Start();
        AMarburgumCharacter* Who = W.Walker(DoorOutward(*Car, Car->GetDriverSeatId(), 60));
        TestTrue(TEXT("Boxed-in boarding (walker already at the door)"), Car->TryEnterAuthority(*Who, Car->GetDriverSeatId(), Reason));
        TestTrue(TEXT("Boxed in by cars: still gets out"), Car->TryExitAuthority(*Who, Reason));
        const double Lateral = FMath::Abs(FVector::DotProduct(Who->GetActorLocation(), Side));
        TestTrue(TEXT("Steps out beyond the neighbouring car, not onto its roof"),
            Lateral > 265.0 && Who->GetActorLocation().Z < 200.0);
    }

    // Walled in on every side: stays seated rather than exiting through a wall (C-01).
    {
        FBoardingWorld W;
        AMarburgumVehicle* Car = W.Car(FVector(0, 0, 65));
        const FVector Side = Car->GetActorRightVector();
        const FVector Ahead = Car->GetActorForwardVector();
        const auto Wall = [&](FVector Normal, double Distance)
        {
            const FVector Along = FVector::CrossProduct(Normal, FVector::UpVector);
            W.Box(Normal * Distance + FVector(0, 0, 150),
                FVector(FMath::Abs(Normal.X) * 10 + FMath::Abs(Along.X) * 600, FMath::Abs(Normal.Y) * 10 + FMath::Abs(Along.Y) * 600, 150));
        };
        W.Start();
        AMarburgumCharacter* Who = W.Walker(DoorOutward(*Car, Car->GetDriverSeatId(), 60));
        TestTrue(TEXT("Seated for the walled-in case"), Car->TryEnterAuthority(*Who, Car->GetDriverSeatId(), Reason));
        // The walls go up around the seated driver: a car parked in a garage that then closed.
        Wall(Side, 140);
        Wall(-Side, 140);
        Wall(Ahead, 215);
        Wall(-Ahead, 215);
        TestFalse(TEXT("No exit through walls"), Car->TryExitAuthority(*Who, Reason));
        TestEqual(TEXT("Refused as no room"), Reason, FName(TEXT("no_room")));
    }
    return true;
}
#endif
