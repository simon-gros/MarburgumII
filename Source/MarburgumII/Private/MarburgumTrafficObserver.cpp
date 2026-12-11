#include "MarburgumTrafficObserver.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformMisc.h"
#include "MarburgumVehicle.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "GameFramework/Pawn.h"

DEFINE_LOG_CATEGORY_STATIC(LogMarburgumTrafficObserver, Log, All);

namespace MarburgumTrafficObserver
{
    /** A car that arrives nearer than this pops in where a player could notice it. */
    constexpr double NearM = 100.0;
    /** In view: within this half-angle of where the camera looks, with nothing in between. */
    constexpr double ViewHalfAngleDeg = 50.0;
}

bool UMarburgumTrafficObserver::ShouldCreateSubsystem(UObject* Outer) const
{
#if WITH_DEV_AUTOMATION_TESTS
    return Super::ShouldCreateSubsystem(Outer) && FCString::Strifind(FCommandLine::Get(), TEXT("MB2TrafficObserveSeconds=")) != nullptr;
#else
    return false;
#endif
}

bool UMarburgumTrafficObserver::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
    return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UMarburgumTrafficObserver::GetStatId() const
{
    RETURN_QUICK_DECLARE_CYCLE_STAT(UMarburgumTrafficObserver, STATGROUP_Tickables);
}

void UMarburgumTrafficObserver::Tick(float DeltaTime)
{
    UWorld* World = GetWorld();
    if (bDone || !World || World->GetNetMode() != NM_Client) { return; }
    APlayerController* Player = World->GetFirstPlayerController();
    if (!Player || !Player->GetPawn()) { return; }
    const double Now = World->GetRealTimeSeconds();
    if (StartedAt < 0.0)
    {
        StartedAt = Now;
        FParse::Value(FCommandLine::Get(), TEXT("MB2TrafficObserveSeconds="), Seconds);
        UE_LOG(LogMarburgumTrafficObserver, Display, TEXT("MB2TRAFFIC role=client event=observe_start seconds=%.0f at=%s"),
            Seconds, *Player->GetPawn()->GetActorLocation().ToCompactString());
    }
    // Frame time once the world is in (the first seconds load the cells round the player).
    if (Now - StartedAt > 20.0)
    {
        FrameSum += DeltaTime;
        FrameWorst = FMath::Max(FrameWorst, static_cast<double>(DeltaTime));
        ++Frames;
    }
    if (Now >= NextLookAt)
    {
        NextLookAt = Now + 1.0;
        Look(Now);
    }
    if (Seconds > 0.0 && Now - StartedAt >= Seconds)
    {
        bDone = true;
        Summary(TEXT("observe_done"), Now);
        FPlatformMisc::RequestExit(false);
    }
}

void UMarburgumTrafficObserver::Look(double Now)
{
    using namespace MarburgumTrafficObserver;
    UWorld* World = GetWorld();
    APlayerController* Player = World->GetFirstPlayerController();
    FVector Eye;
    FRotator View;
    Player->GetPlayerViewPoint(Eye, View);
    const FVector Facing = View.Vector().GetSafeNormal2D();
    int32 Held = 0;
    double Nearest = TNumericLimits<double>::Max();
    for (TActorIterator<AMarburgumVehicle> It(World); It; ++It)
    {
        AMarburgumVehicle* Car = *It;
        // Traffic is what the server spawned at run time; the level's parked and mission cars are startup actors.
        if (Car->IsNetStartupActor()) { continue; }
        ++Held;
        const double Distance = FVector::Dist(Car->GetActorLocation(), Eye) / 100.0;
        Nearest = FMath::Min(Nearest, Distance);
        if (Known.Contains(Car)) { continue; }
        Known.Add(Car);
        if (Now - StartedAt < 20.0) { continue; } // already there when the player arrived
        ++Arrived;
        NearestArrivalM = FMath::Min(NearestArrivalM, Distance);
        const FVector To = (Car->GetActorLocation() - Eye).GetSafeNormal2D();
        const bool bAhead = FVector::DotProduct(To, Facing) >= FMath::Cos(FMath::DegreesToRadians(ViewHalfAngleDeg));
        FCollisionQueryParams Params(SCENE_QUERY_STAT(MB2TrafficObserve), true, Player->GetPawn());
        const bool bClear = bAhead && !World->LineTraceTestByObjectType(Eye, Car->GetActorLocation() + FVector(0, 0, 100.0),
            FCollisionObjectQueryParams(ECC_TO_BITFIELD(ECC_WorldStatic) | ECC_TO_BITFIELD(ECC_WorldDynamic)), Params);
        ArrivedNear += Distance < NearM ? 1 : 0;
        if (bClear)
        {
            ++ArrivedInView;
            NearestInViewArrivalM = FMath::Min(NearestInViewArrivalM, Distance);
        }
        UE_LOG(LogMarburgumTrafficObserver, Log, TEXT("MB2TRAFFIC role=client event=car_arrived distance_m=%.0f in_view=%d at=%s"),
            Distance, bClear, *Car->GetActorLocation().ToCompactString());
    }
    MaxHeld = FMath::Max(MaxHeld, Held);
    SumHeld += Held;
    ++Looks;
    if (Looks % 10 == 0)
    {
        UE_LOG(LogMarburgumTrafficObserver, Display, TEXT("MB2TRAFFIC role=client event=observe t=%.0f cars=%d nearest_m=%.0f arrived=%d"),
            Now - StartedAt, Held, Nearest < TNumericLimits<double>::Max() ? Nearest : -1.0, Arrived);
    }
}

void UMarburgumTrafficObserver::Summary(const TCHAR* Event, double Now) const
{
    UE_LOG(LogMarburgumTrafficObserver, Display, TEXT("MB2TRAFFIC role=client event=%s t=%.0f mean_cars=%.1f max_cars=%d arrived=%d arrived_near=%d arrived_in_view=%d nearest_arrival_m=%.0f nearest_in_view_arrival_m=%.0f mean_frame_ms=%.1f worst_frame_ms=%.1f"),
        Event, Now - StartedAt, Looks ? SumHeld / Looks : 0.0, MaxHeld, Arrived, ArrivedNear, ArrivedInView,
        NearestArrivalM < TNumericLimits<double>::Max() ? NearestArrivalM : -1.0,
        NearestInViewArrivalM < TNumericLimits<double>::Max() ? NearestInViewArrivalM : -1.0,
        Frames ? FrameSum / Frames * 1000.0 : 0.0, FrameWorst * 1000.0);
}
