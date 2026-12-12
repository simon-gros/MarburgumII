#include "MarburgumTrafficPopulation.h"

#include "Components/SplineComponent.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/PlatformMisc.h"
#include "MarburgumCarLanes.h"
#include "MarburgumCharacter.h"
#include "MarburgumGameState.h"
#include "MarburgumGroundFile.h"
#include "MarburgumStreetSubsystem.h"
#include "MarburgumTrafficDensity.h"
#include "MarburgumTrafficDriving.h"
#include "MarburgumTrafficRoute.h"
#include "MarburgumTrafficSignal.h"
#include "MarburgumVehicle.h"
#include "MarburgumVehicleContract.h"
#include "MarburgumWorldClock.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogMarburgumTraffic, Log, All);

bool UMarburgumTrafficPopulation::ShouldCreateSubsystem(UObject* Outer) const
{
    return Super::ShouldCreateSubsystem(Outer) && FParse::Param(FCommandLine::Get(), TEXT("MB2LiveTraffic"));
}

bool UMarburgumTrafficPopulation::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
    return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UMarburgumTrafficPopulation::GetStatId() const
{
    RETURN_QUICK_DECLARE_CYCLE_STAT(UMarburgumTrafficPopulation, STATGROUP_Tickables);
}

void UMarburgumTrafficPopulation::OnWorldBeginPlay(UWorld& InWorld)
{
    Super::OnWorldBeginPlay(InWorld);
    using namespace MarburgumII::CarLanes;
    if (InWorld.GetNetMode() == NM_Client || !InWorld.GetMapName().EndsWith(TEXT("lent"))) { return; }
    FString Text, Screen, Error;
    if (!FFileHelper::LoadFileToString(Text, *FPaths::Combine(FPaths::ProjectContentDir(), LanesFile)) || !Parse(Text, Network, Error)
        || !FFileHelper::LoadFileToString(Screen, *FPaths::Combine(FPaths::ProjectContentDir(), ScreenFile))
        || !ApplyScreen(Screen, MarburgumII::GroundFile::Fingerprint(Text), Network, Error))
    {
        UE_LOG(LogMarburgumTraffic, Error, TEXT("MB2TRAFFIC role=server event=population_off reason=\"%s\""), *Error);
        return;
    }
    // The lanes cars may use, less any that lead only to lanes or turns they may not (a dead end they would queue in),
    // repeated until none is left without a way on, unless it leaves the map.
    TSet<int32> Lanes;
    for (const FLane& Lane : Network.Lanes)
    {
        if (IsSpawnable(Lane)) { Lanes.Add(Lane.Id); }
    }
    int32 Pruned = 0;
    for (bool bChanged = true; bChanged;)
    {
        bChanged = false;
        for (auto It = Lanes.CreateIterator(); It; ++It)
        {
            const FLane& Lane = Network.Lanes[*It];
            const bool bWayOn = Lane.bLeaves || Lane.Next.ContainsByPredicate([&](int32 C)
            {
                return Network.Connectors.IsValidIndex(C) && IsComfortable(Network.Connectors[C]) && Lanes.Contains(Network.Connectors[C].To);
            });
            if (!bWayOn) { It.RemoveCurrent(); ++Pruned; bChanged = true; }
        }
    }
    Usable = Lanes.Array();
    Usable.Sort();
    const double T0 = FPlatformTime::Seconds();
    Routes = MarburgumCarLaneRoutes::Spawn(InWorld, Network, Lanes, MarburgumCarLaneRoutes::GroundOnLevel(InWorld, Network, Text));
    // Joints the pilot will refuse (AMarburgumTrafficRoute::CanJoin): a lane whose every exit fails is a dead end in practice.
    int32 Joints = 0, Refused = 0, LanesWithoutJoin = 0;
    for (const auto& Pair : Routes.Lanes)
    {
        bool bAny = Pair.Value->Exits.IsEmpty();
        for (const AMarburgumTrafficRoute* Exit : Pair.Value->Exits)
        {
            ++Joints;
            const bool bIn = Pair.Value->CanJoin(Exit);
            const bool bOut = !Exit->Exits.IsEmpty() && Exit->CanJoin(Exit->Exits[0]);
            Refused += (bIn && bOut) ? 0 : 1;
            bAny |= bIn && bOut;
        }
        LanesWithoutJoin += bAny ? 0 : 1;
    }
    UE_LOG(LogMarburgumTraffic, Display, TEXT("MB2TRAFFIC role=server event=joints checked=%d refused=%d lanes_without_join=%d"), Joints, Refused, LanesWithoutJoin);
    FString Viewers;
    if (FParse::Value(FCommandLine::Get(), TEXT("MB2LiveTrafficViewer="), Viewers, false))
    {
        TArray<FString> Pairs;
        Viewers.ParseIntoArray(Pairs, TEXT(";"));
        for (const FString& Pair : Pairs)
        {
            FString X, Y;
            if (Pair.Split(TEXT(","), &X, &Y)) { StandIns.Add(FVector(FCString::Atod(*X), FCString::Atod(*Y), 0.0)); }
        }
    }
    FParse::Value(FCommandLine::Get(), TEXT("MB2LiveTrafficSoakSeconds="), SoakSeconds);
    StartedAt = InWorld.GetTimeSeconds();
    bReady = true;
    UE_LOG(LogMarburgumTraffic, Display, TEXT("MB2TRAFFIC role=server event=population_ready lanes=%d pruned_dead_ends=%d routes=%d lights=%d stand_ins=%d soak_s=%.0f build_ms=%.0f"),
        Usable.Num(), Pruned, Routes.Lanes.Num() + Routes.Connectors.Num(), Routes.Signals.Num(), StandIns.Num(), SoakSeconds,
        (FPlatformTime::Seconds() - T0) * 1000.0);
}

void UMarburgumTrafficPopulation::Tick(float DeltaTime)
{
    UWorld* World = GetWorld();
    if (!bReady || !World) { return; }
    const double Now = World->GetTimeSeconds();
    if (Now >= NextStepAt)
    {
        NextStepAt = Now + 1.0;
        Step(Now);
    }
    if (Now >= NextSummaryAt)
    {
        NextSummaryAt = Now + 10.0;
        LogSummary(TEXT("population_summary"), Now);
    }
    if (SoakSeconds > 0.0 && Now - StartedAt >= SoakSeconds)
    {
        LogSummary(TEXT("soak_done"), Now);
        bReady = false;
        FPlatformMisc::RequestExit(false);
    }
}

TArray<UMarburgumTrafficPopulation::FViewer> UMarburgumTrafficPopulation::GatherViewers() const
{
    UWorld* World = GetWorld();
    const UMarburgumStreetSubsystem* Street = World->GetSubsystem<UMarburgumStreetSubsystem>();
    TArray<FViewer> Out;
    const auto Add = [&](const FVector& Feet)
    {
        FViewer V;
        V.Eye = Feet + FVector(0, 0, EyeHeightCm);
        if (Street) { V.Zone = Street->ZoneAt(Feet); V.bZoneKnown = true; }
        Out.Add(V);
    };
    for (TActorIterator<AMarburgumCharacter> It(World); It; ++It)
    {
        if (!It->GetPlayerState()) { continue; }
        const AMarburgumVehicle* Seat = It->GetSeatedVehicle();
        Add(Seat ? Seat->GetActorLocation() : It->GetActorLocation() - FVector(0, 0, 90));
    }
    for (const FVector& StandIn : StandIns)
    {
        // Stand on the lowest walkable surface under the stand-in's place: the street, not a lamp, a tree or a roof.
        TArray<FHitResult> Hits;
        FVector Feet = StandIn;
        World->LineTraceMultiByObjectType(Hits, FVector(StandIn.X, StandIn.Y, 30000.0), FVector(StandIn.X, StandIn.Y, -5000.0),
            FCollisionObjectQueryParams(FCollisionObjectQueryParams::AllStaticObjects));
        bool bFound = false;
        for (const FHitResult& Hit : Hits)
        {
            if (Hit.ImpactNormal.Z >= 0.7 && (!bFound || Hit.ImpactPoint.Z < Feet.Z)) { Feet.Z = Hit.ImpactPoint.Z; bFound = true; }
        }
        if (!bLoggedStandIns)
        {
            UE_LOG(LogMarburgumTraffic, Display, TEXT("MB2TRAFFIC role=server event=stand_in at=%s hits=%d"), *Feet.ToCompactString(), Hits.Num());
        }
        Add(Feet);
    }
    bLoggedStandIns = true;
    return Out;
}

bool UMarburgumTrafficPopulation::SeenBy(const TArray<FViewer>& Viewers, const FVector& At) const
{
    const FVector Roof = At + FVector(0, 0, 150.0);
    for (const FViewer& V : Viewers)
    {
        // Buildings, walls and the ground hide a car (the level's buildings are static or dynamic world objects);
        // other cars and people do not.
        FCollisionQueryParams Params(SCENE_QUERY_STAT(MB2TrafficSight), true);
        if (!GetWorld()->LineTraceTestByObjectType(V.Eye, Roof, FCollisionObjectQueryParams(ECC_TO_BITFIELD(ECC_WorldStatic) | ECC_TO_BITFIELD(ECC_WorldDynamic)), Params))
        {
            return true;
        }
    }
    return false;
}

bool UMarburgumTrafficPopulation::TrySpawn(const TArray<FViewer>& Viewers, const FViewer& Around, double Now)
{
    using namespace MarburgumII::CarLanes;
    UWorld* World = GetWorld();
    // Only lanes that come within the ring round this player; a lane picked anywhere in the 2.6 km square almost never does.
    TArray<int32> Near;
    for (const int32 Id : Usable)
    {
        for (const FVector& P : Network.Lanes[Id].Points)
        {
            const double D = FVector::Dist2D(P, Around.Eye);
            if (D >= SpawnMinCm && D <= SpawnMaxCm) { Near.Add(Id); break; }
        }
    }
    if (Near.IsEmpty()) { Rejected.FindOrAdd(TEXT("no_lane_in_ring")) += 1; return false; }
    constexpr int32 Tries = 12;
    for (int32 Try = 0; Try < Tries; ++Try)
    {
        ++SpawnAttempts;
        const int32 LaneId = Near[Random.RandRange(0, Near.Num() - 1)];
        AMarburgumTrafficRoute* Route = Routes.Lanes.FindRef(LaneId);
        if (!Route || Route->Exits.IsEmpty()) { Rejected.FindOrAdd(TEXT("no_exit")) += 1; continue; }
        const USplineComponent* Lane = Route->Lane;
        const double Length = Lane->GetSplineLength();
        if (Length < 2500.0) { Rejected.FindOrAdd(TEXT("short")) += 1; continue; }
        const double At = Random.FRandRange(1000.0, Length - 1500.0);
        // Not just before a stop line: a car put down there would have to brake at once.
        if (Route->StopLineDistance > 0.0 && At > Route->StopLineDistance - 2000.0) { Rejected.FindOrAdd(TEXT("stop_line")) += 1; continue; }
        const FVector Where = Lane->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::World);
        const double FromHere = FVector::Dist2D(Where, Around.Eye);
        if (FromHere < SpawnMinCm || FromHere > SpawnMaxCm) { Rejected.FindOrAdd(TEXT("ring")) += 1; continue; }
        bool bTooNear = false;
        for (const FViewer& V : Viewers) { bTooNear |= FVector::Dist2D(Where, V.Eye) < SpawnMinCm; }
        if (bTooNear) { Rejected.FindOrAdd(TEXT("near")) += 1; continue; }
        bool bCrowded = false;
        for (TActorIterator<AMarburgumVehicle> It(World); It && !bCrowded; ++It) { bCrowded = FVector::Dist(It->GetActorLocation(), Where) < ClearanceCm; }
        if (bCrowded) { Rejected.FindOrAdd(TEXT("crowded")) += 1; continue; }
        if (SeenBy(Viewers, Where))
        {
            Rejected.FindOrAdd(TEXT("seen")) += 1;
            if (Rejected[TEXT("seen")] <= 3)
            {
                // What, if anything, is between the player and a car it would see (any channel, every object type).
                FHitResult Any;
                const bool bHit = GetWorld()->LineTraceSingleByObjectType(Any, Around.Eye, Where + FVector(0, 0, 150.0), FCollisionObjectQueryParams(FCollisionObjectQueryParams::AllObjects));
                UE_LOG(LogMarburgumTraffic, Display, TEXT("MB2TRAFFIC role=server event=seen_probe eye=%s at=%s blocked_by=%s type=%d"), *Around.Eye.ToCompactString(), *Where.ToCompactString(),
                    bHit ? *GetNameSafe(Any.GetComponent()) : TEXT("nothing"), bHit && Any.GetComponent() ? static_cast<int32>(Any.GetComponent()->GetCollisionObjectType()) : -1);
            }
            continue;
        }
        const FRotator Facing(0, Lane->GetRotationAtDistanceAlongSpline(At, ESplineCoordinateSpace::World).Yaw, 0);
        // Each catalogue car at its own ride height (as the parking placements are): put down lower, its springs start
        // compressed and throw it into the air, and it lands as a crash 1.5-2 s later (every car in the first soak).
        const MarburgumII::Vehicles::FVehicleDefinition& Definition =
            MarburgumII::Vehicles::Definitions[Random.RandRange(0, UE_ARRAY_COUNT(MarburgumII::Vehicles::Definitions) - 1)];
        const FVector Location = Where + FVector(0, 0, MarburgumII::Vehicles::RideHeightCm(Definition) + 2.0);
        AMarburgumVehicle* Car = World->SpawnActorDeferred<AMarburgumVehicle>(AMarburgumVehicle::StaticClass(), FTransform(Facing, Location),
            nullptr, nullptr, ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding);
        if (!Car) { Rejected.FindOrAdd(TEXT("spawn_blocked")) += 1; continue; }
        Car->DefinitionId = FName(Definition.Id);
        Car->TrafficProfile = static_cast<EMarburgumTrafficProfile>(Random.RandRange(0, UE_ARRAY_COUNT(MarburgumII::TrafficDriving::Profiles) - 1));
        Car->VehicleId = FName(*FString::Printf(TEXT("traffic_%d"), Spawned + 1));
        Car->TrafficRoute = Route;
        Car->FinishSpawning(FTransform(Facing, Location));
        if (!IsValid(Car) || Car->IsActorBeingDestroyed()) { Rejected.FindOrAdd(TEXT("spawn_failed")) += 1; continue; }
        // After FinishSpawning: the car's BeginPlay sets the default (or the vehicle smoke's) distance.
        Car->SetNetCullDistanceSquared(FMath::Square(TrafficNetCullCm));
        ++Spawned;
        double Nearest = TNumericLimits<double>::Max();
        for (const FViewer& V : Viewers) { Nearest = FMath::Min(Nearest, FVector::Dist2D(Where, V.Eye)); }
        NearestSpawnCm = FMath::Min(NearestSpawnCm, Nearest);
        Cars.Add({ Car, -1.0 });
        UE_LOG(LogMarburgumTraffic, Log, TEXT("MB2TRAFFIC role=server event=car_spawned vehicle=%s lane=%d at=%s nearest_player_m=%.0f definition=%s"),
            *Car->VehicleId.ToString(), LaneId, *Location.ToCompactString(), Nearest / 100.0, *Car->DefinitionId.ToString());
        return true;
    }
    return false;
}

void UMarburgumTrafficPopulation::Despawn(int32 Index, const TCHAR* Why)
{
    if (AMarburgumVehicle* Car = Cars[Index].Vehicle.Get())
    {
        // What the pilot sees ahead of a car that gave up: its own sweep over the next 12 m (MarburgumVehicle.cpp).
        FString Ahead = TEXT("clear");
        if (FCString::Strcmp(Why, TEXT("stuck")) == 0 && Car->TrafficRoute)
        {
            const USplineComponent* Lane = Car->TrafficRoute->Lane;
            const double Along = Lane->GetDistanceAlongSplineAtLocation(Car->GetActorLocation(), ESplineCoordinateSpace::World);
            const double Width = Car->GetDefinition() ? Car->GetDefinition()->BodyWidth : 1.7;
            const FCollisionShape Probe = FCollisionShape::MakeBox(FVector(20.0, Width * 50.0 + 30.0, 67.5));
            FCollisionQueryParams Query(SCENE_QUERY_STAT(MB2TrafficStuckProbe), false, Car);
            const FCollisionObjectQueryParams Objects(ECC_TO_BITFIELD(ECC_WorldStatic) | ECC_TO_BITFIELD(ECC_WorldDynamic)
                | ECC_TO_BITFIELD(ECC_Pawn) | ECC_TO_BITFIELD(ECC_PhysicsBody) | ECC_TO_BITFIELD(ECC_Vehicle));
            for (double D = 200.0; D < 1200.0; D += 200.0)
            {
                const FVector A = Lane->GetLocationAtDistanceAlongSpline(Along + D, ESplineCoordinateSpace::World) + FVector(0, 0, 82.5);
                const FVector B = Lane->GetLocationAtDistanceAlongSpline(Along + D + 200.0, ESplineCoordinateSpace::World) + FVector(0, 0, 82.5);
                FHitResult Hit;
                if (GetWorld()->SweepSingleByObjectType(Hit, A, B, (B - A).GetSafeNormal2D().Rotation().Quaternion(), Objects, Probe, Query))
                {
                    Ahead = FString::Printf(TEXT("%s/%s@%.1fm"), *GetNameSafe(Hit.GetActor()), *GetNameSafe(Hit.GetComponent()), (D + Hit.Distance) / 100.0);
                    break;
                }
            }
            if (Along >= Lane->GetSplineLength() - 300.0) { Ahead += TEXT("+route_end"); }
            if (Car->GetTrafficYieldSince() >= 0.0) { Ahead += FString::Printf(TEXT("+giving_way_%.0fs"), GetWorld()->GetTimeSeconds() - Car->GetTrafficYieldSince()); }
            if (IsValid(Car->TrafficRoute->Signal))
            {
                const EMarburgumSignalAspect Aspect = Car->TrafficRoute->Signal->AspectAt(Car->TrafficRoute->SignalAxis, GetWorld()->GetTimeSeconds());
                Ahead += Aspect == EMarburgumSignalAspect::Red ? TEXT("+red") : Aspect == EMarburgumSignalAspect::Amber ? TEXT("+amber") : TEXT("+green");
            }
        }
        UE_LOG(LogMarburgumTraffic, Log, TEXT("MB2TRAFFIC role=server event=car_home vehicle=%s why=%s ahead=%s at=%s route=%s impacts=%d"),
            *Car->VehicleId.ToString(), Why, *Ahead, *Car->GetActorLocation().ToCompactString(), Car->TrafficRoute && Car->TrafficRoute->Tags.Num() > 0 ? *Car->TrafficRoute->Tags[0].ToString() : TEXT("none"), Car->GetImpactCount());
        ImpactsGone += Car->GetImpactCount();
        Car->Destroy();
    }
    WentHome.FindOrAdd(Why) += 1;
    Cars.RemoveAtSwap(Index);
}

void UMarburgumTrafficPopulation::Step(double Now)
{
    UWorld* World = GetWorld();
    const TArray<FViewer> Viewers = GatherViewers();
    // The budget for this hour of this day, from where the players stand.
    FDateTime Utc;
    int32 Weekday = 1;
    double Hour = 12.0;
    if (AMarburgumGameState::WorldUtc(World, Utc))
    {
        const MarburgumII::Clock::FCivil Local = MarburgumII::Clock::MarburgumAt(Utc);
        Weekday = Local.Weekday;
        Hour = Local.HourOfDay();
    }
    MarburgumII::TrafficDensity::FTrafficBudget Budget(MarburgumII::TrafficDensity::FTrafficHour::At(Weekday, Hour), true);
    for (const FViewer& V : Viewers) { Budget.AddViewer(V.Zone, V.bZoneKnown); }
    Target = Budget.Target();

    // Going home: never in sight.
    TWeakObjectPtr<AMarburgumVehicle> Furthest;
    double FurthestCm = -1.0;
    for (int32 I = Cars.Num() - 1; I >= 0; --I)
    {
        AMarburgumVehicle* Car = Cars[I].Vehicle.Get();
        if (!Car) { WentHome.FindOrAdd(TEXT("destroyed")) += 1; Cars.RemoveAtSwap(I); continue; }
        if (Car->GetOccupant(Car->GetDriverSeatId())) { continue; } // a player took it: it is theirs now
        const bool bStill = FMath::Abs(Car->GetForwardSpeed()) < 0.3f;
        if (!bStill) { Cars[I].StillSince = -1.0; }
        else if (Cars[I].StillSince < 0.0) { Cars[I].StillSince = Now; }
        const double Still = Cars[I].StillSince >= 0.0 ? Now - Cars[I].StillSince : 0.0;
        LongestStillSeconds = FMath::Max(LongestStillSeconds, static_cast<int32>(Still));
        double Nearest = TNumericLimits<double>::Max();
        for (const FViewer& V : Viewers) { Nearest = FMath::Min(Nearest, FVector::Dist2D(Car->GetActorLocation(), V.Eye)); }
        const TCHAR* Why = Nearest > DespawnCm ? TEXT("far") : Still >= StuckSeconds ? TEXT("stuck") : !Car->TrafficRoute ? TEXT("released") : nullptr;
        if (Why && !SeenBy(Viewers, Car->GetActorLocation())) { Despawn(I, Why); continue; }
        if (Nearest > FurthestCm && !SeenBy(Viewers, Car->GetActorLocation())) { FurthestCm = Nearest; Furthest = Car; }
    }
    if (Cars.Num() > Target + 2 && Furthest.IsValid())
    {
        const int32 Index = Cars.IndexOfByPredicate([&](const FCar& C) { return C.Vehicle == Furthest; });
        if (Index != INDEX_NONE) { Despawn(Index, TEXT("over_budget")); }
    }

    if (Now - StartedAt >= 60.0)
    {
        SumCars += Cars.Num();
        SumTarget += Target;
        for (const FCar& C : Cars) { if (const AMarburgumVehicle* Car = C.Vehicle.Get()) { SumMoving += FMath::Abs(Car->GetForwardSpeed()) >= 0.3f ? 1.0 : 0.0; } }
    }

    // New cars, round the players in turn.
    const int32 Attempts = Budget.AttemptLimit(Cars.Num());
    for (int32 A = 0; A < Attempts && !Viewers.IsEmpty(); ++A)
    {
        TrySpawn(Viewers, Viewers[(Spawned + A) % Viewers.Num()], Now);
    }
}

void UMarburgumTrafficPopulation::LogSummary(const TCHAR* Event, double Now) const
{
    int32 Moving = 0, Still60 = 0, Impacts = ImpactsGone;
    for (const FCar& C : Cars)
    {
        if (const AMarburgumVehicle* Car = C.Vehicle.Get())
        {
            Moving += FMath::Abs(Car->GetForwardSpeed()) >= 0.3f ? 1 : 0;
            Still60 += C.StillSince >= 0.0 && Now - C.StillSince >= 60.0 ? 1 : 0;
            Impacts += Car->GetImpactCount();
        }
    }
    FString Why;
    for (const auto& Pair : Rejected) { Why += FString::Printf(TEXT("%s%s=%d"), Why.IsEmpty() ? TEXT("") : TEXT(","), *Pair.Key, Pair.Value); }
    UE_LOG(LogMarburgumTraffic, Display, TEXT("MB2TRAFFIC role=server event=spawn_rejections %s"), Why.IsEmpty() ? TEXT("none") : *Why);
    FString Home;
    for (const auto& Pair : WentHome) { Home += FString::Printf(TEXT("%s%s=%d"), Home.IsEmpty() ? TEXT("") : TEXT(","), *Pair.Key, Pair.Value); }
    // What the server sends its clients (all of it, not only traffic), and to how many.
    const UNetDriver* Net = GetWorld()->GetNetDriver();
    const int32 Clients = Net ? Net->ClientConnections.Num() : 0;
    double OutKBps = 0.0;
    if (Net)
    {
        // Unsigned difference, so a wrapped total still reads right.
        const double At = FPlatformTime::Seconds();
        if (LastOutTotalAt >= 0.0 && At > LastOutTotalAt)
        {
            OutKBps = static_cast<uint32>(Net->OutTotalBytes - LastOutTotalBytes) / 1024.0 / (At - LastOutTotalAt);
        }
        LastOutTotalBytes = Net->OutTotalBytes;
        LastOutTotalAt = At;
    }
    UE_LOG(LogMarburgumTraffic, Display, TEXT("MB2TRAFFIC role=server event=%s t=%.0f cars=%d target=%d moving=%d still_60s=%d spawned=%d attempts=%d nearest_spawn_m=%.0f went_home=%s impacts=%d longest_still_s=%d mean_fill=%.2f mean_moving=%.2f clients=%d out_kbps=%.1f"),
        Event, Now - StartedAt, Cars.Num(), Target, Moving, Still60, Spawned, SpawnAttempts,
        NearestSpawnCm < TNumericLimits<double>::Max() ? NearestSpawnCm / 100.0 : -1.0, Home.IsEmpty() ? TEXT("none") : *Home, Impacts, LongestStillSeconds,
        SumTarget > 0.0 ? SumCars / SumTarget : 0.0, SumCars > 0.0 ? SumMoving / SumCars : 0.0, Clients, OutKBps);
}
