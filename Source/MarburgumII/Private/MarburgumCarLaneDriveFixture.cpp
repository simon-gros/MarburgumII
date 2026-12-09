#include "MarburgumCarLaneDriveFixture.h"

#include "Components/SplineComponent.h"
#include "Engine/World.h"
#include "HAL/PlatformMisc.h"
#include "MarburgumCarLanes.h"
#include "MarburgumGroundFile.h"
#include "MarburgumTrafficRoute.h"
#include "MarburgumTrafficSignal.h"
#include "MarburgumVehicle.h"
#include "MarburgumVehicleContract.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogMarburgumCarLaneDrive, Log, All);

namespace MarburgumCarLaneDrive
{
    /** The server holds the whole level from begin play; give its physics a moment before the first car. */
    constexpr double SettleSeconds = 5.0;
    constexpr double DriveTimeoutSeconds = 75.0;
    constexpr double ProgressNeededM = 15.0;
    constexpr double MaxOffLaneM = 1.5;
    /** A car on a lane that passed the screen should never tilt like this. */
    constexpr double MaxTiltDeg = 20.0;
}

bool UMarburgumCarLaneDriveFixture::ShouldCreateSubsystem(UObject* Outer) const
{
#if WITH_DEV_AUTOMATION_TESTS
    return Super::ShouldCreateSubsystem(Outer) && FParse::Param(FCommandLine::Get(), TEXT("MB2CarLaneDrive"));
#else
    return false;
#endif
}

bool UMarburgumCarLaneDriveFixture::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
    return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UMarburgumCarLaneDriveFixture::GetStatId() const
{
    RETURN_QUICK_DECLARE_CYCLE_STAT(UMarburgumCarLaneDriveFixture, STATGROUP_Tickables);
}

void UMarburgumCarLaneDriveFixture::OnWorldBeginPlay(UWorld& InWorld)
{
    Super::OnWorldBeginPlay(InWorld);
    using namespace MarburgumII::CarLanes;
    if (InWorld.GetNetMode() != NM_DedicatedServer)
    {
        UE_LOG(LogMarburgumCarLaneDrive, Error, TEXT("MB2CARLANES role=client event=refused reason=\"needs a dedicated server\""));
        bFinished = true;
        return;
    }
    FString Text, Screen, Error;
    const FString Path = FPaths::Combine(FPaths::ProjectContentDir(), LanesFile);
    if (!FFileHelper::LoadFileToString(Text, *Path) || !Parse(Text, Network, Error)
        || !FFileHelper::LoadFileToString(Screen, *FPaths::Combine(FPaths::ProjectContentDir(), ScreenFile))
        || !ApplyScreen(Screen, MarburgumII::GroundFile::Fingerprint(Text), Network, Error))
    {
        UE_LOG(LogMarburgumCarLaneDrive, Error, TEXT("MB2CARLANES role=server event=failed reason=\"%s\""), *Error);
        bFinished = true;
        FPlatformMisc::RequestExitWithStatus(false, 2);
        return;
    }
    Ground = MarburgumCarLaneRoutes::GroundOnLevel(InWorld, Network, Text);
    const struct { const TCHAR* Name; ETurn Turn; bool bSignalled; bool bBridge; } Wanted[] = {
        { TEXT("right_turn"), ETurn::Right, false, false },
        { TEXT("straight_on"), ETurn::Straight, false, false },
        { TEXT("left_turn"), ETurn::Left, false, false },
        { TEXT("signalled"), ETurn::Straight, true, false },
        { TEXT("bridge"), ETurn::Straight, false, true },
    };
    for (const auto& W : Wanted)
    {
        const FChain Chain = FindChain(Network, W.Turn, W.bSignalled, W.bBridge);
        if (Chain.IsValid()) { Drives.Add({ W.Name, Chain }); }
        else { UE_LOG(LogMarburgumCarLaneDrive, Warning, TEXT("MB2CARLANES role=server event=no_chain drive=%s"), W.Name); }
    }
    ReadyAt = InWorld.GetTimeSeconds() + MarburgumCarLaneDrive::SettleSeconds;
    UE_LOG(LogMarburgumCarLaneDrive, Display, TEXT("MB2CARLANES role=server event=ready lanes=%d drives=%d"), Network.Lanes.Num(), Drives.Num());
}

void UMarburgumCarLaneDriveFixture::Tick(float DeltaTime)
{
    UWorld* World = GetWorld();
    if (bFinished || !World || ReadyAt < 0.0) { return; }
    const double Now = World->GetTimeSeconds();
    if (Now < ReadyAt) { return; }
    if (Current == INDEX_NONE || !Car.IsValid())
    {
        if (Current + 1 >= Drives.Num())
        {
            bFinished = true;
            const bool bAll = Passed == Drives.Num() && Drives.Num() > 0;
            UE_LOG(LogMarburgumCarLaneDrive, Display, TEXT("MB2CARLANES role=server event=done passed=%d drives=%d"), Passed, Drives.Num());
            FPlatformMisc::RequestExitWithStatus(false, bAll ? 0 : 1);
            return;
        }
        ++Current;
        StartDrive();
        return;
    }
    AMarburgumVehicle* Vehicle = Car.Get();
    const FDrive& Drive = Drives[Current];
    AMarburgumTrafficRoute* Target = Routes.Lanes.FindRef(Drive.Chain.To);
    if (Target && Vehicle->TrafficRoute == Target)
    {
        bReached = true;
        Progress = FMath::Max(Progress, Target->Lane->GetDistanceAlongSplineAtLocation(Vehicle->GetActorLocation(), ESplineCoordinateSpace::World) / 100.0);
    }
    double Off = TNumericLimits<double>::Max();
    for (const auto& Pair : Routes.Lanes) { Off = FMath::Min(Off, FVector::Dist2D(Vehicle->GetActorLocation(), Pair.Value->Lane->FindLocationClosestToWorldLocation(Vehicle->GetActorLocation(), ESplineCoordinateSpace::World))); }
    for (const auto& Pair : Routes.Connectors) { Off = FMath::Min(Off, FVector::Dist2D(Vehicle->GetActorLocation(), Pair.Value->Lane->FindLocationClosestToWorldLocation(Vehicle->GetActorLocation(), ESplineCoordinateSpace::World))); }
    MaxOffset = FMath::Max(MaxOffset, Off / 100.0);
    const FRotator Attitude = Vehicle->GetActorRotation();
    MaxTilt = FMath::Max(MaxTilt, FMath::Max(FMath::Abs(Attitude.Pitch), FMath::Abs(Attitude.Roll)));
    if (bReached && Progress >= Needed()) { FinishDrive(TEXT("arrived")); return; }
    if (Now - StartedAt > MarburgumCarLaneDrive::DriveTimeoutSeconds) { FinishDrive(TEXT("timeout")); }
}

double UMarburgumCarLaneDriveFixture::Needed() const
{
    // 15 m onto the next lane, or most of it when it is shorter (a bridge's).
    return FMath::Min(MarburgumCarLaneDrive::ProgressNeededM, Network.Lanes[Drives[Current].Chain.To].LengthM * 0.7);
}

void UMarburgumCarLaneDriveFixture::StartDrive()
{
    using namespace MarburgumII::CarLanes;
    UWorld* World = GetWorld();
    const FDrive& Drive = Drives[Current];
    Routes = MarburgumCarLaneRoutes::Spawn(*World, Network, TSet<int32>{ Drive.Chain.From, Drive.Chain.To },
        [this](const FVector& P) { return Ground(P); });
    const TArray<FVector>& Start = Network.Lanes[Drive.Chain.From].Points;
    const FVector Heading = (Start[1] - Start[0]).GetSafeNormal2D();
    FVector At = Start[0] + Heading * 300.0;
    // At the car's own ride height (ADR-107): put down lower, its springs throw it up and it lands tilted.
    const MarburgumII::Vehicles::FVehicleDefinition* Donor = MarburgumII::Vehicles::FindDefinition(TEXT("city_hatchback_a"));
    At.Z = Ground(Start[0]) + (Donor ? MarburgumII::Vehicles::RideHeightCm(*Donor) : 70.0) + 2.0;
    AMarburgumVehicle* Vehicle = World->SpawnActorDeferred<AMarburgumVehicle>(AMarburgumVehicle::StaticClass(),
        FTransform(Heading.Rotation(), At), nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
    Vehicle->ImportedTuningId = TEXT("vw_golf_ii");
    Vehicle->VehicleId = FName(*FString::Printf(TEXT("car_lane_drive_%s"), Drive.Name));
    Vehicle->FinishSpawning(FTransform(Heading.Rotation(), At));
    Vehicle->TrafficRoute = Routes.Lanes.FindRef(Drive.Chain.From);
    Car = Vehicle;
    StartedAt = World->GetTimeSeconds();
    bReached = false;
    Progress = MaxOffset = MaxTilt = 0.0;
    UE_LOG(LogMarburgumCarLaneDrive, Display, TEXT("MB2CARLANES role=server event=drive_start drive=%s from=%d connector=%d to=%d at=%s routes=%d lights=%d"),
        Drive.Name, Drive.Chain.From, Drive.Chain.Connector, Drive.Chain.To, *At.ToCompactString(), Routes.Lanes.Num() + Routes.Connectors.Num(), Routes.Signals.Num());
}

void UMarburgumCarLaneDriveFixture::FinishDrive(const TCHAR* Outcome)
{
    const FDrive& Drive = Drives[Current];
    AMarburgumVehicle* Vehicle = Car.Get();
    const int32 Impacts = Vehicle ? Vehicle->GetImpactCount() : -1;
    const bool bPass = bReached && Progress >= Needed() && MaxOffset <= MarburgumCarLaneDrive::MaxOffLaneM
        && Impacts == 0 && MaxTilt <= MarburgumCarLaneDrive::MaxTiltDeg;
    Passed += bPass ? 1 : 0;
    if (!bPass && Vehicle)
    {
        // What held the car: the pilot's own sweep (MarburgumVehicle.cpp, ADR-099) over the next 12 m of its route, and
        // where the route runs against the ground under the car.
        const AMarburgumTrafficRoute* Route = Vehicle->TrafficRoute;
        UWorld* World = GetWorld();
        if (Route && World)
        {
            const USplineComponent* Lane = Route->Lane;
            const double Along = Lane->GetDistanceAlongSplineAtLocation(Vehicle->GetActorLocation(), ESplineCoordinateSpace::World);
            const double Width = Vehicle->GetDefinition() ? Vehicle->GetDefinition()->BodyWidth : 1.7;
            const FCollisionShape Probe = FCollisionShape::MakeBox(FVector(20.0, Width * 50.0 + 30.0, 67.5));
            FCollisionQueryParams Query(SCENE_QUERY_STAT(MB2CarLaneDriveProbe), false, Vehicle);
            const FCollisionObjectQueryParams Objects(ECC_TO_BITFIELD(ECC_WorldStatic) | ECC_TO_BITFIELD(ECC_WorldDynamic)
                | ECC_TO_BITFIELD(ECC_Pawn) | ECC_TO_BITFIELD(ECC_PhysicsBody) | ECC_TO_BITFIELD(ECC_Vehicle));
            for (double D = 200.0; D < 1200.0; D += 200.0)
            {
                const FVector A = Lane->GetLocationAtDistanceAlongSpline(Along + D, ESplineCoordinateSpace::World) + FVector(0, 0, 82.5);
                const FVector B = Lane->GetLocationAtDistanceAlongSpline(Along + D + 200.0, ESplineCoordinateSpace::World) + FVector(0, 0, 82.5);
                FHitResult Hit;
                if (World->SweepSingleByObjectType(Hit, A, B, (B - A).GetSafeNormal2D().Rotation().Quaternion(), Objects, Probe, Query))
                {
                    UE_LOG(LogMarburgumCarLaneDrive, Display, TEXT("MB2CARLANES role=server event=probe drive=%s ahead_m=%.1f actor=%s component=%s impact=%s normal=%s route_z=%.1f"),
                        Drive.Name, (D + Hit.Distance) / 100.0, *GetNameSafe(Hit.GetActor()), *GetNameSafe(Hit.GetComponent()),
                        *Hit.ImpactPoint.ToCompactString(), *Hit.ImpactNormal.ToCompactString(), A.Z - 82.5);
                    break;
                }
            }
            UE_LOG(LogMarburgumCarLaneDrive, Display, TEXT("MB2CARLANES role=server event=probe drive=%s car_z=%.1f route_z_here=%.1f speed=%.2f throttle=%.2f"),
                Drive.Name, Vehicle->GetActorLocation().Z, Lane->GetLocationAtDistanceAlongSpline(Along, ESplineCoordinateSpace::World).Z,
                Vehicle->GetForwardSpeed(), Vehicle->GetThrottleAuthority());
        }
    }
    UE_LOG(LogMarburgumCarLaneDrive, Display, TEXT("MB2CARLANES role=server event=drive_end drive=%s outcome=%s pass=%d reached=%d progress_m=%.1f max_off_lane_m=%.2f max_tilt_deg=%.1f impacts=%d seconds=%.1f at=%s"),
        Drive.Name, Outcome, bPass, bReached, Progress, MaxOffset, MaxTilt, Impacts, GetWorld()->GetTimeSeconds() - StartedAt,
        Vehicle ? *Vehicle->GetActorLocation().ToCompactString() : TEXT("none"));
    Clear();
}

void UMarburgumCarLaneDriveFixture::Clear()
{
    if (AMarburgumVehicle* Vehicle = Car.Get()) { Vehicle->Destroy(); }
    Car.Reset();
    for (const auto& Pair : Routes.Lanes) { if (IsValid(Pair.Value)) { Pair.Value->Destroy(); } }
    for (const auto& Pair : Routes.Connectors) { if (IsValid(Pair.Value)) { Pair.Value->Destroy(); } }
    for (const auto& Pair : Routes.Signals) { if (IsValid(Pair.Value)) { Pair.Value->Destroy(); } }
    Routes = FMarburgumLaneRoutes();
}
